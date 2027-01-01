#include "export/Exporter.h"

#include "core/Edits.h"
#include "core/Timeline.h"
#include "engine/Sources.h"
#include "export/BoundedQueue.h"
#include "render/MaskRenderer.h"
#include "render/OffscreenRenderer.h"
#include "render/GraphicsRenderer.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QStringList>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

namespace movix::exporting {

namespace {

// Escribe una secuencia de imágenes en su propia carpeta sin pisar nada que ya exista; si la
// exportación no termina, quita lo que escribió.
class ImageSequence {
public:
    ImageSequence(QString path, int width, int height, int quality)
        : m_path(std::move(path)), m_width(width), m_height(height), m_quality(quality)
    {
    }

    bool open(QString* error)
    {
        const QFileInfo first(imageSequenceFile(m_path, 1));
        const QDir folder = first.dir();
        const QString base = QFileInfo(m_path).completeBaseName();
        const QString pattern = base + QStringLiteral("_?????.") + first.suffix();
        if (!folder.entryList({pattern}, QDir::Files).isEmpty()) {
            *error = QCoreApplication::translate("Exporter", "La carpeta «%1» ya tiene imágenes con ese nombre. Elige otro.")
                         .arg(QDir::toNativeSeparators(folder.path()));
            return false;
        }
        m_createdFolder = !folder.exists();
        if (!folder.mkpath(QStringLiteral("."))) {
            *error = QCoreApplication::translate("Exporter", "No se pudo crear la carpeta «%1».").arg(QDir::toNativeSeparators(folder.path()));
            return false;
        }
        m_folder = folder.path();
        return true;
    }

    bool write(const uint8_t* rgba)
    {
        const QString file = imageSequenceFile(m_path, int64_t(m_written.size()) + 1);
        const QImage image(rgba, m_width, m_height, qsizetype(m_width) * 4, QImage::Format_RGBA8888);
        if (!image.convertToFormat(QImage::Format_RGB888).save(file, nullptr, QFileInfo(file).suffix() == QLatin1String("png") ? -1 : m_quality)) {
            m_error = QCoreApplication::translate("Exporter", "No se pudo guardar la imagen en «%1».").arg(QDir::toNativeSeparators(file));
            return false;
        }
        m_written.append(file);
        return true;
    }

    void abort()
    {
        for (const QString& file : m_written)
            QFile::remove(file);
        m_written.clear();
        if (m_createdFolder)
            QDir().rmdir(m_folder); // solo si quedó vacía
    }

