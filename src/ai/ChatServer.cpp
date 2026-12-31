#include "ChatServer.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include <algorithm>
#include <vector>

namespace movix::ai {

QStringList parseChatModels(const QJsonObject& tags)
{
    std::vector<std::pair<double, QString>> found;
    for (const QJsonValue& v : tags["models"].toArray()) {
        const QString name = v[QLatin1String("name")].toString();
        const QJsonArray abilities = v[QLatin1String("capabilities")].toArray();
        if (name.isEmpty() || !v[QLatin1String("remote_host")].toString().isEmpty() || !v[QLatin1String("remote_model")].toString().isEmpty()
            || name.endsWith(QLatin1String("-cloud")) || name.endsWith(QLatin1String(":cloud")))
            continue; // lo que se edita no sale de este equipo
        if (!abilities.isEmpty() && !abilities.contains(QLatin1String("completion")))
            continue;
        found.push_back({v[QLatin1String("size")].toDouble(), name});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QStringList out;
    for (const auto& [size, name] : found)
        out.append(name);
    return out;
}

QString extractCode(const QString& answer)
{
    QString text = answer;
    static const QRegularExpression thought(QStringLiteral("<think>.*?</think>"), QRegularExpression::DotMatchesEverythingOption);
    text.remove(thought);
    // Sin cierre si la respuesta se cortó.
    static const QRegularExpression fence(QStringLiteral("```[a-zA-Z]*[ \\t]*\\r?\\n(.*?)(?:```|$)"), QRegularExpression::DotMatchesEverythingOption);
    if (const auto m = fence.match(text); m.hasMatch())
        return m.captured(1).trimmed();
    return text.trimmed();
}

ChatServer::ChatServer(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_address(QStringLiteral("http://127.0.0.1:11434"))
{
    m_network->setProxy(QNetworkProxy::NoProxy);
}

ChatServer::~ChatServer()
{
    for (QNetworkReply* reply : {m_probe.data(), m_reply.data()})
        if (reply)
            reply->disconnect(this);
}

bool ChatServer::busy() const
{
    return m_reply != nullptr;
}

QUrl ChatServer::endpoint(const char* path) const
{
    QUrl url = m_address;
    url.setPath(url.path() + QLatin1String(path));
    return url;
}

void ChatServer::probe()
{
    if (m_probe) {
        m_probe->disconnect(this);
        m_probe->abort();
        m_probe->deleteLater();
    }
    QNetworkRequest request(endpoint("/api/tags"));
    request.setTransferTimeout(5000);
    m_probe = m_network->get(request);
    connect(m_probe, &QNetworkReply::finished, this, [this, reply = m_probe.data()] {
        reply->deleteLater();
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() != QNetworkReply::NoError || !doc.object().contains(QLatin1String("models"))) {
            emit unavailable(tr("Ollama no responde en %1. Ábrelo y vuelve a comprobar.").arg(m_address.toString()));
            return;
        }
        const QStringList models = parseChatModels(doc.object());
        if (models.isEmpty())
            emit unavailable(tr("Ollama está abierto, pero no tiene ningún modelo de texto en este equipo."));
        else
            emit ready(models);
    });
}

void ChatServer::ask(const QString& model, const QList<ChatMessage>& messages, const ChatOptions& options)
{
    if (busy())
        return;
    QJsonArray list;
    for (const ChatMessage& m : messages)
        list.append(QJsonObject{{"role", m.role}, {"content", m.text}});
    QJsonObject body{
        {"model", model},
        {"messages", list},
        {"stream", false},
        {"keep_alive", options.keepAlive},
        // Con sitio para la guía, el estado y el intercambio.
        {"options", QJsonObject{{"temperature", options.temperature}, {"seed", options.seed}, {"num_ctx", 8192}, {"num_predict", options.maxTokens}}},
    };
    if (!options.format.isEmpty())
        body["format"] = options.format;
    QNetworkRequest request(endpoint("/api/chat"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(300000); // cargar el modelo y leer la guía en la CPU puede tardar
    m_reply = m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        QNetworkReply* reply = m_reply;
        m_reply = nullptr;
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        const QString text = o["message"].toObject()["content"].toString();
        if (code == 200 && !text.trimmed().isEmpty())
            emit answered(text);
        else if (code == 0)
            emit failed(reply->error() == QNetworkReply::OperationCanceledError ? tr("El modelo tardó demasiado en contestar.")
                                                                              : tr("Se perdió la conexión con Ollama."));
        else if (o["error"].toString().contains(QLatin1String("memory")))
            emit failed(tr("No hay memoria para este modelo. Prueba con otro más pequeño o cierra otros programas."));
        else
            emit failed(code == 200 ? tr("El modelo no contestó nada.") : tr("Ollama devolvió un error (%1): %2").arg(code).arg(o["error"].toString().left(300)));
    });
}

void ChatServer::cancel()
{
    if (!m_reply)
        return;
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
}

} // namespace movix::ai
