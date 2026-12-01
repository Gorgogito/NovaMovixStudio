#include "record/Recorder.h"

#include "media/Encoder.h"
#include "playback/AudioRecorder.h"
#include "record/AudioClock.h"

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <thread>

namespace movix::record {

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kMaxSide = 4096; // el límite de los codificadores H.264 de las tarjetas gráficas
constexpr double kFirstFrameSeconds = 8.0;

std::filesystem::path fsPath(const std::string& utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

const char* suffix(Track track)
{
    switch (track) {
    case Track::Screen: return " - pantalla.mkv";
    case Track::Camera: return " - cámara.mkv";
    case Track::Microphone: return " - micrófono.wav";
    case Track::System: return " - sistema.wav";
    }
    return "";
}

// Tamaño del video: el de la primera imagen, par y dentro de lo que admiten los codificadores.
std::pair<int, int> outputSize(int width, int height)
{
    const double scale = std::min(1.0, double(kMaxSide) / std::max(width, height));
    return {std::max(2, int(std::lround(width * scale)) & ~1), std::max(2, int(std::lround(height * scale)) & ~1)};
}

// Pasa las imágenes capturadas a NV12 (BT.709, rango limitado) del tamaño del video, con franjas
// negras si cambia la proporción (una ventana que se redimensiona).
class Nv12Image {
public:
    Nv12Image(int width, int height) : m_width(width), m_height(height), m_data(size_t(width) * size_t(height) * 3 / 2) { clear(); }
    ~Nv12Image() { sws_freeContext(m_sws); }
    Nv12Image(const Nv12Image&) = delete;
    Nv12Image& operator=(const Nv12Image&) = delete;

    const uint8_t* data() const { return m_data.data(); }

    bool set(const AVFrame& frame)
    {
        const double fit = std::min(double(m_width) / frame.width, double(m_height) / frame.height);
        const int w = std::min(m_width, std::max(2, int(std::lround(frame.width * fit)) & ~1));
        const int h = std::min(m_height, std::max(2, int(std::lround(frame.height * fit)) & ~1));
        const int x = ((m_width - w) / 2) & ~1, y = ((m_height - h) / 2) & ~1;
        if (w != m_fitW || h != m_fitH) {
            clear();
            m_fitW = w, m_fitH = h;
        }
        m_sws = sws_getCachedContext(m_sws, frame.width, frame.height, AVPixelFormat(frame.format), w, h, AV_PIX_FMT_NV12,
                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
        if (!m_sws)
            return false;
        const int* bt709 = sws_getCoefficients(SWS_CS_ITU709);
        const int* bt601 = sws_getCoefficients(SWS_CS_ITU601);
        const bool rgb = frame.format == AV_PIX_FMT_BGRA || frame.format == AV_PIX_FMT_BGR0 || frame.format == AV_PIX_FMT_RGB24
                         || frame.format == AV_PIX_FMT_BGR24;
        const bool full = rgb || frame.color_range == AVCOL_RANGE_JPEG;
        sws_setColorspaceDetails(m_sws, rgb ? bt709 : bt601, full ? 1 : 0, bt709, 0, 0, 1 << 16, 1 << 16);
        uint8_t* planes[2] = {m_data.data() + size_t(y) * size_t(m_width) + size_t(x),
                              m_data.data() + size_t(m_width) * size_t(m_height) + size_t(y / 2) * size_t(m_width) + size_t(x)};
        const int strides[2] = {m_width, m_width};
        return sws_scale(m_sws, frame.data, frame.linesize, 0, frame.height, planes, strides) == h;
    }

private:
    void clear()
    {
        const size_t luma = size_t(m_width) * size_t(m_height);
        std::memset(m_data.data(), 16, luma);
        std::memset(m_data.data() + luma, 128, m_data.size() - luma);
    }

    int m_width, m_height, m_fitW = 0, m_fitH = 0;
    std::vector<uint8_t> m_data;
    SwsContext* m_sws = nullptr;
};

} // namespace

struct Recorder::Impl {
    Settings settings;
    std::string videoCodec;

    // Arranque: cada hilo avisa cuando su fuente está lista y espera la señal de salida.
    std::mutex mutex;
    std::condition_variable changed;
    int ready = 0;
    bool go = false;
    bool abort = false;
    std::string startError;

    std::atomic<bool> stopping = false;
    Clock::time_point t0;
    std::atomic<double> end = 0.0; // duración final (al detener)

    std::vector<std::thread> threads;
    std::vector<RecordedFile> files;
    std::vector<double> markers;
    std::vector<std::string> warnings;
    std::string pendingError;
    std::array<std::atomic<float>, kTrackCount> levels{};
    bool recording = false;

    double elapsed() const { return std::chrono::duration<double>(Clock::now() - t0).count(); }

    void fail(const std::string& message)
    {
        std::lock_guard lock(mutex);
        if (std::find(warnings.begin(), warnings.end(), message) != warnings.end())
            return;
        warnings.push_back(message);
        if (pendingError.empty())
            pendingError = message;
    }

    std::string path(Track track) const
    {
        const std::u8string full = (fsPath(settings.folder) / fsPath(settings.name + suffix(track))).u8string();
        return std::string(full.begin(), full.end());
    }

    // Avisa de que la fuente está lista (o no) y espera la salida. false: no hay que grabar.
    bool waitForStart(const std::string& error)
    {
        std::unique_lock lock(mutex);
        if (!error.empty() && startError.empty())
            startError = error;
        ++ready;
        changed.notify_all();
        changed.wait(lock, [this] { return go || abort; });
        return go && error.empty();
    }

    void recordVideo(Track track)
    {
        std::string error;
        std::unique_ptr<VideoSource> source = track == Track::Screen ? openScreen(*settings.screen, &error)
                                                                     : openCamera(*settings.camera, &error);
        std::shared_ptr<AVFrame> frame;
        if (source) {
            const auto limit = Clock::now() + std::chrono::duration<double>(kFirstFrameSeconds);
            while (!(frame = source->latest()) && Clock::now() < limit && source->error().empty())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (!frame)
                error = source->error().empty() ? (track == Track::Screen ? "La pantalla o ventana elegida no entrega imagen."
                                                                          : "La cámara no entrega imagen.")
                                                : source->error();
        }
        media::Encoder encoder;
        std::unique_ptr<Nv12Image> image;
        const std::string file = path(track);
        if (frame) {
            const auto [width, height] = outputSize(frame->width, frame->height);
            media::EncoderSettings e;
            e.path = file;
            e.hasAudio = false;
            e.video.codec = videoCodec;
            e.video.width = width;
            e.video.height = height;
            e.video.fpsNum = settings.fps;
            e.video.fpsDen = 1;
            e.video.quality = 20;
            if (videoCodec == "libx264")
                e.video.preset = "veryfast"; // a la par de la grabación
            std::string why;
            if (!encoder.open(e, &why) || !encoder.acceptsNv12())
                error = "No se pudo crear el video: " + (why.empty() ? videoCodec : why);
            else
                image = std::make_unique<Nv12Image>(width, height);
        }
        if (!waitForStart(error)) {
            encoder.abort();
            return;
        }
        std::int64_t written = 0;
        std::shared_ptr<AVFrame> shown;
        bool broken = false;
        // Fotogramas a ritmo fijo: en cada instante se escribe la imagen más reciente.
        for (;;) {
            const bool last = stopping;
            const std::int64_t due = last ? std::max<std::int64_t>(1, std::llround(end.load() * settings.fps))
                                          : std::int64_t(std::floor(elapsed() * settings.fps)) + 1;
            if (written < due && !broken) {
                if (auto latest = source->latest(); latest && latest != shown) {
                    shown = latest;
                    if (!image->set(*shown))
                        fail("No se pudo convertir una imagen capturada.");
                }
                if (!encoder.writeVideoNv12(image->data())) {
                    fail("No se pudo escribir el video: " + encoder.lastError());
                    broken = true;
                }
                ++written;
                continue; // si va atrasado, se pone al día
            }
            if (last)
                break;
            if (!source->error().empty())
                fail(source->error());
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        std::string why;
        if (!encoder.finish(&why))
            fail("No se pudo terminar el video: " + why);
    }

    void recordAudio(Track track)
    {
        const bool system = track == Track::System;
        const int channels = system ? 2 : 1;
        playback::AudioRecorder device;
        media::Encoder encoder;
        media::EncoderSettings e;
        e.path = path(track);
        e.hasVideo = false;
        e.audio.codec = "pcm_s16le";
        e.audio.sampleRate = playback::AudioRecorder::kSampleRate;
        e.audio.channels = channels;
        std::string error, why;
        if (!encoder.open(e, &why))
            error = "No se pudo crear el archivo de audio: " + why;
        playback::AudioRecorder::Options options;
        options.device = system ? *settings.system : *settings.microphone;
        options.nullBackend = settings.nullAudio;
        options.loopback = system;
        options.channels = channels;
        if (error.empty() && !device.start(options, &why))
            error = why;
        if (!waitForStart(error)) {
            device.stop();
            encoder.abort();
            return;
        }
        device.take(); // lo capturado antes de la salida no cuenta
        AudioClock clock(playback::AudioRecorder::kSampleRate, channels);
        std::vector<float> out;
        bool broken = false;
        auto write = [&] {
            if (!out.empty() && !broken && !encoder.writeAudio(out.data(), int(out.size() / size_t(channels)))) {
                fail("No se pudo escribir el audio: " + encoder.lastError());
                broken = true;
            }
            out.clear();
        };
        for (;;) {
            const bool last = stopping;
            Clock::time_point arrived{};
            const std::vector<float> samples = device.take(&arrived);
            float peak = 0.0f;
            for (float v : samples)
                peak = std::max(peak, std::abs(v));
            auto& level = levels[size_t(track)];
            level = std::max(peak, level.load() * 0.8f);
            const double now = elapsed();
            if (!samples.empty()) {
                const double time = std::chrono::duration<double>(arrived - t0).count();
                if (time > 0)
                    clock.push(samples.data(), samples.size() / size_t(channels), time, out);
            } else {
                clock.idle(last ? end.load() : now, out);
            }
            if (last)
                break;
            write();
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        device.stop();
        // Que dure exactamente como el resto: se completa con silencio o se recorta lo que sobre.
        clock.finish(end.load(), out);
        const std::int64_t extra = clock.written() - std::llround(end.load() * playback::AudioRecorder::kSampleRate);
        if (extra > 0)
            out.resize(out.size() - std::min(out.size(), size_t(extra) * size_t(channels)));
        write();
        if (!encoder.finish(&why))
            fail("No se pudo terminar el audio: " + why);
    }

    void join()
    {
        for (std::thread& t : threads)
            if (t.joinable())
                t.join();
        threads.clear();
    }

    void removeFiles()
    {
        for (const RecordedFile& f : files) {
            std::error_code ignored;
            std::filesystem::remove(fsPath(f.path), ignored);
        }
        files.clear();
    }
};

Recorder::Recorder() : d(std::make_unique<Impl>()) {}

Recorder::~Recorder()
{
    if (isRecording())
        stop();
}

bool Recorder::isRecording() const
{
    return d->recording;
}

bool Recorder::start(const Settings& settings, std::string* error)
{
    auto report = [&](const std::string& message) {
        if (error)
            *error = message;
        return false;
    };
    if (isRecording())
        return report("Ya se está grabando.");
    d = std::make_unique<Impl>();
    d->settings = settings;
    d->settings.fps = std::clamp(settings.fps, 5, 120);
    if (!settings.screen && !settings.camera && !settings.microphone && !settings.system)
        return report("Elige al menos una fuente que grabar.");
    std::error_code code;
    std::filesystem::create_directories(fsPath(settings.folder), code);
    if (code)
        return report("No se pudo crear la carpeta de las grabaciones.");
    d->videoCodec = settings.videoCodec;
    if (d->videoCodec.empty()) {
        d->videoCodec = "libx264";
        const auto& available = media::Encoder::availableVideoEncoders();
        for (const char* preferred : {"h264_nvenc", "h264_qsv", "h264_amf"}) {
            if (std::any_of(available.begin(), available.end(), [&](const media::EncoderInfo& e) { return e.name == preferred; })) {
                d->videoCodec = preferred;
                break;
            }
        }
    }
    const bool wanted[kTrackCount] = {settings.screen.has_value(), settings.camera.has_value(), settings.microphone.has_value(),
                                      settings.system.has_value()};
    for (int i = 0; i < kTrackCount; ++i) {
        if (!wanted[i])
            continue;
        const std::string file = d->path(Track(i));
        if (std::filesystem::exists(fsPath(file)))
            return report("Ya existe «" + file + "».");
        d->files.push_back({Track(i), file});
    }
    for (const RecordedFile& f : d->files) {
        Impl* impl = d.get();
        const Track track = f.track;
        d->threads.emplace_back([impl, track] {
            if (track == Track::Screen || track == Track::Camera)
                impl->recordVideo(track);
            else
                impl->recordAudio(track);
        });
    }
    {
        std::unique_lock lock(d->mutex);
        d->changed.wait(lock, [this] { return d->ready == int(d->files.size()); });
        if (!d->startError.empty()) {
            d->abort = true;
            d->changed.notify_all();
        } else {
            d->t0 = Clock::now();
            d->go = true;
            d->changed.notify_all();
        }
    }
    if (d->abort) {
        d->join();
        d->removeFiles();
        return report(d->startError);
    }
    d->recording = true;
    return true;
}

double Recorder::seconds() const
{
    return isRecording() ? d->elapsed() : 0.0;
}

float Recorder::level(Track track) const
{
    return isRecording() ? d->levels[size_t(track)].load() : 0.0f;
}

void Recorder::addMarker()
{
    if (isRecording())
        d->markers.push_back(d->elapsed());
}

std::string Recorder::takeError()
{
    std::lock_guard lock(d->mutex);
    return std::exchange(d->pendingError, {});
}

Recording Recorder::stop()
{
    Recording result;
    if (!isRecording())
        return result;
    d->end = d->elapsed();
    d->stopping = true;
    d->join();
    d->recording = false;
    result.seconds = d->end;
    result.markers = d->markers;
    result.warnings = d->warnings;
    for (const RecordedFile& f : d->files) {
        std::error_code code;
        if (std::filesystem::exists(fsPath(f.path), code) && std::filesystem::file_size(fsPath(f.path), code) > 0)
            result.files.push_back(f);
    }
    return result;
}

void Recorder::cancel()
{
    if (!isRecording())
        return;
    stop();
    d->removeFiles();
}

} // namespace movix::record