    QString error() const { return m_error; }

private:
    QString m_path, m_folder, m_error;
    QStringList m_written;
    int m_width, m_height, m_quality;
    bool m_createdFolder = false;
};

} // namespace

QString imageSequenceFile(const QString& path, int64_t number)
{
    const QFileInfo info(path);
    const QString base = info.completeBaseName();
    const QString suffix = info.suffix().toLower() == QLatin1String("jpg") || info.suffix().toLower() == QLatin1String("jpeg") ? QStringLiteral("jpg")
                                                                                                    : QStringLiteral("png");
    return QStringLiteral("%1/%2/%2_%3.%4").arg(info.path(), base).arg(number, 5, 10, QLatin1Char('0')).arg(suffix);
}

bool Exporter::runAudio(const core::Project& project, const ExportSettings& s, TimeUs from, TimeUs to,
                        const std::atomic<bool>& cancel, const ProgressCallback& progress, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (core::audioSegmentsIn(project, from, to).empty())
        return fail(QCoreApplication::translate("Exporter", "La línea de tiempo no tiene audio que exportar."));

    media::EncoderSettings es;
    es.path = s.path.toStdString();
    es.container = s.container;
    es.hasVideo = false;
    es.audio.codec = s.audioCodec;
    es.audio.bitRate = s.audioBitRate;
    es.audio.sampleRate = s.sampleRate;
    es.audio.channels = 2;
    media::Encoder encoder;
    std::string encError;
    if (!encoder.open(es, &encError))
        return fail(QString::fromStdString(encError));

    engine::AudioMixer mixer(s.sampleRate, 2);
    const int64_t begin = from * s.sampleRate / kUsPerSecond, end = to * s.sampleRate / kUsPerSecond;
    // El progreso se informa en fotogramas del proyecto, como el del video.
    const int64_t total = std::max<int64_t>(1, project.settings.framesIn(to - from));
    const auto started = std::chrono::steady_clock::now();
    std::vector<float> samples;
    for (int64_t pos = begin; pos < end;) {
        if (cancel.load()) {
            m_cancelled = true;
            encoder.abort();
            return fail(QCoreApplication::translate("Exporter", "Exportación cancelada."));
        }
        const int frames = int(std::min<int64_t>(end - pos, s.sampleRate / 10));
        samples.resize(size_t(frames) * 2);
        mixer.mix(project, pos, frames, samples.data());
        for (float& v : samples)
            v = std::clamp(v, -1.0f, 1.0f);
        if (!encoder.writeAudio(samples.data(), frames)) {
            const QString message = QString::fromStdString(encoder.lastError());
            encoder.abort();
            return fail(message);
        }
        pos += frames;
        if (progress) {
            ExportProgress p;
            p.framesTotal = total;
            p.framesDone = total * (pos - begin) / (end - begin);
            p.elapsedSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            p.fps = p.elapsedSeconds > 0 ? double(p.framesDone) / p.elapsedSeconds : 0.0;
            progress(p);
        }
    }
    if (!encoder.finish(&encError))
        return fail(QString::fromStdString(encError));
    return true;
}

bool Exporter::run(const core::Project& input, const ExportSettings& s, const std::atomic<bool>& cancel,
                   const ProgressCallback& progress, QString* error)
{
    // Siempre se exporta la secuencia principal, aunque se esté editando un clip compuesto.
    core::Project project = input;
    if (project.mainSequence != core::kNoId && project.activeSequence != project.mainSequence)
        core::edit::openSequence(project, project.mainSequence);
    m_cancelled = false;
    auto fail = [&](const QString& msg) {
        if (error)
            *error = msg;
        return false;
    };

    const core::FramePos first = std::max<core::FramePos>(0, s.rangeStart);
    const core::FramePos last = s.rangeEnd < 0 ? project.duration() : std::min(s.rangeEnd, project.duration());
    if (last <= first)
        return fail(QCoreApplication::translate("Exporter", "No hay nada que exportar: la línea de tiempo está vacía."));
    const TimeUs t0 = project.settings.frameToTime(first);
    const TimeUs t1 = project.settings.frameToTime(last);
    if (s.format == ExportFormat::Audio)
        return runAudio(project, s, t0, t1, cancel, progress, error);
    if (s.width <= 0 || s.height <= 0 || s.width % 2 || s.height % 2)
        return fail(QCoreApplication::translate("Exporter", "La resolución debe ser par y mayor que cero."));

    // Reloj de salida: la velocidad de exportación puede diferir de la del proyecto.
    core::ProjectSettings out;
    out.frameRate = s.frameRate;
    const int64_t total = std::max<int64_t>(1, out.framesIn(t1 - t0));

    render::OffscreenRenderer renderer;
    QString renderError;
    const bool hdr = project.settings.colorMode != core::ColorMode::SDR;
    // GIF e imágenes son SDR de 8 bits: los proyectos HDR se convierten como en el visor.
    const bool sdrOnly = s.format != ExportFormat::Video;
    const bool deep = !sdrOnly && (s.tenBit || hdr);
    const bool withAudio = s.format == ExportFormat::Video && s.includeAudio;
    if (!renderer.init(s.width, s.height, &renderError, deep))
        return fail(renderError);
    if (sdrOnly)
        renderer.setSdrDisplay(true);

    media::EncoderSettings es;
    es.path = s.path.toStdString();
    es.container = s.container;
    es.video.codec = s.format == ExportFormat::Gif ? std::string("gif") : s.videoCodec;
    es.video.width = s.width;
    es.video.height = s.height;
    es.video.fpsNum = int(s.frameRate.num);
    es.video.fpsDen = int(s.frameRate.den);
    es.video.quality = s.quality;
    es.video.bitRate = s.videoBitRate;
    es.video.preset = s.preset;
    es.video.input16 = deep;
    es.video.tenBit = deep;
    es.video.signal = sdrOnly                                              ? media::VideoEncoderSettings::Signal::SDR
                      : project.settings.colorMode == core::ColorMode::PQ  ? media::VideoEncoderSettings::Signal::PQ
                      : project.settings.colorMode == core::ColorMode::HLG ? media::VideoEncoderSettings::Signal::HLG
                                                                           : media::VideoEncoderSettings::Signal::SDR;
    es.hasAudio = withAudio;
    es.audio.codec = s.audioCodec;
    es.audio.bitRate = s.audioBitRate;
    es.audio.sampleRate = s.sampleRate;
    es.audio.channels = 2;

    // La salida: un codificador de FFmpeg o una secuencia de imágenes.
    media::Encoder encoder;
    std::unique_ptr<ImageSequence> images;
    std::string encError;
    if (s.format == ExportFormat::Images) {
        images = std::make_unique<ImageSequence>(s.path, s.width, s.height, s.imageQuality);
        QString imageError;
        if (!images->open(&imageError))
            return fail(imageError);
    } else if (!encoder.open(es, &encError)) {
        return fail(QString::fromStdString(encError));
    }
    auto abortOutput = [&] {
        if (images)
            images->abort();
        else
            encoder.abort();
    };

    // SDR con un códec de 4:2:0: la GPU entrega NV12 (menos datos que leer, sin conversión en la CPU).
    const bool nv12 = !images && renderer.supportsNv12() && encoder.acceptsNv12() && qEnvironmentVariableIsEmpty("MOVIX_EXPORT_RGBA");

    // Cadena en tres hilos: decodificar → componer (este hilo, dueño de la GPU) → codificar.
    // La velocidad la marca la etapa más lenta en lugar de la suma de las tres.
    using Clock = std::chrono::steady_clock;
    auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };

