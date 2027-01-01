#pragma once

#include "ProjectController.h"
#include "ai/AiWorkerClient.h"
#include "ai/Highlights.h"
#include "ai/ImageServer.h"
#include "ai/ModelDownloader.h"
#include "ai/MusicEngine.h"
#include "ai/SoundEngine.h"
#include "ai/Spelling.h"
#include "core/Project.h"
#include "core/Transcript.h"

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QImage>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <map>

// Funciones de IA de la interfaz: gestor de modelos, transcripción y subtítulos automáticos,
// edición por texto y eliminación de silencios (todo en el proceso de IA, en local). Una tarea
// cada vez; el progreso y el estado se muestran en la UI.
class AiController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(ProjectController* project READ project WRITE setProject NOTIFY projectChanged)
    Q_PROPERTY(QVariantList models READ models NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList voices READ voices NOTIFY modelsChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(double progress READ progress NOTIFY stateChanged) // 0..1, -1 = indeterminado
    Q_PROPERTY(QString modelsFolder READ modelsFolder CONSTANT)
    // Palabras que se oyen en la línea de tiempo: [{text, start, end (segundos), startFrame, endFrame}].
    Q_PROPERTY(QVariantList words READ words NOTIFY wordsChanged)
    // Hay medios audibles sin transcribir (el panel de transcripción ofrece hacerlo).
    Q_PROPERTY(bool untranscribed READ untranscribed NOTIFY wordsChanged)
    // El modelo de reducción de ruido está instalado (y en uso por el audio).
    Q_PROPERTY(bool denoiseAvailable READ denoiseAvailable NOTIFY modelsChanged)
    // Clips cortos automáticos: se está buscando, y los tramos encontrados (de mejor a peor):
    // [{index, startFrame, endFrame, seconds, score, text}] en fotogramas de la línea de tiempo.
    Q_PROPERTY(bool findingShorts READ findingShorts NOTIFY shortsChanged)
    Q_PROPERTY(QVariantList shorts READ shorts NOTIFY shortsChanged)
    // Stable Diffusion del usuario: {state: "checking", "ready" u "off", message, address, models, current,
    // memory (texto: lo libre en la tarjeta)}.
    Q_PROPERTY(QVariantMap imageServer READ imageServer NOTIFY imageServerChanged)
    // Fotograma que se va a variar: {state: "", "loading", "ready" u "off", message, url, time}.
    Q_PROPERTY(QVariantMap imageBase READ imageBase NOTIFY imageBaseChanged)
    // Las últimas creadas: [{url, seed, added}].
    Q_PROPERTY(QVariantList generatedImages READ generatedImages NOTIFY generatedImagesChanged)
    Q_PROPERTY(QVariantList generatedMusic READ generatedMusic NOTIFY generatedMusicChanged)
    Q_PROPERTY(QVariantList generatedSounds READ generatedSounds NOTIFY generatedSoundsChanged)
    Q_PROPERTY(QString soundPrompt READ soundPrompt NOTIFY soundPromptChanged)

public:
    explicit AiController(QObject* parent = nullptr);
    ~AiController() override;

    ProjectController* project() const { return m_project; }
    void setProject(ProjectController* project);
    // [{id, name, description, task, sizeMB, installed, downloading, license}]
    QVariantList models() const;
    bool busy() const { return m_task != Task::None; }
    QString status() const { return m_status; }
    double progress() const { return m_progress; }
    QString modelsFolder() const;
    QVariantList words() const { return m_wordsList; }
    bool untranscribed() const { return m_untranscribed; }
    bool denoiseAvailable() const;

    Q_INVOKABLE void downloadModel(const QString& id);
    // Ortografía de los títulos y subtítulos (Hunspell, sin IA). `language`: "es" o "en".
    // Hay diccionario instalado para ese idioma.
    Q_INVOKABLE bool spellingAvailable(const QString& language) const;
    // Descarga el diccionario del idioma.
    Q_INVOKABLE void installDictionary(const QString& language);
    // Palabras dudosas de todos los clips de título, en orden de la línea de tiempo:
    // [{clipId, word, start, length, text (del título), seconds, suggestions}]. Vacío si falta el diccionario.
    Q_INVOKABLE QVariantList checkSpelling(const QString& language);
    // Cambia la palabra en `start`/`length` del título (si sigue siendo `word`). Un solo paso de deshacer por título.
    Q_INVOKABLE bool replaceMisspelling(qint64 clipId, int start, int length, const QString& word, const QString& replacement);
    // La palabra deja de marcarse en esta sesión.
    Q_INVOKABLE void ignoreWord(const QString& word);
    // La palabra se guarda en el diccionario personal (para siempre, en todos los proyectos).
    Q_INVOKABLE void addToDictionary(const QString& word);
    Q_INVOKABLE void removeModel(const QString& id);
    Q_INVOKABLE void openModelsFolder() const;
    // Idiomas de transcripción: [{code, name}] ("auto" = detectar).
    Q_INVOKABLE QVariantList languages() const;
    // ¿Cuántos MB hay que descargar para transcribir con este modelo ("" = solo detección de voz)?
    Q_INVOKABLE double pendingDownloadMB(const QString& modelId) const;

    // Transcribe los medios que se oyen en la línea de tiempo (los que aún no tienen transcripción,
    // o todos con `retranscribe`) y, con `createTrack`, crea una pista de subtítulos. Descarga los
    // modelos que falten.
    // Estilos de subtítulos: {id, name, maxCharsPerLine, maxLines}. transcribe() usa el de `style`.
    Q_INVOKABLE QVariantList subtitleStyles() const;
    Q_INVOKABLE void transcribe(const QString& modelId, const QString& language, bool retranscribe, bool createTrack,
                                int maxCharsPerLine = 42, int maxLines = 2, const QString& style = QString());
    // Detecta la voz de los medios audibles y elimina los silencios de la línea de tiempo (en todas
    // las pistas desbloqueadas, cerrando huecos).
    Q_INVOKABLE void removeSilences(double threshold, int minSilenceMs, int paddingMs);
    // Baja los clips seleccionados (la música) `reductionDb` decibelios mientras se oye voz en los
    // demás, con rampas de `fadeSeconds`.
    Q_INVOKABLE void duckMusic(double reductionDb, double fadeSeconds);
    // Marca los pulsos de la música del clip seleccionado (con audio) en la línea de tiempo.
    Q_INVOKABLE void markBeats();
    // Busca en el clip seleccionado (con audio, a velocidad normal) los mejores tramos de unos
    // `targetSeconds` segundos (hasta `count`). El resultado queda en `shorts`.
    Q_INVOKABLE void findShorts(double targetSeconds, int count);
    // Saca a la línea de tiempo, después del final, una copia de cada tramo elegido de `shorts`
    // (por su `index`). Devuelve cuántas se hicieron.
    Q_INVOKABLE int createShorts(const QVariantList& indexes);
    Q_INVOKABLE void cancelShorts();
    bool findingShorts() const { return m_findingShorts; }
    QVariantList shorts() const { return m_shortsList; }
    // Divide los clips seleccionados en los cambios de escena del primero de video.
    Q_INVOKABLE void splitScenes();
    // Borra de todo el clip seleccionado el objeto que hay en (u, v) (fracciones del fotograma del
    // cabezal): lo sigue con SAM 2 y rellena el hueco con LaMa. El clip pasa a usar el video nuevo
    // (sin audio: el original se separa antes a su pista).
    Q_INVOKABLE void eraseObject(double u, double v);
    // Color local: recorta con IA a las personas (`kind` "portrait") o al sujeto ("general") del clip
    // seleccionado y deja encima una copia recortada para darle color solo a esa parte; con
    // `background`, la copia es el fondo en lugar del sujeto. La copia queda seleccionada.
    Q_INVOKABLE void localColor(const QString& kind, bool background);

    // Texto a voz (Kokoro): el audio se añade en el cabezal, en una pista de audio libre.
    // [{id, name, language}]
    // Con las voces propias primero: además {own: imitada, model: id del modelo, installed}.
    QVariantList voices() const;
    Q_INVOKABLE void speak(const QString& text, const QString& voice, double speed);

    // Imágenes a partir de una descripción, con el Stable Diffusion del usuario (API de AUTOMATIC1111).
    QVariantMap imageServer() const;
    QVariantList generatedImages() const;
    Q_INVOKABLE void checkImageServer();
    // Guarda la dirección y comprueba. "" = la de este equipo.
    Q_INVOKABLE void setImageServerAddress(const QString& address);
    // Medidas con la proporción del proyecto.
    Q_INVOKABLE QSize imageSize(double megapixels) const;
    QVariantMap imageBase() const { return m_imageBase; }
    // Compone en segundo plano el fotograma del cabezal, con o sin los títulos del video, para variarlo.
    Q_INVOKABLE void prepareImageBase(bool clean);
    // {prompt, negative, model, megapixels, count, steps, seed}. Termina con imagesCreated(). Con
    // {vary: true, strength: 0..1} parte del fotograma preparado, y la descripción puede ir vacía.
    Q_INVOKABLE void createImages(const QVariantMap& options);
    // Copia las elegidas junto al proyecto y las importa. Devuelve cuántas.
    Q_INVOKABLE int addGeneratedImages(const QVariantList& indexes);

    // Música instrumental con ACE Music v1 Flash: propuestas para escuchar antes de elegir.
    // [{url, seconds, added}]
    QVariantList generatedMusic() const;
    // {style: descripción en inglés, details: lo que añade quien usa el programa (se traduce),
    // seconds, count}. Termina con musicCreated().
    Q_INVOKABLE void createMusic(const QVariantMap& options);
    // Copia la propuesta junto al proyecto y la pone en el cabezal, en una pista de audio libre.
    Q_INVOKABLE bool addGeneratedMusic(int index);

    // Efectos de sonido con MOSS-SoundEffect v2, con el mismo recorrido que la música.
    QVariantList generatedSounds() const;
    QString soundPrompt() const { return m_soundRequest.description; } // lo último que se pidió, en inglés
    // {text, english: ya está en inglés, seconds, count, steps}. Termina con soundsCreated().
    Q_INVOKABLE void createSounds(const QVariantMap& options);
    Q_INVOKABLE bool addGeneratedSound(int index);

    // Traduce la pista de subtítulos (ver exportSrt) a una pista nueva con los mismos tiempos.
    Q_INVOKABLE void translateSubtitles(const QString& from, const QString& to);
    // Separa la voz del resto del audio del clip seleccionado en dos pistas nuevas.
    Q_INVOKABLE void separateVoice();
    // Voz propia a partir de una muestra (audio o video): se guarda su perfil, no la grabación.
    // `allowed`: quien usa el programa confirma que la voz es suya o que tiene permiso de su dueño.
    Q_INVOKABLE void learnVoice(const QString& name, const QUrl& sample, bool allowed);
    Q_INVOKABLE void removeVoice(const QString& id);
    // Recorta el fondo del clip de video seleccionado con un mate de IA. kind: "portrait" (MODNet,
    // personas) o "general" (BiRefNet, cualquier sujeto; más lento).
    Q_INVOKABLE void removeBackground(const QString& kind);
    // Sustituye el video del clip seleccionado por una versión escalada (×2 o ×4) con Real-ESRGAN.
    Q_INVOKABLE void upscale(int scale);
    // Cámara lenta suave: RIFE multiplica los fotogramas por `factor` y el clip pasa a ir `factor`
    // veces más despacio (el audio original queda separado, a su velocidad).
    Q_INVOKABLE void slowMotion(int factor);
    // Sigue el movimiento de la región de la primera máscara del clip seleccionado desde el cabezal
    // hasta el final del clip: la máscara queda animada y los demás clips seleccionados (títulos,
    // imágenes) se mueven con ella. Con `scaleRotation`, la máscara y los clips adjuntos también
    // crecen y giran con el objeto.
    Q_INVOKABLE void trackMotion(bool scaleRotation = false);
    // Seguimiento planar: el clip de imagen o video seleccionado (con el cabezal sobre él) se clava al
    // plano que ocupa sobre el clip de video de debajo, y lo acompaña con perspectiva hasta el final.
    Q_INVOKABLE void trackPlane();
    // Etiqueta por lo que se ve los medios de la biblioteca que sean imagen o video: los seleccionados
    // en la línea de tiempo o, si no hay, los que aún no tienen etiquetas de contenido.
    Q_INVOKABLE void tagByContent();
    // Cambia el formato del proyecto (aspect: "9:16", "1:1" o "4:5") y anima la posición del clip
    // seleccionado para que su sujeto quede centrado.
    // Reencuadre a otra relación de aspecto ("9:16", "1:1", "4:5", "16:9"...): el clip elegido sigue
    // al sujeto en horizontal y en vertical; con `zoom`, además se acerca cuando ocupa poco.
    Q_INVOKABLE void autoReframe(const QString& aspect, bool zoom = false);
    // Recorta el objeto señalado (u, v en fracciones de la capa, en el fotograma del cabezal) del clip
    // seleccionado con SAM 2, por todo el clip: desde el cabezal hacia delante y hacia atrás.
    Q_INVOKABLE void segmentObject(double u, double v);
    // Busca las caras del clip de video o imagen seleccionado (por su tramo) y las pixela.
    Q_INVOKABLE void pixelateFaces();
    // Igual, pero para retocar la piel de las caras en lugar de taparlas.
    Q_INVOKABLE void retouchFaces();
    // Vuelve a analizar las caras de un clip que ya las pixela o retoca, conservando lo que hacía.
    Q_INVOKABLE void reanalyzeFaces();
    // Estima la profundidad del clip de video seleccionado (por su tramo) para reiluminarlo con una luz virtual.
    Q_INVOKABLE void relight();
    Q_INVOKABLE void cancel();
    // Otra parte del programa (el asistente) usa la IA: cuenta como la tarea en curso hasta release().
    // false si ya hay una. `gpuBytes`: avisa si a la tarjeta gráfica le queda menos.
    bool reserve(const QString& status, qint64 gpuBytes = 0);
    void showReserved(const QString& status, double progress); // lo que cuenta mientras tanto
    void release();
    // Carpeta para lo generado: junto al proyecto guardado o en los datos de la aplicación.
    QString generatedFolder(bool create = true) const;
    // El encargo de traducir `text` del español al inglés. Añade a `models` el que hace falta.
    QJsonObject toEnglish(const QString& text, QStringList& models) const;
    // Petición para leer `text` en voz alta, y los modelos que necesita.
    QJsonObject voiceRequest(const QString& text, const QString& voice, double speed, const QString& output, QStringList& models) const;

    // Edición por texto: elimina de la línea de tiempo lo que ocupan las palabras [first, last].
    Q_INVOKABLE void deleteWords(int first, int last);
    // Índice de la palabra que suena en el fotograma (o -1).
    Q_INVOKABLE int wordAt(qint64 frame) const;

    Q_INVOKABLE bool importSrt(const QUrl& file);
    // Exporta la pista de subtítulos: la del clip de título seleccionado o, si no, la superior con títulos.
    Q_INVOKABLE bool exportSrt(const QUrl& file);
    Q_INVOKABLE bool hasSubtitleTrack() const;

signals:
    void projectChanged();
    void modelsChanged(); // también las voces
    void voiceLearned(const QString& id);
    void stateChanged();
    void reservationCanceled();
    void wordsChanged();
    void shortsChanged();
    void imageServerChanged();
    void generatedImagesChanged();
    void imagesCreated();
    void imageBaseChanged();
    void generatedMusicChanged();
    void musicCreated();
    void generatedSoundsChanged();
    void soundPromptChanged();
    void soundsCreated();
    void errorOccurred(const QString& message);
    void notice(const QString& message);

private:
    enum class Task {
        None, Download, Transcribe, Silences, Duck, Beats, Scenes, Speak, Translate, Separate, Matte, Upscale, SlowMotion, Track,
        Reframe, Faces, Erase, Depth, Plane, Tags, Images, Reserved, Learn, Music, Sound
    };
    // Clip sobre el que se analiza (pulsos, escenas) y cómo se lleva su tiempo a la línea de tiempo.
    struct ClipContext {
        movix::core::Id clipId = movix::core::kNoId;
        movix::core::FramePos start = 0;
        movix::core::FramePos duration = 0;
        movix::TimeUs sourceIn = 0;
        double speed = 1.0;
        std::vector<movix::core::Id> targets; // clips que se dividen (escenas)
        movix::TimeUs shownFrom = 0;          // tramo del medio que llega a verse (pixelado de caras)
        movix::TimeUs shownTo = 0;
    };
    // Primer clip seleccionado que cumple `accept`.
    std::optional<ClipContext> selectedClip(const std::function<bool(const movix::core::Clip&, const movix::core::MediaItem&)>& accept) const;
    movix::core::FramePos toTimeline(movix::TimeUs source) const;
    struct MediaJob {
        movix::core::Id mediaId = movix::core::kNoId;
        QString path;
        QString name;
    };

    void setState(Task task, const QString& status, double progress);
    void finishTask();
    void failTask(const QString& message);
    // Medios con audio que se oyen en la línea de tiempo activa.
    std::vector<MediaJob> audibleMedia(bool onlyUntranscribed) const;
    bool startTask(Task task, std::vector<MediaJob> media, QStringList models);
    void continueTask();
    void completeTranscription();
    void completeSilences();
    void completeDucking();
    // La línea de tiempo sin los clips que se atenúan: de ella sale la voz.
    movix::core::Project voiceOnly() const;
    std::vector<movix::core::Id> m_duckTargets;
    double m_duckGain = 0.25;
    double m_duckFade = 0.4;
    void onDownloadFinished(const QString& modelId, bool ok, const QString& error);
    void onJobFinished(int job, const QJsonObject& result);
    void onJobFailed(int job, const QString& error, bool canceled);
    void rebuildWords();
    const movix::core::Track* exportTrack() const;

    QPointer<ProjectController> m_project;
    movix::ai::ModelDownloader m_downloader;
    movix::ai::AiWorkerClient m_worker;
    void startFaces(); // análisis de caras según m_faceMode
    Task m_task = Task::None;
    QString m_status;
    double m_progress = -1.0;
    bool m_canceling = false;
    // Avisa si otro programa ocupa la tarjeta gráfica: la tarea puede tardar mucho más o fallar.
    void warnIfGpuBusy();
    void warnIfGpuBelow(qint64 needed);
    void onImages(const QList<movix::ai::GeneratedImage>& images);

    // Crear imágenes
    struct Picture {
        QString path;
        qint64 seed = -1;
        bool added = false;
    };
    movix::ai::ImageServer m_images;
    QString m_imageState = QStringLiteral("checking");
    QString m_imageMessage;
    QString m_imageCurrent;
    QStringList m_imageModels;
    std::vector<Picture> m_pictures;
    std::unique_ptr<QTemporaryDir> m_pictureDir; // hasta que se eligen; se borra al cerrar
    int m_pictureCount = 0;
    QVariantMap m_imageBase{{"state", QString()}};
    QImage m_basePicture;
    int m_baseRequest = 0; // el pedido vigente
    bool m_varying = false; // las que se están creando parten de un fotograma

    // Crear música y efectos de sonido
    struct Tune {
        QString path;
        double seconds = 0;
        bool added = false;
    };
    movix::ai::MusicEngine m_music;
    movix::ai::MusicRequest m_musicRequest;
    movix::ai::SoundEngine m_sound;
    movix::ai::SoundRequest m_soundRequest;
    std::vector<Tune> m_tunes, m_sounds;
    std::unique_ptr<QTemporaryDir> m_tuneDir; // hasta que se eligen; se borra al cerrar
    QString tuneFolder();
    static QVariantList tuneList(const std::vector<Tune>& tunes);
    // Lo creado sustituye a las propuestas anteriores. Devuelve los archivos viejos, para borrarlos cuando
    // la interfaz los suelte; vacío y con la tarea fallida si no se pudo leer nada.
    bool takeTunes(const QStringList& files, std::vector<Tune>& tunes, QStringList& old);
    bool addTune(std::vector<Tune>& tunes, int index, const QString& action, const QString& track);
    void startMusic();
    void onMusic(const QStringList& files);
    void startSounds();
    void onSounds(const QStringList& files);

    // Tarea en curso
    QStringList m_downloads;        // modelos pendientes de descargar
    std::deque<MediaJob> m_queue;   // medios pendientes de procesar
    int m_totalJobs = 0;
    int m_currentJob = -1;
    MediaJob m_current;
    QString m_modelId;
    QString m_language;
    bool m_createTrack = false;
    int m_maxChars = 42;
    int m_maxLines = 2;
    QString m_subtitleStyle; // estilo preparado de los subtítulos que se van a crear
    double m_vadThreshold = 0.5;
    int m_minSilenceMs = 500;
    int m_paddingMs = 150;
    std::map<movix::core::Id, std::vector<movix::core::SpeechRange>> m_speech;
    ClipContext m_clip;
    bool m_findingShorts = false;
    int m_faceMode = -1;  // la tarea de caras es para: 0 pixelar, 1 retocar, -1 lo que ya hace el clip
    int m_localColor = 0; // la tarea de recorte en curso es para color local: 0 no, 1 sujeto, 2 fondo
    QVariantList m_shortsList;
    movix::core::Id m_shortsClip = movix::core::kNoId;
    std::vector<std::pair<movix::core::FramePos, movix::core::FramePos>> m_shortsRanges;
    std::shared_ptr<std::atomic<bool>> m_shortsCancel;
    // Texto a voz, traducción y separación
    QJsonObject m_request;              // petición preparada (se envía tras descargar los modelos)
    movix::core::FramePos m_atFrame = 0;
    movix::core::Id m_sourceTrack = movix::core::kNoId;
    QString m_trackSuffix;
    int m_factor = 2;
    movix::core::FramePos m_trackStartRel = 0; // fotograma (relativo al clip) donde empieza el seguimiento
    bool m_trackScaleRotation = false;
    std::unique_ptr<movix::ai::Speller> m_speller;
    QString m_spellerLanguage;
    QSet<QString> m_ignoredWords;
    int m_tagged = 0, m_taggedMedia = 0; // etiquetas puestas y medios etiquetados en la tarea
    movix::core::Id m_planeBackground = movix::core::kNoId; // clip de debajo, el que se sigue
    QString m_aspect;
    bool m_reframeZoom = false;
    void startVideoJob(Task task, const QString& modelId, const char* type, const QString& suffix, int factor);
    // Añade un archivo de audio generado como medio y lo coloca en `frame` en una pista de audio
    // libre (o nueva). Devuelve el id del clip.
    movix::core::Id addGeneratedAudio(movix::core::Project& p, const QString& path, movix::core::FramePos frame,
                                      double speed, const std::string& trackName);

    // Palabras de la línea de tiempo (edición por texto)
    std::vector<movix::core::TimedWord> m_words;
    QVariantList m_wordsList;
    bool m_untranscribed = false;

    QThreadPool m_basePool; // el último: al destruirse espera a los trabajos, que usan lo de arriba
};
