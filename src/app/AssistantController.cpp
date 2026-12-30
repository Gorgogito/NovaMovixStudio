#include "AssistantController.h"

#include "ScriptHost.h"

#include <QFile>
#include <QSettings>

using namespace movix;
using namespace movix::core;

namespace {

const QString kModelKey = QStringLiteral("asistente/modelo");
constexpr int kMaxRepairs = 2;   // veces que se le devuelve un error para que corrija su programa
constexpr int kRemembered = 2;   // órdenes anteriores que se le recuerdan
constexpr int kMaxOrder = 1000;  // caracteres

QString guide()
{
    QFile f(QStringLiteral(":/asistente/guia.md"));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

} // namespace

AssistantController::AssistantController(QObject* parent)
    : QObject(parent)
    , m_model(QSettings().value(kModelKey).toString())
{
    connect(&m_chat, &ai::ChatServer::ready, this, [this](const QStringList& models) {
        m_serverState = QStringLiteral("ready");
        m_serverMessage.clear();
        m_models = models;
        if (!models.contains(m_model)) {
            m_model = models.first();
            emit modelChanged();
        }
        emit serverChanged();
    });
    connect(&m_chat, &ai::ChatServer::unavailable, this, [this](const QString& reason) {
        m_serverState = QStringLiteral("off");
        m_serverMessage = reason;
        emit serverChanged();
    });
    connect(&m_chat, &ai::ChatServer::answered, this, &AssistantController::onAnswer);
    connect(&m_chat, &ai::ChatServer::failed, this, &AssistantController::finish);
}

void AssistantController::setProject(ProjectController* project)
{
    if (m_project == project)
        return;
    m_project = project;
    emit projectChanged();
}

void AssistantController::setAi(AiController* controller)
{
    if (m_ai == controller)
        return;
    if (m_ai)
        m_ai->disconnect(this);
    m_ai = controller;
    if (m_ai)
        connect(m_ai, &AiController::reservationCanceled, this, &AssistantController::cancel);
    emit aiChanged();
}

void AssistantController::setModel(const QString& model)
{
    if (m_model == model || model.isEmpty())
        return;
    m_model = model;
    QSettings().setValue(kModelKey, model);
    emit modelChanged();
}

QStringList AssistantController::steps() const
{
    QStringList list = m_steps;
    if (m_after.contains(QLatin1String("silences")))
        list.append(tr("Después: eliminar los silencios (otro paso de deshacer)"));
    if (m_after.contains(QLatin1String("subtitles")))
        list.append(tr("Después: abrir la creación de subtítulos"));
    return list;
}

void AssistantController::checkServer()
{
    m_serverState = QStringLiteral("checking");
    emit serverChanged();
    m_chat.probe();
}

void AssistantController::clearResult()
{
    m_proposal.reset();
    m_steps.clear();
    m_reply.clear();
    m_after.clear();
    m_code.clear();
    m_error.clear();
    m_applied = false;
}

void AssistantController::ask(const QString& text)
{
    const QString order = text.simplified().left(kMaxOrder);
    if (m_busy || !m_project || order.isEmpty() || m_model.isEmpty())
        return;
    clearResult();
    m_order = order;
    if (m_ai && !m_ai->reserve(tr("El asistente está pensando…"))) {
        m_error = tr("Espera a que termine la tarea de IA en curso.");
        emit changed();
        return;
    }
    m_busy = true;
    m_repairs = 0;
    m_base = m_project->snapshot();
    m_playhead = m_project->player()->positionFrame();
    m_selection.clear();
    for (const QVariant& id : m_project->selection())
        m_selection.push_back(Id(id.toLongLong()));
    // La guía va primero y no cambia: Ollama reutiliza lo ya leído en las órdenes siguientes.
    m_messages = {{QStringLiteral("system"), guide()}};
    m_messages += m_past;
    m_messages.append({QStringLiteral("user"), QStringLiteral("Current state:\n%1\n\nOrder: %2").arg(app::describeForAssistant(*m_base, m_playhead, m_selection), order)});
    m_chat.ask(m_model, m_messages);
    emit changed();
}

void AssistantController::onAnswer(const QString& text)
{
    if (!m_busy)
        return;
    clearResult();
    m_code = ai::extractCode(text);
    auto next = std::make_unique<Project>(*m_base);
    const app::AssistantResult r = app::runAssistant(m_code, *next, m_playhead, m_selection);
    if (!r.script.ok) {
        qWarning("Asistente: el programa falló: %s", qPrintable(r.script.error)); // al registro
        if (m_repairs++ < kMaxRepairs) {
            m_messages.append({QStringLiteral("assistant"), QStringLiteral("```js\n%1\n```").arg(m_code)});
            m_messages.append({QStringLiteral("user"), QStringLiteral("That program failed: %1\nNothing was applied. Answer the same order again with the complete corrected program. If it cannot be done, use only say().").arg(r.script.error.left(500))});
            m_chat.ask(m_model, m_messages);
            return;
        }
        finish(tr("No supe hacerlo con esta línea de tiempo. Prueba a pedirlo de otra forma o por partes."));
        return;
    }
    m_steps = r.steps;
    m_reply = r.say;
    m_after = r.after;
    if (r.script.changed && !(*next == *m_base))
        m_proposal = std::move(next);
    else
        m_steps.clear();
    m_past.append({QStringLiteral("user"), QStringLiteral("Order: ") + m_order});
    m_past.append({QStringLiteral("assistant"), QStringLiteral("```js\n%1\n```").arg(m_code)});
    while (m_past.size() > 2 * kRemembered)
        m_past.removeFirst();
    if (!m_proposal && m_after.isEmpty() && m_reply.isEmpty())
        m_reply = QStringList{tr("Con eso no cambiaría nada.")};
    finish({});
}

void AssistantController::finish(const QString& error)
{
    m_busy = false;
    m_error = error;
    if (m_ai)
        m_ai->release();
    emit changed();
}

void AssistantController::cancel()
{
    if (!m_busy)
        return;
    m_chat.cancel();
    clearResult();
    finish({});
}

bool AssistantController::apply()
{
    if (!canApply() || !m_project)
        return false;
    if (!(m_project->project() == *m_base)) {
        clearResult();
        m_error = tr("El proyecto cambió desde que lo pediste. Vuelve a pedirlo.");
        emit changed();
        return false;
    }
    if (m_proposal)
        m_project->replaceProject(tr("Asistente: %1").arg(m_order.size() > 60 ? m_order.left(59) + QStringLiteral("…") : m_order), *m_proposal);
    m_proposal.reset();
    m_applied = true;
    const QStringList after = m_after;
    emit changed();
    if (after.contains(QLatin1String("silences")) && m_ai)
        m_ai->removeSilences(0.5, 600, 120); // los valores de su diálogo
    if (after.contains(QLatin1String("subtitles")))
        emit subtitlesRequested();
    return true;
}

void AssistantController::discard()
{
    if (m_busy)
        return;
    if (!m_applied && m_past.size() >= 2 && canApply()) // lo que no gustó no sirve de ejemplo
        m_past.resize(m_past.size() - 2);
    clearResult();
    m_order.clear();
    emit changed();
}
