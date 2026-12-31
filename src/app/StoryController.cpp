#include "StoryController.h"

#include "ai/ModelCatalog.h"
#include "ai/WorkerProtocol.h"
#include "core/Edits.h"
#include "core/ProjectFile.h"
#include "core/Transcript.h"
#include "engine/MediaImport.h"
#include "engine/Sources.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>

#include <algorithm>
#include <cmath>

using namespace movix;
using namespace movix::core;

namespace {

const QString kModelKey = QStringLiteral("asistente/modelo"); // el mismo que usa el asistente
constexpr int kMaxAttempts = 3;       // de escribir el guion
constexpr double kEnough = 0.85, kTooMuch = 1.15; // de las palabras pedidas
constexpr int kMaxTopic = 500;        // caracteres
constexpr double kSceneSeconds = 7.0;

// Lo que dura cada escena en un guion de `seconds`: los videos cortos piden más ritmo.
double sceneSeconds(int seconds)
{
    return seconds <= 30 ? 5.0 : seconds <= 60 ? 5.5 : kSceneSeconds;
}

struct Kind {
    const char* id;
    const char* name;
    const char* hint;  // un tema de ejemplo
    const char* order; // la estructura, para el modelo
};
const Kind kKinds[] = {
    {"", QT_TRANSLATE_NOOP("StoryController", "Libre"), QT_TRANSLATE_NOOP("StoryController", "tres consejos para dormir mejor"), ""},
    {"dato", QT_TRANSLATE_NOOP("StoryController", "Dato curioso"), QT_TRANSLATE_NOOP("StoryController", "por qué los pulpos cambian de color"),
     "Es un dato curioso: la primera escena abre con una pregunta que despierta curiosidad, las siguientes la responden paso a paso y la última cierra con lo más sorprendente."},
    {"historia", QT_TRANSLATE_NOOP("StoryController", "Microhistoria"), QT_TRANSLATE_NOOP("StoryController", "un farero recibe una llamada cada noche"),
     "Es una microhistoria con un personaje: la primera escena engancha con algo extraño, las siguientes suben la tensión con acciones concretas y la última la "
     "resuelve con un giro que encaja con lo contado. Cuenta lo que ocurre; no digas que hay un giro ni expliques la historia."},
    {"mundo", QT_TRANSLATE_NOOP("StoryController", "Mundo imaginario"), QT_TRANSLATE_NOOP("StoryController", "una ciudad que flota entre las nubes"),
     "Es un paseo por un lugar imaginario: cada escena enseña un rincón distinto con detalles que se puedan ver y oír."},
    {"personaje", QT_TRANSLATE_NOOP("StoryController", "Personaje que opina"), QT_TRANSLATE_NOOP("StoryController", "el robot Tuerca y nuestra manía de mirar el celular"),
     "Lo cuenta el personaje del tema, en primera persona y con humor: se presenta en una frase, observa algo cotidiano desde su punto de vista, exagera y remata con una broma. En imagen sale siempre el personaje, nombrando qué es, junto a lo que comenta."},
    {"cambio", QT_TRANSLATE_NOOP("StoryController", "Antes y después"), QT_TRANSLATE_NOOP("StoryController", "cómo cambió el teléfono"),
     "Muestra una evolución en orden: cada escena es una etapa distinta, de la más antigua a la actual, con lo que cambió en ella y sin mezclar rasgos de otras."},
    {"concepto", QT_TRANSLATE_NOOP("StoryController", "Explicar un concepto"), QT_TRANSLATE_NOOP("StoryController", "qué es un algoritmo"),
     "Explica un concepto a quien no sabe nada de él, con una sola comparación cotidiana que se mantiene de principio a fin, y termina con para qué sirve."},
    {"epoca", QT_TRANSLATE_NOOP("StoryController", "Viaje en el tiempo"), QT_TRANSLATE_NOOP("StoryController", "una mañana en un mercado de la antigua Roma"),
     "Es una visita a otra época, como si se estuviera allí: cada escena, un momento distinto. Ni la narración ni las imágenes incluyen nada que no existiera entonces."},
    {"producto", QT_TRANSLATE_NOOP("StoryController", "Demostración"), QT_TRANSLATE_NOOP("StoryController", "una app de listas de compras"),
     "Es una demostración: un problema cotidiano, cómo se resuelve paso a paso y el resultado. Sin exagerar ni prometer lo que el tema no dice."},
    {"mito", QT_TRANSLATE_NOOP("StoryController", "Mito o realidad"), QT_TRANSLATE_NOOP("StoryController", "hacer varias cosas a la vez rinde más"),
     "Contrasta una creencia con la realidad: la primera escena enuncia el mito, las siguientes explican qué pasa de verdad y por qué, y la última da una alternativa práctica."},
};

struct PictureStyle {
    const char* id;
    const char* name;
    const char* prompt;
};
const PictureStyle kPictureStyles[] = {
    {"ilustracion", QT_TRANSLATE_NOOP("StoryController", "Ilustración"), "detailed digital illustration, soft lighting, rich colors"},
    {"cine", QT_TRANSLATE_NOOP("StoryController", "Cine"), "cinematic scene, dramatic lighting, volumetric light, depth of field, highly detailed"},
    {"plano", QT_TRANSLATE_NOOP("StoryController", "Dibujo plano"), "flat vector illustration, simple shapes, clean lines, limited color palette"},
    {"acuarela", QT_TRANSLATE_NOOP("StoryController", "Acuarela"), "watercolor painting, soft washes, paper texture"},
    {"3d", QT_TRANSLATE_NOOP("StoryController", "Animación 3D"), "3d animated film style, soft global illumination, rounded shapes"},
    {"retro", QT_TRANSLATE_NOOP("StoryController", "Retrofuturista"), "retro-futuristic synthwave style, neon lights, dark background"},
};
// Siempre: para todos los públicos y sin letras, que salen deformadas.
const QString kAvoid = QStringLiteral("nsfw, nude, topless, shirtless, bare chest, underwear, swimsuit, sexual, suggestive, cleavage, gore, lowres, blurry, text, letters, watermark, signature, logo, extra fingers, deformed");

QJsonObject promptsSchema(int scenes)
{
    const QJsonObject text{{"type", "string"}};
    const QJsonObject people{{"type", "string"}, {"enum", QJsonArray{"nobody", "1man", "1woman", "1man, 1woman", "2men", "2women", "crowd"}}};
    const QJsonObject shot{{"type", "string"}, {"enum", QJsonArray{"wide shot", "medium shot", "close-up", "from above", "from behind"}}};
    const QJsonObject scene{{"type", "object"},
                            {"properties", QJsonObject{{"english", text}, {"subject", text}, {"people", people}, {"with_character", QJsonObject{{"type", "boolean"}}},
                                                       {"action", text}, {"place", text}, {"shot", shot}}},
                            {"required", QJsonArray{"english", "subject", "people", "with_character", "action", "place", "shot"}}};
    return {{"type", "object"},
            {"properties", QJsonObject{{"period", text}, {"character", text},
                                       {"scenes", QJsonObject{{"type", "array"}, {"minItems", scenes}, {"maxItems", scenes}, {"items", scene}}}}},
            {"required", QJsonArray{"period", "character", "scenes"}}};
}

// La descripción la arma el programa, no el modelo: así el personaje y la época van con las mismas palabras en
// todas, y delante lo que más pesa. Los modelos de dibujo atienden mejor a «1man, solo» que a una frase.
QStringList composePrompts(const QJsonObject& answer)
{
    const auto field = [](const QJsonValue& v) {
        QString t = v.toString().simplified();
        while (t.endsWith(u'.') || t.endsWith(u','))
            t.chop(1); // detrás va más texto
        return t;
    };
    const QJsonArray scenes = answer["scenes"].toArray();
    // Quien sale en una sola escena no es el protagonista: ya lo cuenta esa escena.
    const auto shown = std::count_if(scenes.begin(), scenes.end(), [](const QJsonValue& v) { return v["with_character"].toBool(); });
    QString lead = shown >= 2 || scenes.size() == 1 ? field(answer["character"]) : QString();
    // «no hat or coat» acaba quitando la ropa a los demás: estos modelos no entienden las negaciones.
    static const QRegularExpression without(QStringLiteral(",\\s*(no|without) [^,]*"), QRegularExpression::CaseInsensitiveOption);
    lead.remove(without);
    QStringList prompts;
    for (const QJsonValue& v : scenes) {
        const QString subject = field(v["subject"]);
        if (subject.isEmpty()) {
            prompts << QString();
            continue;
        }
        QString who = v["with_character"].toBool() ? lead : QString();
        QString people = field(v["people"]);
        QString shot = field(v["shot"]);
        if (people == "nobody" || (!people.isEmpty() && who.startsWith(people + u',')))
            people.clear(); // el modelo cuenta a veces al propio personaje
        static const QRegularExpression person(QStringLiteral("\\b(person|people|m[ae]n|wom[ae]n|humans?|hands?|faces?|customers?|vendors?)\\b"),
                                               QRegularExpression::CaseInsensitiveOption);
        if (who.isEmpty() && people.isEmpty()) {
            if (!(subject + u' ' + v["action"].toString()).contains(person)) // se contradirían
                people = QStringLiteral("no humans");
        } else if (!who.isEmpty() && !people.isEmpty())
            who.remove(QStringLiteral(", solo")).remove(QStringLiteral("no humans, "));
        if (shot == "close-up" && (people.contains(u',') || people.startsWith(u'2') || people == "crowd" || (!who.isEmpty() && !people.isEmpty())))
            shot = QStringLiteral("medium shot"); // de cerca, a varias personas las corta
        static const QRegularExpression human(QStringLiteral("\\b(\\d?(wo)?m[ae]n|crowd)\\b"));
        const QString clothes = (who + u' ' + people).contains(human) ? QStringLiteral("fully clothed") : QString();
        QStringList parts{who, people, clothes, shot, subject, field(v["action"]), field(v["place"]), field(answer["period"])};
        parts.removeAll(QString());
        prompts << parts.join(QStringLiteral(", "));
    }
    return prompts;
}

QJsonObject scriptSchema(int scenes)
{
    const QJsonObject text{{"type", "string"}};
    const QJsonObject scene{{"type", "object"},
                            {"properties", QJsonObject{{"narracion", text}, {"imagen", text}, {"titulo", text}}},
                            {"required", QJsonArray{"narracion", "imagen", "titulo"}}};
    return {{"type", "object"},
            {"properties", QJsonObject{{"titulo", text},
                                       {"escenas", QJsonObject{{"type", "array"}, {"minItems", scenes}, {"maxItems", scenes}, {"items", scene}}}}},
            {"required", QJsonArray{"titulo", "escenas"}}};
}

int wordsIn(const std::vector<story::Scene>& scenes)
{
    int n = 0;
    for (const story::Scene& s : scenes)
        n += story::countWords(s.narration);
    return n;
}

// Ganancia (dB) que lleva un audio a la sonoridad habitual, sin que el pico pase de −1 dBFS.
double levelGain(const MediaItem& audio, TimeUs length)
{
    constexpr double kTarget = -16.0; // LUFS
    Project p = Project::createDefault();
    const Id media = edit::addMedia(p, audio);
    const Id clip = edit::placeClip(p, p.audioTracks[0].id, media, 0, 0, p.settings.framesIn(std::min(length, audio.duration)));
    const auto measured = clip != kNoId ? engine::measureClipLoudness(p, clip) : std::nullopt;
    if (!measured)
        return 0;
    const double wanted = kTarget - measured->lufs;
    return std::clamp(measured->peak > 0 ? std::min(wanted, -1.0 - 20 * std::log10(measured->peak)) : wanted, -24.0, 24.0);
}

std::string clean(const QJsonValue& v)
{
    return v.toString().simplified().toStdString();
}

} // namespace

