#pragma once

#include "core/Project.h"
#include "record/Recorder.h"

#include <QAbstractNativeEventFilter>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QTimer>
#include <QVariantMap>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <thread>

class ProjectController;

// Grabación de pantalla, cámara, micrófono y audio del sistema. Al detener, importa los archivos y
// los coloca juntos (sincronizados) al final de la línea de tiempo, con los marcadores puestos
// durante la grabación.
class RecordController : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Lo crea ProjectController")
    // "idle", "countdown", "preparing" (abriendo las fuentes) o "recording".
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)
    Q_PROPERTY(int countdown READ countdown NOTIFY tick)
    Q_PROPERTY(double seconds READ seconds NOTIFY tick)
    Q_PROPERTY(double microphoneLevel READ microphoneLevel NOTIFY tick)
    Q_PROPERTY(double systemLevel READ systemLevel NOTIFY tick)
    Q_PROPERTY(int markerCount READ markerCount NOTIFY tick)
    // Si los atajos globales (Ctrl+Mayús+F9 detener, Ctrl+Mayús+F10 marcador) están activos.
    Q_PROPERTY(bool hotkeys READ hotkeys NOTIFY stateChanged)
    // De la grabación en curso: la pantalla (índice de sources().monitors; −1 = ninguna) y si es
    // una sola ventana.
    Q_PROPERTY(int recordingMonitor READ recordingMonitor NOTIFY stateChanged)
    Q_PROPERTY(bool recordingWindow READ recordingWindow NOTIFY stateChanged)

public:
    explicit RecordController(ProjectController* project);
    ~RecordController() override;

    QString state() const { return m_state; }
    int countdown() const { return m_countdown; }
    double seconds() const;
    double microphoneLevel() const;
    double systemLevel() const;
    int markerCount() const { return m_markers; }
    bool hotkeys() const { return m_hotkeys; }
    int recordingMonitor() const
    {
        return m_state != QLatin1String("idle") && m_settings.screen && m_settings.screen->window == 0 ? m_settings.screen->monitor
                                                                                                          : -1;
    }
    bool recordingWindow() const
    {
        return m_state != QLatin1String("idle") && m_settings.screen && m_settings.screen->window != 0;
    }

    // Lo que se puede grabar: {monitors: [{index, name, x, y, width, height, primary}],
    // windows: [{id, title}], cameras: [{id, name}], microphones: [nombres], outputs: [nombres]}
    // (el predeterminado, primero). Solo enumera: no enciende nada.
    Q_INVOKABLE QVariantMap sources() const;
    // options: screen (bool), monitor (int), window (id o ""), region ([x, y, ancho, alto] en
    // fracciones o vacío), cursor (bool), camera (id o ""), microphone (bool), microphoneName,
    // system (bool), systemName, fps (int), countdown (segundos).
    Q_INVOKABLE bool start(const QVariantMap& options);
    Q_INVOKABLE void stop();   // termina y coloca la grabación
    Q_INVOKABLE void cancel(); // termina y borra los archivos
    Q_INVOKABLE void addMarker();
    // Termina y conserva los archivos sin tocar la línea de tiempo (al cerrar o cambiar de proyecto).
    void interrupt();
    // La ventana (los controles de la grabación) no sale en las capturas de pantalla.
    Q_INVOKABLE void excludeFromCapture(QWindow* window);
    Q_INVOKABLE QString recordingsFolder() const;
    // Atajos globales de las anotaciones (Ctrl+Mayús+F7 abre o deja pasar los clics,
    // Ctrl+Mayús+F6 borra) y del teleprompter (Ctrl+Mayús+F8 avanza o pausa), mientras están
    // abiertos. false si otra aplicación los tiene.
    Q_INVOKABLE bool setAnnotationHotkeys(bool on);
    Q_INVOKABLE bool setTeleprompterHotkey(bool on);
    // Un guion de texto (UTF-8, hasta 200 KB); "" si no se puede leer.
    Q_INVOKABLE QString readTextFile(const QUrl& file) const;

    // Dispositivos de audio virtuales y cámara sintética de FFmpeg (pruebas).
    void setTestSources(bool on) { m_test = on; }

    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override;

signals:
    void stateChanged();
    void tick();
    void finished(bool placed); // acabó una grabación (detenida, descartada o fallida)
    void annotationRequested(const QString& action); // "toggle" o "clear" (atajo global)
    void teleprompterRequested();                    // avanzar o pausar (atajo global)

private:
    void setState(const QString& state);
    void begin();              // abre las fuentes en un hilo aparte
    void started(bool ok, const QString& error);
    void poll();
    void joinStarter();
    void setHotkeys(bool on); // los de la grabación
    // Registra o libera el atajo Ctrl+Mayús+`key` con ese identificador.
    bool setHotkey(int id, unsigned key, bool on);
    void place(const movix::record::Recording& recording);

    ProjectController* m_project;
    std::unique_ptr<movix::record::Recorder> m_recorder;
    movix::record::Settings m_settings;
    std::thread m_starter;
    QTimer m_timer;
    QString m_state = QStringLiteral("idle");
    int m_countdown = 0;
    qint64 m_countdownEnd = 0;
    int m_markers = 0;
    int m_generation = 0; // distingue el arranque en curso de uno cancelado
    bool m_hotkeys = false;
    QSet<int> m_registered; // identificadores de los atajos globales activos
    bool m_test = false;
};
