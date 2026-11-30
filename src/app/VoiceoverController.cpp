#include "VoiceoverController.h"

#include "ProjectController.h"
#include "core/Edits.h"
#include "engine/MediaImport.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

using namespace movix;
using namespace movix::core;

VoiceoverController::VoiceoverController(ProjectController* project) : QObject(project), m_project(project)
{
    m_timer.setInterval(30);
    connect(&m_timer, &QTimer::timeout, this, &VoiceoverController::collect);
}

VoiceoverController::~VoiceoverController()
{
    if (isRecording()) {
        m_recorder.stop();
        m_encoder.finish();
    }
}

double VoiceoverController::seconds() const
{
    return double(m_written) / playback::AudioRecorder::kSampleRate;
}

QStringList VoiceoverController::devices() const
{
    QStringList names;
    for (const auto& d : playback::AudioRecorder::captureDevices(m_nullDevice)) {
        const QString name = QString::fromStdString(d.name);
        d.isDefault ? names.prepend(name) : names.append(name);
    }
    return names;
}

QString VoiceoverController::recordingsFolder() const
{
    // Junto al proyecto guardado; si no, en la carpeta de música (las grabaciones no se pueden rehacer:
    // quedan a la vista). MOVIX_RECORDINGS_DIR la cambia (pruebas).
    QString dir = qEnvironmentVariable("MOVIX_RECORDINGS_DIR");
    if (dir.isEmpty() && m_project->fileUrl().isLocalFile()) {
        const QFileInfo file(m_project->fileUrl().toLocalFile());
        dir = file.absolutePath() + QLatin1Char('/') + file.completeBaseName() + tr(" - Voz en off");
    }
    if (dir.isEmpty())
        dir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + QStringLiteral("/Nova MovixStudio");
    return dir;
}

bool VoiceoverController::start(const QString& device, bool muteProject)
{
    if (isRecording())
        return false;
    const QDir folder(recordingsFolder());
    if (!folder.mkpath(QStringLiteral("."))) {
        emit m_project->errorOccurred(tr("No se pudo crear la carpeta «%1».").arg(QDir::toNativeSeparators(folder.path())));
        return false;
    }
    const QString base = tr("Voz %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH-mm-ss")));
    m_file = folder.filePath(base + QStringLiteral(".wav"));
    for (int n = 2; QFileInfo::exists(m_file); ++n)
        m_file = folder.filePath(QStringLiteral("%1 (%2).wav").arg(base).arg(n));

    media::EncoderSettings settings;
    settings.path = m_file.toStdString();
    settings.hasVideo = false;
    settings.audio.codec = "pcm_s16le";
    settings.audio.sampleRate = playback::AudioRecorder::kSampleRate;
    settings.audio.channels = 1;
    std::string error;
    if (!m_encoder.open(settings, &error)) {
        emit m_project->errorOccurred(tr("No se pudo crear el archivo de la grabación: %1").arg(QString::fromStdString(error)));
        return false;
    }
    if (!m_recorder.start(device.toStdString(), m_nullDevice, &error)) {
        m_encoder.abort();
        emit m_project->errorOccurred(tr("%1 Revisa que Windows permita usar el micrófono (Configuración → Privacidad → Micrófono).")
                                          .arg(QString::fromStdString(error)));
        return false;
    }

    auto* player = m_project->player();
    m_startFrame = player->positionFrame();
    m_startTime = player->position();
    m_follow = m_startFrame < player->durationFrames();
    m_written = 0;
    m_offset = m_follow ? -1 : 0;
    m_level = 0;
    m_writeFailed = false;
    m_wasMuted = player->isMuted();
    if (muteProject)
        player->setMuted(true);
    if (m_follow)
        player->play();
    m_timer.start();
    emit recordingChanged();
    emit levelChanged();
    return true;
}