StoryController::StoryController(QObject* parent)
    : QObject(parent)
    , m_model(QSettings().value(kModelKey).toString())
{
    m_draftTimer.setSingleShot(true);
    m_draftTimer.setInterval(800);
    connect(&m_draftTimer, &QTimer::timeout, this, &StoryController::saveDraft);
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
    connect(&m_chat, &ai::ChatServer::answered, this, &StoryController::onAnswer);
    connect(&m_chat, &ai::ChatServer::failed, this, [this](const QString& message) {
        if (m_step == Step::Write)
            finish(message);
        else if (m_step == Step::Prompts)
            translatePrompts();
    });

    connect(&m_downloader, &ai::ModelDownloader::progress, this, [this](const QString&, qint64 received, qint64 total) {
        if (m_step == Step::Download && total > 0)
            setProgress(double(received) / double(total));
    });
    connect(&m_downloader, &ai::ModelDownloader::finished, this, [this](const QString&, bool ok, const QString& message) {
        if (m_step != Step::Download)
            return; // cancelado
        ok ? next() : finish(tr("No se pudo descargar el modelo: %1").arg(message));
    });

    connect(&m_worker, &ai::AiWorkerClient::progress, this, [this](int job, double value, const QString&) {
        if (job == m_job)
            setProgress(value);
    });
    connect(&m_worker, &ai::AiWorkerClient::failed, this, [this](int job, const QString& message, bool) {
        if (job != m_job)
            return;
        m_job = -1;
        if (m_step == Step::Translate) {
            finish(tr("No se pudieron preparar las descripciones de las imágenes: %1").arg(message));
            return;
        }
        finish(m_step == Step::Voice ? tr("No se pudo crear la voz: %1").arg(message) : tr("No se pudo escuchar la voz creada: %1").arg(message));
    });
    connect(&m_worker, &ai::AiWorkerClient::finished, this, [this](int job, const QJsonObject& result) {
        if (job != m_job)
            return;
        m_job = -1;
        if (m_step == Step::Translate) {
            QStringList prompts;
            for (const QJsonValue& v : result["texts"].toArray())
                prompts << v.toString();
            onPrompts(prompts);
            return;
        }
        if (m_step == Step::Voice) {
            m_voice.path = result["output"].toString();
            if (const QJsonArray doubtful = result["doubtful"].toArray(); !doubtful.isEmpty() && m_project)
                emit m_project->notice(tr("Escucha esta parte: puede que la voz no diga exactamente el texto. «%1»").arg(doubtful.at(0).toString()));
        } else {
            const auto item = engine::probeMediaItem(QDir::toNativeSeparators(m_voice.path).toStdString(), nullptr);
            m_spoken = story::alignWords(narration().toStdString(), transcriptFromJson(result["transcript"].toObject()).words, item ? item->duration : 0);
            m_wordsKey = m_voice.key;
        }
        next();
    });

    connect(&m_music, &ai::MusicEngine::progress, this, [this](double value) {
        if (m_step == Step::Music)
            setProgress(value);
    });
    connect(&m_music, &ai::MusicEngine::failed, this, [this](const QString& message) {
        if (m_step == Step::Music)
            finish(message);
    });
    connect(&m_music, &ai::MusicEngine::finished, this, [this](const QStringList& files) {
        if (m_step != Step::Music)
            return;
        if (files.isEmpty()) {
            finish(tr("No se pudo leer el audio creado."));
            return;
        }
        m_tune.path = files.first();
        next();
    });

    connect(&m_images, &ai::ImageServer::progress, this, [this](double value, bool queued, double) {
        if (m_step != Step::Pictures)
            return;
        QString status = tr("Creando la imagen %1 de %2…").arg(m_drawn + 1).arg(m_toDraw);
        if (queued)
            status = tr("Stable Diffusion está ocupado con otra cosa: la imagen %1 de %2 espera su turno…").arg(m_drawn + 1).arg(m_toDraw);
        else if (m_drawn > 0) { // con lo que tardaron las anteriores
            const double left = double(m_drawClock.elapsed()) / 60000.0 / m_drawn * (m_toDraw - m_drawn);
            status += QLatin1Char(' ') + (left < 1 ? tr("Falta menos de un minuto") : tr("Faltan unos %1 min").arg(std::lround(left)));
        }
        setStep(Step::Pictures, status, (m_drawn + std::clamp(value, 0.0, 1.0)) / std::max(1, m_toDraw));
    });
    connect(&m_images, &ai::ImageServer::failed, this, [this](const QString& message) {
        if (m_step == Step::Pictures)
            finish(m_drawn > 0 ? tr("%1 Las imágenes ya creadas se conservan.").arg(message) : message);
    });
    connect(&m_images, &ai::ImageServer::finished, this, &StoryController::onPicture);
}

