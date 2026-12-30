#pragma once

#include "media/AudioDecoder.h"
#include "playback/AudioOutput.h"

#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

// Escuchar un archivo de audio suelto (la música recién creada) sin pasar por la línea de tiempo.
class AudioPreview : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QUrl source READ source NOTIFY changed) // vacío = parado
    Q_PROPERTY(double position READ position NOTIFY positionChanged) // 0..1
    Q_PROPERTY(bool silent MEMBER m_silent) // sin dispositivo de sonido (pruebas)

public:
    explicit AudioPreview(QObject* parent = nullptr);
    QUrl source() const { return m_source; }
    double position() const { return m_position; }

    Q_INVOKABLE void play(const QUrl& file);
    Q_INVOKABLE void seek(double position);
    Q_INVOKABLE void stop();

signals:
    void changed();
    void positionChanged();
    void errorOccurred(const QString& message);

private:
    void feed();

    movix::playback::AudioOutput m_output;
    movix::media::AudioDecoder m_decoder;
    movix::media::AudioChunk m_chunk;
    int m_written = 0; // muestras de m_chunk ya entregadas
    bool m_ended = false;
    bool m_silent = false;
    double m_position = 0.0;
    QUrl m_source;
    QTimer m_timer;
};
