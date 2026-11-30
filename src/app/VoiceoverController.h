#pragma once

#include "core/Project.h"
#include "media/Encoder.h"
#include "playback/AudioRecorder.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class ProjectController;

// Voz en off: graba el micrófono mientras se reproduce la línea de tiempo desde el cabezal y, al
// detener, coloca la grabación en ese punto, en una pista de audio libre. El audio se escribe en
// el archivo a medida que llega.
class VoiceoverController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Lo crea ProjectController")
    Q_PROPERTY(bool recording READ isRecording NOTIFY recordingChanged)
    Q_PROPERTY(double seconds READ seconds NOTIFY levelChanged)
    Q_PROPERTY(double level READ level NOTIFY levelChanged) // pico reciente, 0..1

public:
    explicit VoiceoverController(ProjectController* project);
    ~VoiceoverController() override;

    bool isRecording() const { return m_recorder.isRecording(); }
    double seconds() const;
    double level() const { return m_level; }

    // Nombres de los micrófonos; el predeterminado, primero.
    Q_INVOKABLE QStringList devices() const;
    // `device` vacío = el predeterminado. `muteProject` silencia la reproducción mientras se graba.
    Q_INVOKABLE bool start(const QString& device, bool muteProject);
    Q_INVOKABLE void stop();   // termina y coloca la grabación
    Q_INVOKABLE void cancel(); // termina y borra el archivo
    // Termina y conserva el archivo sin tocar la línea de tiempo (al cerrar o cambiar de proyecto).
    void interrupt();

    // Dispositivo virtual sin micrófono (pruebas).
    void setNullDevice(bool on) { m_nullDevice = on; }
    QString file() const { return m_file; } // el de la grabación en curso o la última

signals:
    void recordingChanged();
    void levelChanged();

private:
    void collect();
    bool closeFile(); // detiene la captura y cierra el archivo
    void restorePlayer();
    QString recordingsFolder() const;

    ProjectController* m_project;
    movix::playback::AudioRecorder m_recorder;
    movix::media::Encoder m_encoder;
    QTimer m_timer;
    QString m_file;
    movix::core::FramePos m_startFrame = 0;
    int64_t m_written = 0;
    int64_t m_offset = -1;  // muestras grabadas antes de que empezara la reproducción (−1: aún no)
    double m_startTime = 0; // segundos de la línea de tiempo donde empieza
    bool m_follow = false;  // se está reproduciendo a la vez
    bool m_wasMuted = false;
    bool m_writeFailed = false;
    bool m_nullDevice = false;
    double m_level = 0;
};