StoryController::~StoryController()
{
    if (m_draftTimer.isActive())
        saveDraft();
}

void StoryController::setProject(ProjectController* project)
{
    if (m_project == project)
        return;
    if (m_project)
        m_project->disconnect(this);
    m_project = project;
    if (m_project) {
        connect(m_project, &ProjectController::projectOpened, this, [this] {
            cancel(); // lo que se estaba creando era para el otro
            if (m_draftTimer.isActive())
                saveDraft();
            m_draftFile.clear();
            setScenes({}, {}, false);
            m_draftTimer.stop();
            updateDraftFile();
            loadDraft();
        });
        // Guardado por primera vez o con otro nombre: el borrador lo acompaña.
        connect(m_project, &ProjectController::fileChanged, this, [this] {
            const QString before = m_draftFile;
            updateDraftFile();
            if (m_draftFile != before && !m_scenes.empty())
                saveDraft();
        });
        updateDraftFile();
        loadDraft();
    }
    emit projectChanged();
}

void StoryController::setAi(AiController* controller)
{
    if (m_ai == controller)
        return;
    if (m_ai)
        m_ai->disconnect(this);
    m_ai = controller;
    if (m_ai)
        connect(m_ai, &AiController::reservationCanceled, this, &StoryController::cancel);
    updateDraftFile();
    if (m_scenes.empty())
        loadDraft();
    emit aiChanged();
}

void StoryController::setModel(const QString& model)
{
    if (m_model == model || model.isEmpty())
        return;
    m_model = model;
    QSettings().setValue(kModelKey, model);
    emit modelChanged();
}

void StoryController::checkServer()
{
    m_serverState = QStringLiteral("checking");
    emit serverChanged();
    m_chat.probe();
}

void StoryController::setStep(Step step, const QString& status, double progress)
{
    m_step = step;
    m_status = status;
    m_progress = progress;
    if (m_ai)
        m_ai->showReserved(status, progress);
    emit changed();
}

void StoryController::setProgress(double value)
{
    setStep(m_step, m_status, value);
}

void StoryController::finish(const QString& error)
{
    m_step = Step::None;
    m_status.clear();
    m_progress = -1.0;
    m_error = error;
    m_downloads.clear();
    m_queue.clear();
    m_drawing = false;
    m_worker.shutdown(); // su memoria no hace falta hasta la próxima vez
    if (m_ai)
        m_ai->release();
    emit changed();
}

