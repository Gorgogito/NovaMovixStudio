#include "ai/VoiceClone.h"

#include "ai/SpeechText.h"
#include "ai/Tts.h"
#include "media/AudioDecoder.h"

#include <tts-cpp/chatterbox/engine.h>

#include <QString>
#include <QTemporaryDir>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

namespace movix::ai {

namespace {

using tts_cpp::chatterbox::Engine;
using tts_cpp::chatterbox::EngineOptions;
using tts_cpp::chatterbox::SynthesisParams;

constexpr double kGood = 0.10;     // diferencia con lo oído que se da por buena sin repetir
constexpr double kDoubtful = 0.25; // por encima, se avisa
constexpr double kMaxSample = 30.0;

EngineOptions engineOptions(const std::string& folder)
{
    systemInfo(); // carga los backends de ggml una sola vez para Whisper y para esto
    EngineOptions o;
    o.t3_gguf_path = folder + "/" + kCloneTextModel;
    o.s3gen_gguf_path = folder + "/" + kCloneSoundModel;
    o.n_gpu_layers = 99;
    o.language = "es";
    return o;
}

void setError(std::string* error, const std::string& message)
{
    if (error)
        *error = message;
}

// Avisa al motor si se cancela mientras genera.
class CancelWatch {
public:
    CancelWatch(Engine& engine, const CancelFn& cancel)
    {
        if (cancel)
            m_thread = std::thread([this, &engine, &cancel] {
                while (!m_done) {
                    if (cancel())
                        engine.cancel();
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
            });
    }
    ~CancelWatch()
    {
        m_done = true;
        if (m_thread.joinable())
            m_thread.join();
    }

private:
    std::atomic<bool> m_done{false};
    std::thread m_thread;
};

// Quita el silencio de los extremos, dejando un poco de aire.
std::vector<float> trimmed(const std::vector<float>& pcm)
{
    constexpr size_t block = kCloneSampleRate / 100, air = kCloneSampleRate / 16;
    size_t first = pcm.size(), last = 0;
    for (size_t i = 0; i < pcm.size(); i += block) {
        const size_t end = std::min(pcm.size(), i + block);
        double sum = 0;
        for (size_t k = i; k < end; ++k)
            sum += double(pcm[k]) * pcm[k];
        if (std::sqrt(sum / double(end - i)) > 0.004) {
            first = std::min(first, i);
            last = end;
        }
    }
    if (first >= last)
        return {};
    first = first > air ? first - air : 0;
    last = std::min(pcm.size(), last + air);
    return {pcm.begin() + std::ptrdiff_t(first), pcm.begin() + std::ptrdiff_t(last)};
}

} // namespace

bool learnVoice(const std::string& modelFolder, const std::string& samplePath, const std::string& voiceFile, std::string* error,
                const ProgressFn& progress, const CancelFn& cancel)
{
    media::AudioDecoder decoder;
    if (!decoder.open(samplePath, kCloneSampleRate, 1, error))
        return false;
    std::vector<float> pcm;
    media::AudioChunk chunk;
    while (pcm.size() < size_t(kMaxSample * kCloneSampleRate) && decoder.read(chunk))
        pcm.insert(pcm.end(), chunk.samples.begin(), chunk.samples.begin() + chunk.frames);
    if (double(pcm.size()) / kCloneSampleRate < kMinVoiceSample) {
        setError(error, "La muestra es muy corta: hacen falta al menos 5 segundos de voz, y mejor entre 10 y 15.");
        return false;
    }
    if (double(trimmed(pcm).size()) / kCloneSampleRate < kMinVoiceSample) {
        setError(error, "En la muestra casi no se oye voz. Graba entre 10 y 15 segundos hablando seguido, cerca del micrófono.");
        return false;
    }
    if (progress)
        progress(0.1);
    // El motor lee la muestra de un WAV: es temporal y se borra al terminar.
    QTemporaryDir dir;
    const std::string wav = dir.filePath(QStringLiteral("muestra.wav")).toStdString();
    if (!dir.isValid() || !writeWav(wav, pcm, kCloneSampleRate, 1, error))
        return false;
    try {
        Engine engine(engineOptions(modelFolder));
        if (progress)
            progress(0.5);
        if (cancel && cancel()) {
            setError(error, "cancelado");
            return false;
        }
        engine.save_voice_file(wav, voiceFile);
    } catch (const std::exception& e) {
        setError(error, std::string("No se pudo aprender la voz: ") + e.what());
        return false;
    }
    if (progress)
        progress(1.0);
    return true;
}

bool synthesizeClone(const std::string& modelFolder, const std::string& voiceFile, const std::string& text, const CloneOptions& options,
                     CloneResult& out, std::string* error, const ProgressFn& progress, const CancelFn& cancel)
{
    out = {};
    const QStringList parts = splitForSpeech(spellNumbers(QString::fromStdString(text)));
    if (parts.isEmpty()) {
        setError(error, "No hay texto que leer.");
        return false;
    }
    try {
        Engine engine(engineOptions(modelFolder));
        if (!voiceFile.empty())
            engine.set_voice_file(voiceFile);
        QTemporaryDir dir;
        const std::string wav = dir.filePath(QStringLiteral("trozo.wav")).toStdString();
        const std::vector<float> pause(size_t(kCloneSampleRate * 0.18), 0.0f);
        for (qsizetype p = 0; p < parts.size(); ++p) {
            std::vector<float> best;
            double bestDifference = 2.0;
            for (int attempt = 0; attempt < std::max(1, options.attempts) && bestDifference > kGood; ++attempt) {
                if (cancel && cancel()) {
                    setError(error, "cancelado");
                    return false;
                }
                SynthesisParams params;
                params.seed = options.seed + attempt * 101;
                std::vector<float> audio;
                {
                    CancelWatch watch(engine, cancel);
                    audio = trimmed(engine.synthesize(parts[p].toStdString(), params).pcm);
                }
                out.retries += attempt > 0;
                double difference = audio.empty() ? 1.0 : 0.0;
                if (!audio.empty() && !options.whisperModel.empty()) {
                    std::vector<float> pcm;
                    core::Transcript heard;
                    TranscribeOptions to;
                    to.language = "es";
                    if (!writeWav(wav, audio, kCloneSampleRate, 1, error) || !loadSpeechAudio(wav, pcm, error)
                        || !transcribe(options.whisperModel, pcm, to, heard, error, {}, cancel))
                        return false;
                    QString said;
                    for (const auto& w : heard.words)
                        said += QString::fromStdString(w.text) + QLatin1Char(' ');
                    difference = speechDifference(parts[p], said);
                }
                if (difference < bestDifference) {
                    bestDifference = difference;
                    best = std::move(audio);
                }
            }
            if (bestDifference > kDoubtful)
                out.doubtful.push_back(parts[p].toStdString());
            if (!out.audio.empty() && !best.empty())
                out.audio.insert(out.audio.end(), pause.begin(), pause.end());
            out.audio.insert(out.audio.end(), best.begin(), best.end());
            if (progress)
                progress(double(p + 1) / double(parts.size()));
        }
    } catch (const std::exception& e) {
        setError(error, cancel && cancel() ? "cancelado" : std::string("La síntesis de voz falló: ") + e.what());
        return false;
    }
    if (out.audio.empty()) {
        setError(error, "No se pudo pronunciar el texto.");
        return false;
    }
    return true;
}

} // namespace movix::ai