    struct Decoded {
        int64_t index;
        engine::FrameBundle bundle;
    };
    struct Encoded {
        std::vector<uint8_t> rgba;
        std::vector<float> audio;
        int audioFrames = 0;
    };
    BoundedQueue<Decoded> decoded(4);
    BoundedQueue<Encoded> toEncode(3);
    BoundedQueue<std::vector<uint8_t>> spare(4); // buffers RGBA reciclados
    std::atomic<bool> stop{false};
    std::atomic<int64_t> encodedFrames{0};
    std::atomic<double> decodeTotal{0}, encodeTotal{0};
    std::string encodeError;

    // Copia cero: con decodificación por GPU, en el mismo dispositivo que compone (sin bajar a memoria).
    void* gpuDevice = s.hardwareDecoding && qEnvironmentVariableIsEmpty("MOVIX_NO_ZERO_COPY") ? renderer.d3d11Device() : nullptr;

    std::thread decoder([&] {
        engine::VideoSources sources(s.hardwareDecoding);
        sources.setGpuDevice(gpuDevice);
        sources.setGraphicsRenderer(std::make_shared<render::QtGraphicsRenderer>());
        sources.setMaskRenderer(std::make_shared<render::QtMaskRenderer>());
        sources.setBundleRenderer(std::make_shared<render::QtBundleRenderer>());
        for (int64_t j = 0; j < total && !stop.load(); ++j) {
            const auto a = Clock::now();
            engine::FrameBundle bundle = sources.build(project, project.settings.timeToFrame(t0 + out.frameToTime(j)));
            decodeTotal = decodeTotal + ms(a, Clock::now());
            if (!decoded.push({j, std::move(bundle)}))
                break;
        }
        decoded.close();
    });
    std::thread encoderThread([&] {
        while (auto job = toEncode.pop()) {
            if (stop.load())
                break; // cancelada o con error: no tiene sentido codificar lo pendiente
            const auto a = Clock::now();
            bool ok = images ? images->write(job->rgba.data())
                      : nv12 ? encoder.writeVideoNv12(job->rgba.data())
                             : encoder.writeVideo(job->rgba.data(), s.width * (deep ? 8 : 4));
            if (ok && job->audioFrames > 0)
                ok = encoder.writeAudio(job->audio.data(), job->audioFrames);
            encodeTotal = encodeTotal + ms(a, Clock::now());
            if (!ok) {
                encodeError = images ? images->error().toStdString() : encoder.lastError();
                stop = true;
                break;
            }
            ++encodedFrames;
            spare.tryPush(std::move(job->rgba));
        }
        // Al salir, nadie más produce para esta etapa: desbloquear al productor si esperaba.
        toEncode.close();
    });

    engine::AudioMixer mixer(s.sampleRate, 2);
    int64_t audioPos = t0 * s.sampleRate / kUsPerSecond;
    const int64_t audioEnd = t1 * s.sampleRate / kUsPerSecond;
    const auto started = Clock::now();
    double renderTotal = 0, audioTotal = 0;
    ExportProgress p;
    p.framesTotal = total;
    QString failure;

    while (auto item = decoded.pop()) {
        if (cancel.load()) {
            m_cancelled = true;
            failure = QCoreApplication::translate("Exporter", "Exportación cancelada.");
            break;
        }
        if (stop.load())
            break;
        Encoded job;
        job.rgba = spare.tryPop().value_or(std::vector<uint8_t>{});
        const auto a = Clock::now();
        if (!(nv12 ? renderer.renderNv12(item->bundle, job.rgba) : renderer.render(item->bundle, job.rgba))) {
            failure = QCoreApplication::translate("Exporter", "Error al componer el fotograma %1.").arg(item->index);
            break;
        }
        const auto b = Clock::now();
        renderTotal += ms(a, b);
        if (withAudio) {
            // Audio hasta el final de este fotograma.
            const int64_t target = std::min(audioEnd, (t0 + out.frameToTime(item->index + 1)) * s.sampleRate / kUsPerSecond);
            job.audioFrames = int(std::max<int64_t>(0, target - audioPos));
            job.audio.resize(size_t(job.audioFrames) * 2);
            if (job.audioFrames > 0)
                mixer.mix(project, audioPos, job.audioFrames, job.audio.data());
            for (float& v : job.audio)
                v = std::clamp(v, -1.0f, 1.0f);
            audioPos += job.audioFrames;
            audioTotal += ms(b, Clock::now());
        }
        if (!toEncode.push(std::move(job)))
            break;

        const int64_t done = encodedFrames.load();
        if (progress && (item->index % 5 == 0)) {
            p.framesDone = done;
            p.elapsedSeconds = std::chrono::duration<double>(Clock::now() - started).count();
            p.fps = p.elapsedSeconds > 0 ? double(done) / p.elapsedSeconds : 0.0;
            const double n = double(item->index + 1);
            p.decodeMs = decodeTotal.load() / n;
            p.renderMs = renderTotal / n;
            p.encodeMs = done > 0 ? encodeTotal.load() / double(done) : 0.0;
            p.audioMs = audioTotal / n;
            progress(p);
        }
    }