void StoryController::cancel()
{
    if (!busy())
        return;
    m_step = Step::None; // lo que avisen ya no cuenta
    m_job = -1;
    m_chat.cancel();
    m_images.cancel();
    m_music.cancel();
    m_downloader.cancel();
    finish({});
}

// --- El guion ---

QVariantList StoryController::kinds() const
{
    QVariantList list;
    for (const Kind& k : kKinds)
        list.append(QVariantMap{{"id", QString::fromLatin1(k.id)}, {"name", tr(k.name)}, {"hint", tr(k.hint)}});
    return list;
}

void StoryController::write(const QString& text, int seconds, const QString& kind)
{
    const QString topic = text.simplified().left(kMaxTopic);
    if (busy() || !m_project || topic.isEmpty() || m_model.isEmpty())
        return;
    if (m_ai && !m_ai->reserve(tr("Escribiendo el guion…"))) {
        m_error = tr("Espera a que termine la tarea de IA en curso.");
        emit changed();
        return;
    }
    m_error.clear();
    seconds = std::clamp(seconds, 15, 240);
    m_words = int(std::lround(seconds / story::secondsOf("a")));
    m_attempts = 0;
    m_best.clear();
    m_count = std::max(2, int(std::lround(seconds / sceneSeconds(seconds))));
    // «Cinco ideas…»: una escena por idea, entre la presentación y el cierre. Si no, el modelo se inventa más.
    const int items = story::itemsAsked(topic.toStdString());
    if (items > 0)
        m_count = items + 2;
    const auto chosen = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const Kind& k) { return kind == QLatin1String(k.id); });
    const QString shape = chosen != std::end(kKinds) ? QString::fromUtf8(chosen->order) : QString();
    const QString order = items > 0 ? QStringLiteral("La primera escena presenta el tema, las %1 siguientes tratan una sola cosa cada una (exactamente %1, "
                                                     "sin repetir) y la última cierra sin añadir ninguna.").arg(items)
                          : !shape.isEmpty() ? shape
                                    : QStringLiteral("Las escenas siguen un orden y no se repiten.");
    m_messages = {{QStringLiteral("system"),
                   QStringLiteral("Escribes guiones para videos narrados, en español de Latinoamérica: natural, claro y con frases completas. "
                                  "No inventas datos, cifras, fechas ni citas: si no estás seguro de algo, lo dices de forma general.")},
                  {QStringLiteral("user"),
                   QStringLiteral("Tema del video: %1\n\nEscribe el guion en %2 escenas. La narración completa debe sumar unas %3 palabras: "
                                  "unas %4 en cada escena y nunca más de %6. %5\n"
                                  "- narracion: lo que dice la voz, sin indicaciones ni títulos. Frases completas, con verbo, que continúan lo dicho en la escena "
                                  "anterior; nunca una lista de cosas sueltas.\n"
                                  "- imagen: en español, qué se vería en la escena, en menos de 15 palabras. Solo cosas propias de la época y el lugar.\n"
                                  "- titulo: en español, de 2 a 6 palabras que resuman la escena en pantalla.")
                       .arg(topic)
                       .arg(m_count)
                       .arg(m_words)
                       .arg(std::lround(double(m_words) / m_count))
                       .arg(order)
                       .arg(std::lround(1.25 * m_words / m_count))}};
    setStep(Step::Write, tr("Escribiendo el guion…"));
    askScript();
}

void StoryController::askScript()
{
    ++m_attempts;
    ai::ChatOptions options;
    options.format = scriptSchema(m_count);
    options.temperature = 0.6;
    options.seed = m_attempts;
    options.maxTokens = 4000;
    options.keepAlive = QStringLiteral("10s"); // la voz necesita la tarjeta poco después
    m_chat.ask(m_model, m_messages, options);
}

void StoryController::onAnswer(const QString& text)
{
    if (m_step == Step::Prompts) {
        onPrompts(composePrompts(QJsonDocument::fromJson(ai::extractCode(text).toUtf8()).object()));
        return;
    }
    if (m_step != Step::Write)
        return;
    const QJsonObject o = QJsonDocument::fromJson(ai::extractCode(text).toUtf8()).object();
    std::vector<story::Scene> scenes;
    for (const QJsonValue& v : o["escenas"].toArray()) {
        story::Scene s;
        s.narration = clean(v[QLatin1String("narracion")]);
        s.visual = clean(v[QLatin1String("imagen")]);
        s.heading = clean(v[QLatin1String("titulo")]);
        // A veces repite una escena tal cual para llegar al número pedido.
        const bool repeated = std::any_of(scenes.begin(), scenes.end(), [&](const story::Scene& o) { return o.narration == s.narration; });
        if (!s.narration.empty() && !repeated)
            scenes.push_back(std::move(s));
    }
    const int words = wordsIn(scenes);
    if (words > 0 && (m_best.empty() || std::abs(words - m_words) < std::abs(wordsIn(m_best) - m_words))) {
        m_best = scenes;
        m_bestTitle = QString::fromStdString(clean(o["titulo"]));
    }
    const bool tooLong = words > m_words * kTooMuch;
    if ((words < m_words * kEnough || tooLong) && m_attempts < kMaxAttempts) {
        if (words > 0) { // que lo amplíe o lo recorte
            while (m_messages.size() > 2)
                m_messages.removeLast();
            m_messages.append({QStringLiteral("assistant"), text});
            m_messages.append({QStringLiteral("user"),
                               QStringLiteral("La narración suma %1 palabras y hacen falta unas %2. Reescribe el guion completo con las mismas "
                                              "escenas y narraciones más %4, de unas %3 palabras cada una, %5 y sin inventar datos.")
                                   .arg(words)
                                   .arg(m_words)
                                   .arg(std::lround(double(m_words) / double(scenes.size())))
                                   .arg(tooLong ? QStringLiteral("cortas") : QStringLiteral("largas"),
                                        tooLong ? QStringLiteral("una o dos frases completas y cortas con lo importante, quitando detalles") : QStringLiteral("explicando mejor cada idea"))});
            setStep(Step::Write, tooLong ? tr("Recortando el guion…") : tr("Ampliando el guion…"));
        }
        askScript();
        return;
    }
    if (m_best.empty()) {
        finish(tr("El modelo no escribió un guion que se pueda usar. Prueba con otro tema u otro modelo."));
        return;
    }
    std::vector<story::Scene> best = std::move(m_best);
    m_best.clear();
    story::suggestMedia(m_project->project(), best);
    setScenes(std::move(best), m_bestTitle, true);
    finish({});
    emit scenesReady();
}

