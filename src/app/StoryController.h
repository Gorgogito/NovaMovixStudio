#pragma once

#include "AiController.h"
#include "ProjectController.h"
#include "ai/AiWorkerClient.h"
#include "ai/ChatServer.h"
#include "ai/ImageServer.h"
#include "ai/ModelDownloader.h"
#include "ai/MusicEngine.h"
#include "core/Story.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <memory>
#include <vector>

// Guion a video. Primero, las escenas: de un tema (las escribe un modelo de Ollama de este equipo) o de un
// texto propio, que no se cambia. Se revisan, con una imagen creada para cada una si se quiere, y, al crear, se encadenan la voz, sus tiempos y la música; al
// final todo entra en el proyecto en un paso de deshacer. Cancelar no cambia nada, y la voz y la música ya
// creadas se aprovechan la próxima vez. El borrador se guarda junto al proyecto.
class StoryController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ProjectController* project READ project WRITE setProject NOTIFY projectChanged)
    Q_PROPERTY(AiController* ai READ ai WRITE setAi NOTIFY aiChanged)
    // "checking", "ready" u "off" (y entonces, por qué).
    Q_PROPERTY(QString serverState READ serverState NOTIFY serverChanged)
    Q_PROPERTY(QString serverMessage READ serverMessage NOTIFY serverChanged)
    Q_PROPERTY(QStringList models READ models NOTIFY serverChanged)
    Q_PROPERTY(QString model READ model WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed) // 0..1, −1 = no se sabe
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // [{narration, visual, heading, media: id, 0 (solo texto) o -1 (la imagen creada), picture: archivo}]. Avisa cuando cambian desde aquí, no al escribir en ellas.
    Q_PROPERTY(QVariantList scenes READ scenes NOTIFY scenesChanged)
    Q_PROPERTY(QString title READ title WRITE setTitle NOTIFY scenesChanged)
    Q_PROPERTY(bool written READ written NOTIFY scenesChanged) // las escribió el modelo: hay que comprobarlas
    Q_PROPERTY(double seconds READ seconds NOTIFY textChanged) // duración estimada
    Q_PROPERTY(bool ready READ ready NOTIFY textChanged)       // hay escenas y ninguna está vacía

    Q_PROPERTY(int undrawn READ undrawn NOTIFY textChanged) // escenas que solo tienen texto

public:
    static constexpr int kMaxWords = 600; // unos 4 minutos

    explicit StoryController(QObject* parent = nullptr);
    ~StoryController() override;

    ProjectController* project() const { return m_project; }
    void setProject(ProjectController* project);
    AiController* ai() const { return m_ai; }
    void setAi(AiController* ai);
    QString serverState() const { return m_serverState; }
    QString serverMessage() const { return m_serverMessage; }
    QStringList models() const { return m_models; }
    QString model() const { return m_model; }
    void setModel(const QString& model);
    bool busy() const { return m_step != Step::None; }
    QString status() const { return m_status; }
    double progress() const { return m_progress; }
    QString error() const { return m_error; }
    QVariantList scenes() const;
    QString title() const { return m_title; }
    void setTitle(const QString& title);
    bool written() const { return m_written; }
    double seconds() const;
    bool ready() const;

    Q_INVOKABLE void checkServer();
    // Escribe el guion sobre un tema. Termina con scenesReady() o con `error`.
    // `kind`: uno de kinds(), que da la estructura.
    Q_INVOKABLE void write(const QString& topic, int seconds, const QString& kind = {});
    Q_INVOKABLE QVariantList kinds() const; // [{id, name, hint}]
    // Reparte un texto propio en escenas, sin cambiarlo. → scenesReady()
    Q_INVOKABLE void useText(const QString& text);

    // La revisión.
    Q_INVOKABLE void setNarration(int index, const QString& text);
    Q_INVOKABLE void setVisual(int index, const QString& text);
    Q_INVOKABLE void setHeading(int index, const QString& text);
    Q_INVOKABLE void setMedia(int index, qint64 mediaId); // 0 = solo texto, -1 = la imagen creada
    Q_INVOKABLE void moveScene(int from, int to);
    Q_INVOKABLE void addScene(int index);
    Q_INVOKABLE void removeScene(int index);
    Q_INVOKABLE int suggestMedia(); // para las escenas sin medio
    Q_INVOKABLE void clear();
    // Cifras y nombres que conviene comprobar en un texto.
    Q_INVOKABLE QStringList claims(const QString& text) const;
    // Medios del proyecto que se pueden ver ("video") u oír sin imagen ("audio"): [{id, name, path}].
    Q_INVOKABLE QVariantList mediaList(const QString& kind) const;

    // Imágenes con el Stable Diffusion del usuario (la dirección es la de AiController): una para cada escena
    // que solo tenga texto o, con `scene`, otra para esa. {style, model, megapixels, scene}. Las ya creadas se
    // quedan aunque se cancele. Termina con picturesReady() o con `error`.
    Q_INVOKABLE void createPictures(const QVariantMap& options);
    Q_INVOKABLE QVariantList pictureStyles() const; // [{id, name}]
    int undrawn() const;

    // {voice, speed, musicStyle: descripción en inglés, musicMedia: id, subtitles, subtitleStyle}.
    // Termina con created() o con `error`.
    Q_INVOKABLE void create(const QVariantMap& options);
    Q_INVOKABLE void cancel();

    // Para las pruebas.
    void setAddress(const QUrl& url) { m_chat.setAddress(url); }
    static QString draftFile(const QString& folder) { return folder + QStringLiteral("/guion.json"); }

