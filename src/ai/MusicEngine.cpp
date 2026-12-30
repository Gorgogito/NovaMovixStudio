#include "ai/MusicEngine.h"

#include "ai/ModelCatalog.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <algorithm>

namespace movix::ai {

double MusicProgress::read(const QString& line)
{
    // Reparto medido con pistas de 30 a 240 s: preparar, componer, sintetizar y pasar a audio.
    constexpr double kPlan = 0.1, kCompose = 0.55, kRender = 0.78;
    static const QRegularExpression step(QStringLiteral("^\\[LM\\] Music step (\\d+)"));
    double value = m_value;
    if (const auto m = step.match(line); m.hasMatch())
        value = kPlan + (kCompose - kPlan) * std::min(1.0, m.captured(1).toDouble() / std::max(1.0, m_steps));
    else if (line.startsWith(QLatin1String("[LM] Plan step")))
        value = kPlan / 2;
    else if (line.startsWith(QLatin1String("[Render] Conditions")))
        value = kCompose;
    else if (line.startsWith(QLatin1String("[Render] Song")))
        value = kCompose + (kRender - kCompose) * std::min(1.0, double(++m_songs) / m_count);
    else if (line.startsWith(QLatin1String("[Render] Audio")))
        value = kRender + (0.99 - kRender) * std::min(1.0, double(++m_audios) / m_count);
    m_value = std::max(m_value, value);
    return m_value;
}

MusicEngine::MusicEngine(QObject* parent)
    : ToolEngine(QStringLiteral("movix-music"), QStringLiteral("musica"), parent)
{
}

void MusicEngine::generate(const MusicRequest& r, const QString& folder)
{
    if (busy())
        return;
    const ModelInfo* model = findModel(musicModel());
    const QTemporaryDir& work = prepare(folder);
    const int count = std::clamp(r.count, 1, 3);
    const double seconds = std::clamp(r.seconds, kMusicMinSeconds, kMusicMaxSeconds);
    m_progress.emplace(seconds, count);

    const qint64 seed = r.seed >= 0 ? r.seed : QRandomGenerator::global()->bounded(1, 1'000'000'000);
    const QJsonObject json{{"caption", r.description}, {"lyrics", ""}, // sin letra = instrumental
                           {"duration", seconds}, {"lm_seed", seed}, {"seed", seed}, {"lm_batch_size", count},
                           {"streaming", false}, {"output_format", "wav16"}};
    QFile file(work.filePath(QStringLiteral("peticion.json")));
    const bool written = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(json).toJson()) > 0;
    file.close();

    const auto path = [&](size_t i) { return QDir::toNativeSeparators(modelFilePath(*model, model->files[i].name)); };
    start({"--lm", path(0), "--dit", path(1), "--decoder", path(2), "--request", QDir::toNativeSeparators(file.fileName()),
           "--out", QDir::toNativeSeparators(work.filePath(QStringLiteral("musica.wav"))), "--low-vram"},
          QProcessEnvironment::systemEnvironment(), written);
}

QStringList MusicEngine::results(const QTemporaryDir& work) const
{
    QStringList files;
    for (const QString& name : QDir(work.path()).entryList({QStringLiteral("*.wav")}, QDir::Files, QDir::Name))
        files << work.filePath(name);
    return files;
}

QString MusicEngine::message(bool started, bool noMemory) const
{
    return !started   ? tr("No se pudo iniciar el programa que crea la música (movix-music). Vuelve a instalar Nova MovixStudio.")
           : noMemory ? tr("No hay memoria suficiente en la tarjeta gráfica para crear la música. Cierra otros programas que la usen o pide menos duración.")
                      : tr("No se pudo crear la música. Prueba otra vez o con otra descripción.");
}

} // namespace movix::ai