void StoryController::useText(const QString& text)
{
    if (busy() || !m_project)
        return;
    m_error.clear();
    const int words = story::countWords(text.toStdString());
    if (words == 0) {
        m_error = tr("Escribe o pega el texto que se narrará.");
    } else if (words > kMaxWords) {
        m_error = tr("El texto tiene %1 palabras y el máximo son %2 (unos 4 minutos). Divídelo en varios videos.").arg(words).arg(kMaxWords);
    } else {
        auto scenes = story::splitText(text.toStdString(), kSceneSeconds);
        story::suggestMedia(m_project->project(), scenes);
        const QString title = QString::fromStdString(scenes.front().heading);
        setScenes(std::move(scenes), title, false);
        emit scenesReady();
    }
    emit changed();
}

// --- La revisión ---

QVariantList StoryController::scenes() const
{
    QVariantList list;
    for (const story::Scene& s : m_scenes)
        list.append(QVariantMap{{"narration", QString::fromStdString(s.narration)},
                                {"visual", QString::fromStdString(s.visual)},
                                {"heading", QString::fromStdString(s.heading)},
                                {"media", s.usePicture ? qint64(-1) : qint64(s.mediaId)},
                                {"picture", QString::fromStdString(s.picture)}});
    return list;
}

void StoryController::setScenes(std::vector<story::Scene> scenes, const QString& title, bool written)
{
    m_scenes = std::move(scenes);
    m_title = title;
    m_written = written;
    emit scenesChanged();
    edited();
}

void StoryController::edited()
{
    emit textChanged();
    if (!m_draftFile.isEmpty())
        m_draftTimer.start();
}

void StoryController::setTitle(const QString& title)
{
    if (m_title == title)
        return;
    m_title = title;
    edited();
}

double StoryController::seconds() const
{
    return wordsIn(m_scenes) * story::secondsOf("a");
}

bool StoryController::ready() const
{
    return !m_scenes.empty() && std::none_of(m_scenes.begin(), m_scenes.end(), [](const story::Scene& s) { return story::countWords(s.narration) == 0; });
}

void StoryController::setNarration(int index, const QString& text)
{
    if (busy() || index < 0 || size_t(index) >= m_scenes.size())
        return;
    story::Scene& s = m_scenes[size_t(index)];
    s.narration = text.simplified().toStdString();
    if (s.visual.empty())
        s.prompt.clear(); // salía de la narración
    edited();
}

void StoryController::setVisual(int index, const QString& text)
{
    if (busy() || index < 0 || size_t(index) >= m_scenes.size())
        return;
    m_scenes[size_t(index)].visual = text.simplified().toStdString();
    m_scenes[size_t(index)].prompt.clear();
    edited();
}

void StoryController::setHeading(int index, const QString& text)
{
    if (busy() || index < 0 || size_t(index) >= m_scenes.size())
        return;
    m_scenes[size_t(index)].heading = text.simplified().toStdString();
    edited();
}

void StoryController::setMedia(int index, qint64 mediaId)
{
    if (busy() || index < 0 || size_t(index) >= m_scenes.size())
        return;
    story::Scene& s = m_scenes[size_t(index)];
    s.usePicture = mediaId < 0 && !s.picture.empty();
    s.mediaId = mediaId > 0 ? Id(mediaId) : kNoId;
    edited();
}

void StoryController::moveScene(int from, int to)
{
    const int n = int(m_scenes.size());
    if (busy() || from == to || from < 0 || to < 0 || from >= n || to >= n)
        return;
    story::Scene s = std::move(m_scenes[size_t(from)]);
    m_scenes.erase(m_scenes.begin() + from);
    m_scenes.insert(m_scenes.begin() + to, std::move(s));
    emit scenesChanged();
    edited();
}

void StoryController::addScene(int index)
{
    if (busy())
        return;
    m_scenes.insert(m_scenes.begin() + std::clamp(index, 0, int(m_scenes.size())), story::Scene{});
    emit scenesChanged();
    edited();
}

void StoryController::removeScene(int index)
{
    if (busy() || index < 0 || size_t(index) >= m_scenes.size())
        return;
    m_scenes.erase(m_scenes.begin() + index);
    emit scenesChanged();
    edited();
}

int StoryController::suggestMedia()
{
    if (busy() || !m_project)
        return 0;
    const Project& p = m_project->project();
    for (story::Scene& s : m_scenes)
        if (!p.findMedia(s.mediaId)) // ya no está en la biblioteca
            s.mediaId = kNoId;
    const int found = story::suggestMedia(p, m_scenes);
    if (found > 0) {
        emit scenesChanged();
        edited();
    }
    return found;
}

void StoryController::clear()
{
    if (busy())
        return;
    m_error.clear();
    setScenes({}, {}, false);
    emit changed();
}

QStringList StoryController::claims(const QString& text) const
{
    QStringList list;
    for (const std::string& s : story::claims(text.toStdString()))
        list << QString::fromStdString(s);
    return list;
}

QVariantList StoryController::mediaList(const QString& kind) const
{
    QVariantList list;
    if (m_project)
        for (const MediaItem& m : m_project->project().media)
            if (kind == QLatin1String("audio") ? m.hasAudio && !m.hasVideo : m.hasVideo)
                list.append(QVariantMap{{"id", qint64(m.id)}, {"name", QString::fromStdString(m.name)}, {"path", QString::fromStdString(m.path)}});
    return list;
}

// --- El borrador ---

void StoryController::updateDraftFile()
{
    m_draftFile = m_project && m_ai && m_ai->project() == m_project && m_project->fileUrl().isLocalFile() ? draftFile(m_ai->generatedFolder(false)) : QString();
}