signals:
    void projectChanged();
    void aiChanged();
    void serverChanged();
    void modelChanged();
    void changed();
    void scenesChanged();
    void textChanged();
    void scenesReady();
    void picturesReady();
    void created();

private:
    enum class Step { None, Write, Download, Prompts, Translate, Pictures, Voice, Words, Music };
    // Algo ya creado, con lo que se pidió para crearlo.
    struct Made {
        QString key;
        QString path;
    };

    void setStep(Step step, const QString& status, double progress = -1.0);
    void setProgress(double value);
    void finish(const QString& error);
    void askScript();
    void onAnswer(const QString& text);
    void setScenes(std::vector<movix::core::story::Scene> scenes, const QString& title, bool written);
    void edited(); // hay cambios en el borrador
    void next();   // el paso que falte de la creación
    void build();
    void nextPicture(); // lo mismo, con las imágenes
    void askPrompts();
    void translatePrompts();
    void onPrompts(const QStringList& prompts);
    void onPicture(const QList<movix::ai::GeneratedImage>& images);
    void saveDraft();
    void loadDraft();
    void updateDraftFile();
    QString narration() const;

    QPointer<ProjectController> m_project;
    QPointer<AiController> m_ai;
    movix::ai::ChatServer m_chat;
    movix::ai::AiWorkerClient m_worker;
    movix::ai::ModelDownloader m_downloader;
    movix::ai::MusicEngine m_music;
    movix::ai::ImageServer m_images;
    QString m_serverState = QStringLiteral("checking");
    QString m_serverMessage;
    QStringList m_models;
    QString m_model;

    Step m_step = Step::None;
    QString m_status, m_error;
    double m_progress = -1.0;

    std::vector<movix::core::story::Scene> m_scenes;
    QString m_title;
    bool m_written = false;
    QString m_draftFile; // vacío mientras el proyecto no esté guardado
    QTimer m_draftTimer;

    // Escribir
    QList<movix::ai::ChatMessage> m_messages;
    int m_words = 0;    // las que se piden
    int m_count = 0;    // de escenas
    int m_attempts = 0;
    std::vector<movix::core::story::Scene> m_best; // el intento más cercano
    QString m_bestTitle;

    // Imágenes
    bool m_drawing = false;      // se crean imágenes, no el video
    std::vector<size_t> m_queue; // escenas por hacer
    int m_drawn = 0, m_toDraw = 0;
    QElapsedTimer m_drawClock;

    // Crear
    QVariantMap m_options;
    QStringList m_downloads;
    int m_job = -1;
    Made m_voice, m_tune;
    QString m_wordsKey;
    std::vector<movix::core::TranscriptWord> m_spoken;
    movix::ai::MusicRequest m_musicRequest;
};