    // Terminar la cadena. En un cierre normal el codificador vacía lo pendiente antes de salir;
    // si se canceló o falló, todos los hilos se detienen enseguida.
    if (!failure.isEmpty())
        stop = true;
    decoded.close();
    toEncode.close();
    decoder.join();
    encoderThread.join();

    if (!encodeError.empty())
        failure = QString::fromStdString(encodeError);
    if (!failure.isEmpty() || encodedFrames.load() != total) {
        abortOutput();
        return fail(failure.isEmpty() ? QCoreApplication::translate("Exporter", "La exportación se interrumpió.") : failure);
    }
    if (!images && !encoder.finish(&encError))
        return fail(QString::fromStdString(encError));

    p.framesDone = total;
    p.elapsedSeconds = std::chrono::duration<double>(Clock::now() - started).count();
    p.fps = p.elapsedSeconds > 0 ? double(total) / p.elapsedSeconds : 0.0;
    p.decodeMs = decodeTotal.load() / double(total);
    p.renderMs = renderTotal / double(total);
    p.encodeMs = encodeTotal.load() / double(total);
    p.audioMs = audioTotal / double(total);
    if (progress)
        progress(p);
    return true;
}

struct FrameGrabber::Impl {
    const core::Project& project;
    QSize size;
    render::OffscreenRenderer renderer;
    engine::VideoSources sources{false};
    QString error;
    std::vector<uint8_t> rgba;
    Impl(const core::Project& p, QSize s) : project(p), size(s) {}
};

FrameGrabber::FrameGrabber(const core::Project& project, QSize size) : m_impl(std::make_unique<Impl>(project, size))
{
    Impl& m = *m_impl;
    if (m.size.isEmpty())
        m.size = {project.settings.width, project.settings.height};
    if (!m.renderer.init(m.size.width(), m.size.height(), &m.error)) {
        if (m.error.isEmpty())
            m.error = QCoreApplication::translate("Exporter", "No se pudo preparar la tarjeta gráfica.");
        return;
    }
    m.renderer.setSdrDisplay(true);
    m.sources.setGraphicsRenderer(std::make_shared<render::QtGraphicsRenderer>());
    m.sources.setMaskRenderer(std::make_shared<render::QtMaskRenderer>());
    m.sources.setBundleRenderer(std::make_shared<render::QtBundleRenderer>());
}

FrameGrabber::~FrameGrabber() = default;

bool FrameGrabber::ready(QString* error) const
{
    if (error)
        *error = m_impl->error;
    return m_impl->error.isEmpty();
}

QImage FrameGrabber::grab(core::FramePos frame)
{
    Impl& m = *m_impl;
    const core::FramePos duration = m.project.duration();
    if (duration <= 0 || !m.error.isEmpty()
        || !m.renderer.render(m.sources.build(m.project, std::clamp<core::FramePos>(frame, 0, duration - 1)), m.rgba))
        return {};
    return QImage(m.rgba.data(), m.size.width(), m.size.height(), qsizetype(m.size.width()) * 4, QImage::Format_RGBA8888)
        .convertToFormat(QImage::Format_RGB888);
}

bool saveFrameImage(const core::Project& project, core::FramePos frame, const QString& path, QString* error)
{
    auto fail = [&](const QString& msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (project.duration() <= 0)
        return fail(QCoreApplication::translate("Exporter", "No hay nada que guardar: la línea de tiempo está vacía."));
    FrameGrabber grabber(project);
    QString renderError;
    if (!grabber.ready(&renderError))
        return fail(renderError);
    const QImage image = grabber.grab(frame);
    if (image.isNull())
        return fail(QCoreApplication::translate("Exporter", "Error al componer el fotograma %1.").arg(frame));
    if (!image.save(path, nullptr, 95))
        return fail(QCoreApplication::translate("Exporter", "No se pudo guardar la imagen en «%1».").arg(path));
    return true;
}

} // namespace movix::exporting