void StoryController::saveDraft()
{
    m_draftTimer.stop();
    if (m_draftFile.isEmpty())
        return;
    if (m_scenes.empty()) {
        QFile::remove(m_draftFile);
        return;
    }
    QJsonArray list;
    for (const story::Scene& s : m_scenes) {
        const MediaItem* m = m_project ? m_project->project().findMedia(s.mediaId) : nullptr;
        list.append(QJsonObject{{"narracion", QString::fromStdString(s.narration)},
                                {"imagen", QString::fromStdString(s.visual)},
                                {"titulo", QString::fromStdString(s.heading)},
                                {"medio", m ? QString::fromStdString(m->path) : QString()},
                                {"creada", QString::fromStdString(s.picture)},
                                {"usarCreada", s.usePicture},
                                {"descripcion", QString::fromStdString(s.prompt)}});
    }
    QDir().mkpath(QFileInfo(m_draftFile).absolutePath());
    QSaveFile f(m_draftFile);
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"titulo", m_title}, {"escrito", m_written}, {"escenas", list}}).toJson());
        f.commit();
    }
}

void StoryController::loadDraft()
{
    QFile f(m_draftFile);
    if (m_draftFile.isEmpty() || !f.open(QIODevice::ReadOnly))
        return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    std::vector<story::Scene> scenes;
    for (const QJsonValue& v : o["escenas"].toArray()) {
        story::Scene s{clean(v[QLatin1String("narracion")]), clean(v[QLatin1String("imagen")]), clean(v[QLatin1String("titulo")])};
        if (const std::string path = v[QLatin1String("medio")].toString().toStdString(); !path.empty())
            for (const MediaItem& m : m_project->project().media)
                if (m.path == path)
                    s.mediaId = m.id;
        s.prompt = clean(v[QLatin1String("descripcion")]);
        if (const QString picture = v[QLatin1String("creada")].toString(); QFile::exists(picture)) {
            s.picture = picture.toStdString();
            s.usePicture = v[QLatin1String("usarCreada")].toBool();
        }
        scenes.push_back(std::move(s));
    }
    setScenes(std::move(scenes), o["titulo"].toString(), o["escrito"].toBool());
    m_draftTimer.stop(); // está igual que en el disco
}

// --- Las imágenes ---

QVariantList StoryController::pictureStyles() const
{
    QVariantList list;
    for (const PictureStyle& s : kPictureStyles)
        list.append(QVariantMap{{"id", QString::fromLatin1(s.id)}, {"name", tr(s.name)}});
    return list;
}

int StoryController::undrawn() const
{
    return int(std::count_if(m_scenes.begin(), m_scenes.end(), [](const story::Scene& s) { return s.mediaId == kNoId && !s.usePicture; }));
}

void StoryController::createPictures(const QVariantMap& options)
{
    if (busy() || !m_project || !m_ai)
        return;
    m_error.clear();
    std::vector<size_t> queue;
    const int only = options.value("scene", -1).toInt();
    for (size_t i = 0; i < m_scenes.size(); ++i)
        if (only >= 0 ? int(i) == only : m_scenes[i].mediaId == kNoId && !m_scenes[i].usePicture)
            queue.push_back(i);
    const auto empty = [](const story::Scene& s) { return s.visual.empty() && story::countWords(s.narration) == 0; };
    if (queue.empty())
        m_error = tr("Todas las escenas tienen ya algo que ver.");
    else if (std::any_of(queue.begin(), queue.end(), [&](size_t i) { return empty(m_scenes[i]); }))
        m_error = tr("Hay escenas vacías: escribe lo que se dice o lo que debería verse.");
    else if (!m_ai->reserve(tr("Preparando las imágenes…")))
        m_error = tr("Espera a que termine la tarea de IA en curso.");
    if (!m_error.isEmpty()) {
        emit changed();
        return;
    }
    m_options = options;
    m_queue = std::move(queue);
    m_drawing = true;
    m_drawn = 0;
    m_toDraw = int(m_queue.size());
    m_attempts = 0;
    if (std::none_of(m_queue.begin(), m_queue.end(), [&](size_t i) { return m_scenes[i].prompt.empty(); }))
        nextPicture();
    else if (m_serverState == QLatin1String("ready") && !m_model.isEmpty())
        askPrompts();
    else
        translatePrompts();
}

// Las describe en inglés el mismo modelo que escribe guiones: ve el video entero, así que los personajes y
// los lugares salen parecidos en todas, y sabe qué enseñar aunque la escena solo tenga narración.
void StoryController::askPrompts()
{
    ++m_attempts;
    QJsonArray list;
    for (const story::Scene& s : m_scenes)
        list.append(QJsonObject{{"narracion", QString::fromStdString(s.narration)}, {"imagen", QString::fromStdString(s.visual)}});
    ai::ChatOptions options;
    options.format = promptsSchema(int(m_scenes.size()));
    options.temperature = 0.3;
    options.seed = m_attempts;
    options.maxTokens = 3000;
    options.keepAlive = QStringLiteral("0s"); // la tarjeta es para Stable Diffusion
    setStep(Step::Prompts, tr("Describiendo las imágenes…"));
    m_chat.ask(m_model,
               {{QStringLiteral("system"),
                 QStringLiteral("You prepare pictures for a narrated video. You get its title and, for each scene, what is said (narracion) and sometimes a hint of what to show (imagen), in Spanish. "
                                "Fill in the fields in English only; translate every word.\n"
                                "period: the historical period and place if the video is set in one, with its typical buildings and clothes, in under 12 words "
                                "('ancient Rome, 1st century, marble columns, togas and tunics'). Empty if it is set today or in an imaginary world.\n"
                                "character: only if the same person or creature leads the whole video: how many, age, hair, hat and coat or shirt, never shoes, in under 15 words, starting like '1man, solo' or '1woman, solo' "
                                "('1man, solo, elderly man with white beard, navy coat, wool cap'), or 'no humans, ' and what it looks like if the video says it is an animal or a robot. Take it from the video, not from these examples, and say only what it has, never what it lacks. Never the job or the name. "
                                "Empty if nobody leads it; a narrator who only looks at things is not a character, but one who says who or what they are is.\n"
                                "scenes: one per scene, in the same order:\n"
                                "- english: the narration of that scene, translated to English.\n"
                                "- subject: the one thing the narration of that scene talks about, as something that can be seen, with its material and color, in 6 to 15 words. Name the whole animal or object, not only a part of it. Not the character, who is added apart. Turn abstract ideas into a concrete object.\n"
                                "- people: who is seen besides the character, also in the background; a market or a street has a crowd.\n"
                                "- with_character: true if the character is seen in that scene; true in most scenes if there is a character.\n"
                                "- action: what is happening, in under 10 words.\n"
                                "- place: where and at what time of day, in under 10 words.\n"
                                "- shot: vary it from one scene to the next.\n"
                                "No written text, signs or screens with letters. No art style words. People are adults, fully clothed, suitable for all audiences.")},
                {QStringLiteral("user"), QStringLiteral("Video: %1\n%2").arg(m_title, QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)))}},
               options);
}