void VoiceoverController::collect()
{
    const int64_t captured = m_recorder.capturedFrames();
    const std::vector<float> samples = m_recorder.take();
    if (!samples.empty()) {
        float peak = 0.0f;
        for (float v : samples)
            peak = std::max(peak, std::abs(v));
        m_level = std::max(double(peak), m_level * 0.8);
        if (!m_writeFailed && !m_encoder.writeAudio(samples.data(), int(samples.size()))) {
            m_writeFailed = true;
            emit m_project->errorOccurred(tr("No se pudo escribir la grabación: %1").arg(QString::fromStdString(m_encoder.lastError())));
        }
        m_written += int64_t(samples.size());
    }
    // La primera vez que se ve avanzar la reproducción se sabe qué muestra corresponde a su inicio.
    if (m_offset < 0) {
        const double played = m_project->player()->position() - m_startTime;
        if (played > 0)
            m_offset = std::max<int64_t>(0, captured - int64_t(played * playback::AudioRecorder::kSampleRate));
    }
    emit levelChanged();
}

bool VoiceoverController::closeFile()
{
    m_timer.stop();
    m_recorder.stop();
    collect(); // lo que quedara por recoger
    std::string error;
    const bool ok = !m_writeFailed && m_encoder.finish(&error);
    if (!ok)
        emit m_project->errorOccurred(tr("No se pudo guardar la grabación en «%1».").arg(QDir::toNativeSeparators(m_file)));
    emit recordingChanged();
    return ok;
}

void VoiceoverController::restorePlayer()
{
    auto* player = m_project->player();
    player->pause();
    player->setMuted(m_wasMuted);
}

void VoiceoverController::stop()
{
    if (!isRecording())
        return;
    const bool saved = closeFile();
    restorePlayer();
    if (!saved)
        return;
    const TimeUs skip = std::max<int64_t>(0, m_offset) * kUsPerSecond / playback::AudioRecorder::kSampleRate;
    const auto item = engine::probeMediaItem(QDir::toNativeSeparators(m_file).toStdString());
    if (!item || item->duration - skip < kUsPerSecond / 5) {
        QFile::remove(m_file);
        emit m_project->notice(tr("La grabación era demasiado corta y se descartó."));
        return;
    }
    const std::string trackName = tr("Voz en off").toStdString();
    const bool placed = m_project->applyEdit(tr("Grabar voz en off"), [&](Project& p) {
        const Id media = edit::addMedia(p, *item);
        const FramePos length = std::max<FramePos>(1, edit::availableFrames(p, *p.findMedia(media), skip));
        // Una pista de voz en off con sitio; si no, una pista sin usar o una nueva (así no se mezcla
        // con la música).
        auto free = [&](const Track& t) {
            return !t.locked && std::none_of(t.clips.begin(), t.clips.end(), [&](const Clip& c) {
                return c.start < m_startFrame + length && c.end() > m_startFrame;
            });
        };
        Id track = kNoId;
        for (const Track& t : p.audioTracks)
            if (t.name == trackName && free(t)) {
                track = t.id;
                break;
            }
        if (track == kNoId) {
            // Sin usar: vacía y con su nombre de origen («A2»).
            for (size_t i = 0; i < p.audioTracks.size() && track == kNoId; ++i) {
                const Track& t = p.audioTracks[i];
                if (t.clips.empty() && !t.locked && t.name == "A" + std::to_string(i + 1))
                    track = t.id;
            }
            if (track == kNoId)
                track = edit::addTrack(p, TrackKind::Audio);
            p.findTrack(track)->name = trackName;
        }
        return edit::placeClip(p, track, media, m_startFrame, skip, length) != kNoId;
    });
    if (placed)
        emit m_project->notice(tr("Voz en off guardada en «%1».").arg(QDir::toNativeSeparators(m_file)));
}

void VoiceoverController::cancel()
{
    if (!isRecording())
        return;
    closeFile();
    restorePlayer();
    QFile::remove(m_file);
}

void VoiceoverController::interrupt()
{
    if (!isRecording())
        return;
    const bool saved = closeFile();
    restorePlayer();
    if (saved)
        emit m_project->notice(tr("La grabación se detuvo. El audio quedó en «%1».").arg(QDir::toNativeSeparators(m_file)));
}
