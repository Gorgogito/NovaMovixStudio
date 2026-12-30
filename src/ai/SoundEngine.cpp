#include "ai/SoundEngine.h"

#include "ai/ModelCatalog.h"
#include "ai/Tts.h"
#include "media/AudioDecoder.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace movix::ai {

namespace {
constexpr int kSampleRate = 48000;
}

bool polishSound(std::vector<float>& samples, int sampleRate)
{
    if (!std::all_of(samples.begin(), samples.end(), [](float v) { return std::isfinite(v); }))
        return false;
    // Paso alto de 30 Hz (Butterworth de 4.º orden, en dos secciones).
    const double w = 2 * std::numbers::pi * 30 / sampleRate;
    for (const double q : {0.541, 1.307}) {
        const double alpha = std::sin(w) / (2 * q), a0 = 1 + alpha;
        const double b0 = (1 + std::cos(w)) / 2 / a0, b1 = -(1 + std::cos(w)) / a0;
        const double a1 = -2 * std::cos(w) / a0, a2 = (1 - alpha) / a0;
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (float& v : samples) {
            const double x = v, y = b0 * x + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1, x1 = x, y2 = y1, y1 = y;
            v = float(y);
        }
    }
    const auto fade = [&](size_t length, auto&& at) {
        for (size_t i = 0; i < length; ++i)
            at(i) *= float(i) / float(length);
    };
    fade(std::min(samples.size() / 2, size_t(sampleRate / 200)), [&](size_t i) -> float& { return samples[i]; });
    fade(std::min(samples.size() / 2, size_t(sampleRate / 50)), [&](size_t i) -> float& { return samples[samples.size() - 1 - i]; });
    float peak = 0;
    for (const float v : samples)
        peak = std::max(peak, std::abs(v));
    if (peak < 1e-3f)
        return false;
    const float gain = std::min(8.0f, 0.708f / peak);
    for (float& v : samples)
        v *= gain;
    return true;
}

SoundEngine::SoundEngine(QObject* parent)
    : ToolEngine(QStringLiteral("movix-sound"), QStringLiteral("sonido"), parent)
{
}

void SoundEngine::generate(const SoundRequest& r, const QString& folder)
{
    if (busy())
        return;
    const ModelInfo* model = findModel(soundModel());
    const QTemporaryDir& work = prepare(folder);
    m_count = std::clamp(r.count, 1, 3);
    m_done = 0;
    m_value = 0;
    const qint64 seed = r.seed >= 0 ? r.seed : QRandomGenerator::global()->bounded(1, 1'000'000'000);
    QJsonArray requests;
    for (int i = 0; i < m_count; ++i)
        requests.append(QJsonObject{{"id", QString::number(i + 1)},
                                    {"text", r.description},
                                    {"options", QJsonObject{{"duration_sec", QString::number(std::clamp(r.seconds, kSoundMinSeconds, kSoundMaxSeconds), 'f', 1)},
                                                            {"num_steps", QString::number(std::clamp(r.steps, 10, 100))},
                                                            {"seed", QString::number(seed + i)}}}});
    QFile file(work.filePath(QStringLiteral("peticion.json")));
    const bool written = file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(requests).toJson()) > 0;
    file.close();

    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // Con esta extensión de NVIDIA el modelo solo da ruido (comprobado con audio.cpp 0.9.5 y 0.9.9).
    environment.insert(QStringLiteral("GGML_VK_DISABLE_COOPMAT2"), QStringLiteral("1"));
    start({"--task", "gen", "--family", "moss_soundeffect", "--model", QDir::toNativeSeparators(modelFilePath(*model, model->files.front().name)),
           "--backend", "vulkan", "--request-sequence", QDir::toNativeSeparators(file.fileName()),
           "--out-dir", QDir::toNativeSeparators(work.filePath(QStringLiteral("sonidos"))), "--out-format", "float32"},
          environment, written);
}

double SoundEngine::read(const QString& line)
{
    // «[PASO] 12/100»: lo añade nuestro puerto de audio.cpp.
    static const QRegularExpression step(QStringLiteral("^\\[PASO\\] (\\d+)/(\\d+)$"));
    if (const auto m = step.match(line); m.hasMatch()) {
        const double part = m.captured(1).toDouble() / std::max(1.0, m.captured(2).toDouble());
        m_value = std::max(m_value, 0.05 + 0.93 * std::min(1.0, (m_done + part) / m_count));
        if (part >= 1)
            ++m_done;
    }
    return m_value;
}

QStringList SoundEngine::results(const QTemporaryDir& work) const
{
    QStringList files;
    for (int i = 1; i <= m_count; ++i)
        if (const QString path = work.filePath(QStringLiteral("sonidos/%1.wav").arg(i)); QFile::exists(path))
            files << path;
    return files;
}

bool SoundEngine::save(const QString& from, const QString& to) const
{
    media::AudioDecoder decoder;
    if (!decoder.open(from.toStdString(), kSampleRate, 1, nullptr))
        return false;
    std::vector<float> samples;
    media::AudioChunk chunk;
    while (decoder.read(chunk))
        samples.insert(samples.end(), chunk.samples.begin(), chunk.samples.begin() + chunk.frames);
    return polishSound(samples, kSampleRate) && writeWav(to.toStdString(), samples, kSampleRate, 1);
}

QString SoundEngine::message(bool started, bool noMemory) const
{
    return !started   ? tr("No se pudo iniciar el programa que crea los sonidos (movix-sound). Vuelve a instalar Nova MovixStudio.")
           : noMemory ? tr("No hay memoria suficiente en la tarjeta gráfica para crear el sonido: hacen falta unos 5,5 GB libres. Cierra otros programas que la usen.")
                      : tr("No se pudo crear el sonido. Prueba otra vez o con otra descripción.");
}

} // namespace movix::ai