// Sin Ollama, o si no contesta bien: se traduce lo que haya.
void StoryController::translatePrompts()
{
    QStringList models;
    QJsonObject request = m_ai->toEnglish({}, models);
    for (const QString& id : models)
        if (const ai::ModelInfo* m = ai::findModel(id); m && !ai::isModelInstalled(*m)) {
            if (m_step == Step::Download) { // ya se intentó
                finish(tr("No se pudo descargar el modelo: %1").arg(m->name));
                return;
            }
            setStep(Step::Download, tr("Descargando %1…").arg(m->name), 0.0);
            m_downloader.start(*m);
            return;
        }
    QJsonArray texts;
    for (const story::Scene& s : m_scenes)
        texts.append(QString::fromStdString(!s.visual.empty() ? s.visual : !s.narration.empty() ? s.narration : s.heading));
    request["texts"] = texts;
    setStep(Step::Translate, tr("Describiendo las imágenes…"));
    m_job = m_worker.submit(request);
}

void StoryController::onPrompts(const QStringList& prompts)
{
    const bool usable = size_t(prompts.size()) == m_scenes.size()
                        && std::all_of(m_queue.begin(), m_queue.end(), [&](size_t i) { return !prompts[qsizetype(i)].trimmed().isEmpty(); });
    if (!usable) {
        if (m_step == Step::Translate)
            finish(tr("No se pudieron preparar las descripciones de las imágenes."));
        else
            m_attempts < 2 ? askPrompts() : translatePrompts();
        return;
    }
    for (size_t i : m_queue)
        if (m_scenes[i].prompt.empty()) {
            QString prompt = prompts[qsizetype(i)].simplified();
            while (prompt.endsWith(u'.'))
                prompt.chop(1); // detrás va el estilo
            m_scenes[i].prompt = prompt.toStdString();
        }
    edited();
    m_worker.shutdown();
    nextPicture();
}

void StoryController::nextPicture()
{
    if (m_queue.empty()) {
        finish({});
        emit picturesReady();
        return;
    }
    if (m_drawn == 0)
        m_drawClock.start();
    const QString id = m_options.value("style").toString();
    const auto style = std::find_if(std::begin(kPictureStyles), std::end(kPictureStyles), [&](const PictureStyle& s) { return id == QLatin1String(s.id); });
    ai::ImageRequest r;
    r.prompt = QString::fromStdString(m_scenes[m_queue.front()].prompt) + QStringLiteral(", ")
               + QString::fromLatin1(style != std::end(kPictureStyles) ? style->prompt : kPictureStyles[0].prompt);
    r.negative = kAvoid;
    r.model = m_options.value("model").toString();
    r.size = m_ai->imageSize(m_options.value("megapixels", 0.55).toDouble());
    setStep(Step::Pictures, tr("Creando la imagen %1 de %2…").arg(m_drawn + 1).arg(m_toDraw), double(m_drawn) / m_toDraw);
    m_images.setAddress(QUrl(m_ai->imageServer().value("address").toString()));
    m_images.generate(r);
}

void StoryController::onPicture(const QList<ai::GeneratedImage>& images)
{
    if (m_step != Step::Pictures || m_queue.empty())
        return;
    const QByteArray png = images.isEmpty() ? QByteArray() : images.first().png;
    const QString path = m_ai->generatedFolder() + QStringLiteral("/guion-imagen-%1.png").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
    QSaveFile file(path);
    if (QImage::fromData(png).isNull() || !file.open(QIODevice::WriteOnly) || file.write(png) != png.size() || !file.commit()) {
        finish(tr("No se pudo guardar la imagen en «%1».").arg(QDir::toNativeSeparators(path)));
        return;
    }
    story::Scene& s = m_scenes[m_queue.front()];
    s.picture = path.toStdString();
    s.usePicture = true;
    s.mediaId = kNoId;
    m_queue.erase(m_queue.begin());
    ++m_drawn;
    emit scenesChanged();
    edited();
    nextPicture();
}

// --- La creación ---

QString StoryController::narration() const
{
    // Una escena sin punto final lo lleva al leerla: así la voz hace la pausa.
    QStringList parts;
    for (const story::Scene& s : m_scenes) {
        QString text = QString::fromStdString(s.narration).simplified();
        if (!text.isEmpty() && text.back().isLetterOrNumber())
            text += u'.';
        parts << text;
    }
    return parts.join(u' ');
}

