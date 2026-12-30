#include "AudioPreview.h"

#include <QDir>

#include <algorithm>

using namespace movix;

AudioPreview::AudioPreview(QObject* parent)
    : QObject(parent)
{
    m_timer.setInterval(50);
    connect(&m_timer, &QTimer::timeout, this, &AudioPreview::feed);
}

void AudioPreview::play(const QUrl& file)
{
    stop();
    std::string error;
    playback::AudioOutput::Config config;
    config.nullBackend = m_silent;
    if (!m_decoder.open(QDir::toNativeSeparators(file.toLocalFile()).toStdString(), config.sampleRate, config.channels, &error)
        || !m_output.start(config, &error)) {
        m_decoder.close();
        emit errorOccurred(tr("No se pudo reproducir el audio: %1").arg(QString::fromStdString(error)));
        return;
    }
    m_source = file;
    seek(0.0);
    m_output.setPlaying(true);
    m_timer.start();
    emit changed();
}

void AudioPreview::seek(double position)
{
    if (m_source.isEmpty())
        return;
    const TimeUs at = TimeUs(std::clamp(position, 0.0, 1.0) * double(m_decoder.duration()));
    m_decoder.seek(at);
    m_output.reset(at);
    m_chunk.frames = m_written = 0;
    m_ended = false;
    feed();
}

void AudioPreview::stop()
{
    m_timer.stop();
    m_output.stop();
    m_decoder.close(); // suelta el archivo
    m_position = 0.0;
    if (m_source.isEmpty())
        return;
    m_source.clear();
    emit positionChanged();
    emit changed();
}

void AudioPreview::feed()
{
    while (!m_ended) {
        if (m_written >= m_chunk.frames) {
            m_written = 0;
            if (!m_decoder.read(m_chunk)) {
                m_ended = true;
                m_output.setEndOfStream(m_output.generation());
                break;
            }
        }
        const int n = m_output.write(m_chunk.samples.data() + size_t(m_written) * size_t(m_output.channels()), m_chunk.frames - m_written,
                                     m_chunk.pts + TimeUs(m_written) * 1'000'000 / m_output.sampleRate(), m_output.generation());
        if (n <= 0)
            break; // lleno: sigue en el próximo aviso
        m_written += n;
    }
    if (m_ended && m_output.drained()) {
        stop();
        return;
    }
    m_position = m_decoder.duration() > 0 ? std::clamp(double(m_output.clock()) / double(m_decoder.duration()), 0.0, 1.0) : 0.0;
    emit positionChanged();
}