void StoryController::create(const QVariantMap& options)
{
    if (busy() || !m_project || !m_ai)
        return;
    m_error.clear();
    if (!ready())
        m_error = tr("Hay escenas sin narración. Escríbela o quita la escena.");
    else if (wordsIn(m_scenes) > kMaxWords)
        m_error = tr("El guion tiene %1 palabras y el máximo son %2 (unos 4 minutos).").arg(wordsIn(m_scenes)).arg(kMaxWords);
    else if (options.value("voice").toString().isEmpty())
        m_error = tr("Elige una voz.");
    else if (!m_ai->reserve(tr("Preparando…"), 5'800'000'000))
        m_error = tr("Espera a que termine la tarea de IA en curso.");
    if (!m_error.isEmpty()) {
        emit changed();
        return;
    }
    m_options = options;
    if (m_draftTimer.isActive())
        saveDraft();

    const QString voiceKey = QStringLiteral("%1|%2|%3").arg(options.value("voice").toString()).arg(options.value("speed", 1.0).toDouble()).arg(narration());
    if (m_voice.key != voiceKey)
        m_voice = {voiceKey, {}};
    QStringList needed{ai::defaultTranscriptionModel(), ai::defaultVadModel()};
    m_ai->voiceRequest({}, options.value("voice").toString(), 1.0, {}, needed);
    if (!options.value("musicStyle").toString().isEmpty())
        needed << ai::musicModel();
    m_downloads.clear();
    for (const QString& id : needed)
        if (const ai::ModelInfo* m = ai::findModel(id); m && !ai::isModelInstalled(*m) && !m_downloads.contains(id)) {
            if (!m->downloadable()) {
                finish(tr("Falta el modelo «%1», que no se descarga desde aquí. Elige otra voz.").arg(m->name));
                return;
            }
            m_downloads << id;
        }
    setStep(Step::Download, tr("Preparando…"));
    next();
}

void StoryController::next()
{
    if (!m_project || !m_ai) {
        finish({});
        return;
    }
    if (!m_downloads.isEmpty()) {
        const ai::ModelInfo* m = ai::findModel(m_downloads.takeFirst());
        setStep(Step::Download, tr("Descargando %1…").arg(m->name), 0.0);
        m_downloader.start(*m);
        return;
    }
    if (m_drawing) { // ya está el modelo de traducción
        translatePrompts();
        return;
    }
    const bool newMusic = !m_options.value("musicStyle").toString().isEmpty();
    const int steps = newMusic ? 3 : 2;
    if (m_voice.path.isEmpty() || !QFile::exists(m_voice.path)) {
        const QString output = m_ai->generatedFolder() + QStringLiteral("/guion-voz-%1.wav").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
        QStringList models;
        m_voice.path.clear();
        m_wordsKey.clear();
        setStep(Step::Voice, tr("Creando la voz (1 de %1)…").arg(steps), 0.0);
        m_job = m_worker.submit(m_ai->voiceRequest(narration(), m_options.value("voice").toString(), m_options.value("speed", 1.0).toDouble(), output, models));
        return;
    }
    if (m_wordsKey != m_voice.key) {
        const ai::ModelInfo* whisper = ai::findModel(ai::defaultTranscriptionModel());
        setStep(Step::Words, tr("Ajustando las escenas a la voz (2 de %1)…").arg(steps), 0.0);
        m_job = m_worker.submit({{"type", QLatin1String(ai::protocol::kTranscribe)},
                                 {"media", m_voice.path},
                                 {"model", ai::modelPath(*whisper)},
                                 {"modelName", whisper->id},
                                 {"vadModel", ai::modelPath(*ai::findModel(ai::defaultVadModel()))},
                                 {"language", "es"}});
        return;
    }
    if (newMusic) {
        const auto voice = engine::probeMediaItem(QDir::toNativeSeparators(m_voice.path).toStdString(), nullptr);
        m_musicRequest = {};
        m_musicRequest.description = m_options.value("musicStyle").toString();
        if (!m_musicRequest.description.contains(QLatin1String("instrumental"), Qt::CaseInsensitive))
            m_musicRequest.description += QStringLiteral(", instrumental");
        // De diez en diez segundos: un cambio pequeño del guion no obliga a crearla otra vez.
        m_musicRequest.seconds = std::clamp(std::ceil(((voice ? toSeconds(voice->duration) : 60.0) + 2) / 10) * 10, ai::kMusicMinSeconds, ai::kMusicMaxSeconds);
        const QString key = QStringLiteral("%1|%2").arg(m_musicRequest.seconds).arg(m_musicRequest.description);
        if (m_tune.key != key || !QFile::exists(m_tune.path)) {
            m_worker.shutdown(); // deja libre la tarjeta
            m_tune = {key, {}};
            setStep(Step::Music, tr("Creando la música (3 de 3)…"), 0.0);
            m_music.generate(m_musicRequest, m_ai->generatedFolder());
            return;
        }
    }
    build();
}

void StoryController::build()
{
    const auto probe = [](const QString& path) { return engine::probeMediaItem(QDir::toNativeSeparators(path).toStdString(), nullptr); };
    story::Build b;
    b.title = (m_title.isEmpty() ? tr("Guion") : m_title).toStdString();
    b.scenes = m_scenes;
    b.words = m_spoken;
    b.subtitles = m_options.value("subtitles", true).toBool();
    b.subtitleStyle = m_options.value("subtitleStyle").toString().toStdString();
    b.voiceTrack = tr("Voz").toStdString();
    b.musicTrack = tr("Música").toStdString();
    b.subtitleTrack = tr("Subtítulos").toStdString();
    const auto voice = probe(m_voice.path);
    if (!voice) {
        m_voice = {};
        finish(tr("No se pudo leer el audio creado."));
        return;
    }
    b.voice = *voice;
    if (!m_options.value("musicStyle").toString().isEmpty()) {
        const auto music = probe(m_tune.path);
        if (!music) {
            m_tune = {};
            finish(tr("No se pudo leer el audio creado."));
            return;
        }
        b.music = *music;
    } else if (const MediaItem* own = m_project->project().findMedia(Id(m_options.value("musicMedia").toLongLong()))) {
        b.music = *own;
    }
    b.voiceGainDb = levelGain(b.voice, b.voice.duration);
    if (!b.music.path.empty())
        b.musicGainDb = levelGain(b.music, b.voice.duration);
    // Las imágenes creadas entran en la biblioteca con el montaje. La que ya no esté deja su texto.
    std::vector<std::pair<size_t, MediaItem>> pictures;
    for (size_t i = 0; i < b.scenes.size(); ++i)
        if (story::Scene& s = b.scenes[i]; s.usePicture) {
            s.mediaId = kNoId;
            if (auto item = probe(QString::fromStdString(s.picture))) {
                if (!s.heading.empty())
                    item->name = s.heading;
                pictures.push_back({i, std::move(*item)});
            }
        }
    const Project& before = m_project->project();
    const bool compound = before.duration() > 0;
    const FramePos at = before.duration();
    const bool ok = m_project->applyEdit(tr("Guion a video"), [&](Project& p) {
        for (const auto& [scene, item] : pictures) {
            const auto same = std::find_if(p.media.begin(), p.media.end(), [&](const MediaItem& m) { return m.path == item.path; });
            b.scenes[scene].mediaId = same != p.media.end() ? same->id : edit::addMedia(p, item);
        }
        return story::build(p, b);
    });
    finish(ok ? QString() : tr("No se pudo montar el video con estas escenas."));
    if (!ok)
        return;
    m_project->player()->seekFrame(at);
    emit m_project->notice(compound ? tr("El video está al final de la línea de tiempo, en un clip compuesto: haz doble clic en él para editarlo.")
                                    : tr("El video está en la línea de tiempo. Cada parte tiene su pista."));
    emit created();
}
