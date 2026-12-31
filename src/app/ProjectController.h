#pragma once

#include "AutosaveStore.h"
#include "ExportController.h"
#include "RecordController.h"
#include "TemplateStore.h"
#include "TimelineModels.h"
#include "VoiceoverController.h"
#include "core/Edits.h"
#include "core/History.h"
#include "core/ProjectFile.h"
#include "playback/TimelinePlayer.h"

#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <QSize>

#include <memory>
#include <atomic>
#include <map>
#include <mutex>
#include <optional>

namespace movix::ofx {
enum class Role;
}

// Controlador del proyecto abierto: une la interfaz con el núcleo (historial, ediciones, archivo),
// mantiene sincronizados los modelos y el reproductor, y se ocupa del autoguardado.
class ProjectController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(MediaListModel* media READ media CONSTANT)
    // Búsqueda de la biblioteca de medios (ver core/MediaSearch.h) y las etiquetas puestas a mano,
    // de la más usada a la menos.
    Q_PROPERTY(QString mediaFilter READ mediaFilter WRITE setMediaFilter NOTIFY mediaFilterChanged)
    Q_PROPERTY(QStringList mediaTags READ mediaTags NOTIFY mediaTagsChanged)
    Q_PROPERTY(TrackListModel* tracks READ tracks CONSTANT)
    Q_PROPERTY(ClipListModel* clips READ clips CONSTANT)
    Q_PROPERTY(movix::playback::TimelinePlayer* player READ player CONSTANT)
    Q_PROPERTY(movix::playback::TimelinePlayer* sourcePlayer READ sourcePlayer CONSTANT)
    Q_PROPERTY(ExportController* exporter READ exporter CONSTANT)
    Q_PROPERTY(QString projectName READ projectName NOTIFY fileChanged)
    Q_PROPERTY(QUrl fileUrl READ fileUrl NOTIFY fileChanged)
    Q_PROPERTY(bool modified READ isModified NOTIFY historyChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY historyChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY historyChanged)
    Q_PROPERTY(int canvasWidth READ canvasWidth NOTIFY settingsChanged)
    Q_PROPERTY(int canvasHeight READ canvasHeight NOTIFY settingsChanged)
    Q_PROPERTY(double frameRate READ frameRate NOTIFY settingsChanged)
    Q_PROPERTY(QString frameRateText READ frameRateText NOTIFY settingsChanged)
    Q_PROPERTY(qint64 frameRateNum READ frameRateNum NOTIFY settingsChanged)
    Q_PROPERTY(qint64 frameRateDen READ frameRateDen NOTIFY settingsChanged)
    Q_PROPERTY(qint64 durationFrames READ durationFrames NOTIFY timelineChanged)
    Q_PROPERTY(int videoTrackCount READ videoTrackCount NOTIFY timelineChanged)
    Q_PROPERTY(int audioTrackCount READ audioTrackCount NOTIFY timelineChanged)
    Q_PROPERTY(QVariantList selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(int importing READ importing NOTIFY importingChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)

public:
    explicit ProjectController(QObject* parent = nullptr);
    ~ProjectController() override;

    MediaListModel* media() { return &m_media; }
    QString mediaFilter() const { return m_media.filter(); }
    void setMediaFilter(const QString& query);
    QStringList mediaTags() const { return m_mediaTags; }
    TrackListModel* tracks() { return &m_tracks; }
    ClipListModel* clips() { return &m_clips; }
    movix::playback::TimelinePlayer* player() { return m_player.get(); }
    movix::playback::TimelinePlayer* sourcePlayer() { return m_sourcePlayer.get(); }
    ExportController* exporter() { return &m_exporter; }

    QString projectName() const;
    QUrl fileUrl() const { return m_fileUrl; }
    bool isModified() const { return !m_history.isClean(); }
    bool canUndo() const { return m_history.canUndo(); }
    bool canRedo() const { return m_history.canRedo(); }
    QString undoText() const { return QString::fromStdString(m_history.undoText()); }
    QString redoText() const { return QString::fromStdString(m_history.redoText()); }
    int canvasWidth() const { return project().settings.width; }
    int canvasHeight() const { return project().settings.height; }
    double frameRate() const { return project().settings.frameRate.value(); }
    QString frameRateText() const;
    qint64 frameRateNum() const { return project().settings.frameRate.num; }
    qint64 frameRateDen() const { return project().settings.frameRate.den; }
    qint64 durationFrames() const { return project().duration(); }
    int videoTrackCount() const { return int(project().videoTracks.size()); }
    int audioTrackCount() const { return int(project().audioTracks.size()); }
    QVariantList selection() const;
    int importing() const { return m_importing; }
    QString sourceName() const { return m_sourceName; }

    const movix::core::Project& project() const { return m_history.project(); }
    std::shared_ptr<const movix::core::Project> snapshot() const { return m_snapshot; }
    // Sustituye el estado del proyecto en un solo paso de deshacer (lo que propuso el asistente).
    bool replaceProject(const QString& text, const movix::core::Project& next)
    {
        return apply(text, [&](movix::core::Project& p) {
            p = next;
            return true;
        });
    }
    // Edición desde otros controladores (IA): se registra en el historial como cualquier otra.
    bool applyEdit(const QString& text, const std::function<bool(movix::core::Project&)>& edit) { return apply(text, edit); }
    QSet<movix::core::Id> selectedClips() const { return m_selection; }

    // --- Proyecto ---
    Q_INVOKABLE void newProject();
    Q_INVOKABLE bool openProject(const QUrl& url);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QUrl& url);
    Q_INVOKABLE void setProjectSettings(int width, int height, int fpsNum, int fpsDen);
    // Espacio de color: "sdr" (Rec.709), "pq" (HDR10, Rec.2020) o "hlg" (Rec.2020).
    Q_PROPERTY(QString colorMode READ colorMode NOTIFY settingsChanged)
    QString colorMode() const;
    Q_INVOKABLE void setColorMode(const QString& mode);
    // Componer en luz lineal: fusión, opacidad y fundidos mezclan como la luz real.
    Q_PROPERTY(bool linearLight READ linearLight NOTIFY settingsChanged)
    bool linearLight() const { return project().settings.linearLight; }
    Q_INVOKABLE void setLinearLight(bool on);
    // Copias de un cierre inesperado: si hay, las reserva para esta ventana y emite recoveryAvailable.
    Q_INVOKABLE bool checkRecovery();
    Q_INVOKABLE void recoverAutosave();
    Q_INVOKABLE void discardRecovery();
    // Últimos proyectos abiertos o guardados: [{name, folder, url}].
    Q_PROPERTY(QVariantList recentProjects READ recentProjects NOTIFY recentProjectsChanged)
    QVariantList recentProjects() const;
    Q_INVOKABLE void clearRecentProjects();
    // Lo que contenía el archivo del proyecto antes de cada guardado: [{file, when}].
    Q_INVOKABLE QVariantList projectVersions() const;
    Q_INVOKABLE bool openVersion(const QString& path);
    // Archivos del proyecto que no se encontraron: [{path, name}]. Se buscan en segundo plano.
    Q_PROPERTY(QVariantList missingFiles READ missingFiles NOTIFY missingFilesChanged)
    Q_PROPERTY(bool locating READ locating NOTIFY missingFilesChanged)
    QVariantList missingFiles() const { return m_missingFiles; }
    bool locating() const { return m_locating; }
    Q_INVOKABLE void locateMissing(const QString& path, const QUrl& url); // el archivo elegido
    Q_INVOKABLE void locateMissingIn(const QUrl& folder);                 // por nombre, con subcarpetas
    Q_INVOKABLE void shutdown(); // cierre ordenado: elimina el autoguardado
    // Intercambio con OpenTimelineIO: importar crea un proyecto nuevo (sin guardar) con la línea
    // de tiempo; exportar escribe la secuencia principal.
    Q_INVOKABLE void importOtio(const QUrl& url);
    Q_INVOKABLE bool exportOtio(const QUrl& url);

    // --- Medios ---
    Q_INVOKABLE void importFiles(const QList<QUrl>& urls);
    Q_INVOKABLE void removeMedia(qint64 mediaId);
    // Etiquetas de varios medios: `text` son etiquetas separadas por comas. Con `add` se suman a las
    // que ya tienen; si no, las sustituyen.
    Q_INVOKABLE bool setMediaTags(const QVariantList& mediaIds, const QString& text, bool add);
    // Las etiquetas puestas a mano de un medio, separadas por comas.
    Q_INVOKABLE QString mediaTagsText(qint64 mediaId) const;
    Q_INVOKABLE void previewMedia(qint64 mediaId);
    Q_INVOKABLE QVariantMap mediaInfo(qint64 mediaId) const;

    // --- Línea de tiempo ---
    Q_INVOKABLE bool appendToTimeline(qint64 mediaId);
    Q_INVOKABLE bool placeMedia(qint64 mediaId, qint64 trackId, qint64 frame);
    // `offsetKind` ("video" o "audio"): solo cambian de pista los clips de ese tipo.
    Q_INVOKABLE bool moveClips(const QVariantList& clipIds, qint64 delta, int trackOffset, const QString& offsetKind = QString());
    // mode: "normal", "ripple" o "roll" (ver edit::TrimMode). `alone`: sin los clips vinculados.
    Q_INVOKABLE qint64 trimClip(qint64 clipId, bool startEdge, qint64 frame, const QString& mode = QString(), bool alone = false);
    Q_INVOKABLE bool slipClip(qint64 clipId, qint64 delta, bool alone = false);
    // Cómo quedarían los clips que cambian con ese recorte (o deslizamiento): {id: {start, duration,
    // sourceIn}}. No edita nada: es la vista previa mientras se arrastra.
    Q_INVOKABLE QVariantMap trimPreview(qint64 clipId, bool startEdge, qint64 frame, const QString& mode, bool alone) const;
    Q_INVOKABLE QVariantMap slipPreview(qint64 clipId, qint64 delta, bool alone) const;

    // --- Clips vinculados ---
    // Con el vínculo activado, mover, recortar, dividir, copiar o eliminar un clip incluye a los suyos.
    Q_PROPERTY(bool linkedEditing READ linkedEditing WRITE setLinkedEditing NOTIFY linkedEditingChanged)
    bool linkedEditing() const { return m_linkedEditing; }
    void setLinkedEditing(bool on);
    // La selección y, si el vínculo está activado, los clips vinculados a ella.
    Q_INVOKABLE QVariantList linkedSelection() const;
    Q_INVOKABLE void toggleLink(); // vincula la selección o, si ya hay vínculos, los quita
    Q_INVOKABLE bool selectionLinked() const;

    // --- Tramo marcado ---
    // {in, out} de la secuencia activa en fotogramas (−1 = sin marcar).
    Q_PROPERTY(QVariantMap markedRange READ markedRange NOTIFY timelineChanged)
    QVariantMap markedRange() const;
    Q_INVOKABLE void markRange(bool start); // el principio o el final, en el cabezal
    Q_INVOKABLE void clearRange();
    Q_INVOKABLE void jumpToRange(bool start);
    // Lo que se puede exportar de la secuencia principal: {duration} y, si los hay, {markedStart,
    // markedEnd} y {selectionStart, selectionEnd}.
    Q_INVOKABLE QVariantMap exportRanges() const;
    Q_INVOKABLE void splitAtPlayhead();
    Q_INVOKABLE void deleteSelection(bool ripple);
    Q_INVOKABLE void setClipEnabled(qint64 clipId, bool enabled);

    // --- Propiedades animables (evaluadas en el cabezal) ---
    // prop: "x", "y", "scale", "rotation", "opacity", "volume".
    Q_INVOKABLE void setClipProperty(qint64 clipId, const QString& prop, double value);
    Q_INVOKABLE void toggleKeyframe(qint64 clipId, const QString& prop);
    Q_INVOKABLE void resetClipProperty(qint64 clipId, const QString& prop);
    // Cómo se llega desde el keyframe del cabezal al siguiente: "linear", "hold" o "smooth".
    // `prop` es una propiedad animable o "color" (keyframes de color).
    // `interp`: "linear", "hold", "smooth", "bezier" o "bezier(x1,y1,x2,y2)" (ver EasingNames.h).
    Q_INVOKABLE void setKeyInterpolation(qint64 clipId, const QString& prop, const QString& interp);
    // Abre el editor de la curva Bézier de un keyframe (lo muestra la ventana principal). `target` lo
    // describe: {kind: "prop" | "color" | "effect" | "ofx", clipId, prop o index y key, interp}.
    Q_INVOKABLE void requestKeyCurve(const QVariantMap& target);
    // {value, animated, keyHere, interp, hasPrev, hasNext} de la propiedad en el cabezal.
    Q_INVOKABLE QVariantMap propertyState(qint64 clipId, const QString& prop) const;
    // Posición x e y a la vez (arrastre en el visor: un solo paso de deshacer). `prefix`: "" la del
    // clip, o "mask.<índice>." la de una máscara.
    Q_INVOKABLE void setClipPosition(qint64 clipId, double x, double y, const QString& prefix = QString());
    // Lleva el cabezal al keyframe anterior/siguiente de cualquier propiedad del clip.
    Q_INVOKABLE void jumpToKeyframe(qint64 clipId, bool forward);
    // Fotogramas (relativos a la línea de tiempo) con keyframes en el clip: para dibujarlos.
    Q_INVOKABLE QVariantList keyframeFrames(qint64 clipId) const;
    // Geometría del clip en el cabezal, en fracciones del lienzo: {cx, cy, hw, hh, rotation}.
    Q_INVOKABLE QVariantMap clipGeometry(qint64 clipId) const;

    // --- Velocidad, fundidos, transiciones, títulos, audio ---
    Q_INVOKABLE void setClipSpeed(qint64 clipId, double speed); // fija (quita la variable)
    Q_INVOKABLE void setReverse(qint64 clipId, bool reverse);
    Q_INVOKABLE void setFades(qint64 clipId, double inSeconds, double outSeconds, bool audio);
    Q_INVOKABLE void setDenoise(qint64 clipId, double amount);

    // --- Mezclador y efectos de audio ---
    // Pistas que suenan en la secuencia activa: [{id, name, volume, pan, muted}].
    Q_PROPERTY(QVariantList mixerTracks READ mixerTracks NOTIFY historyChanged)
    QVariantList mixerTracks() const;
    Q_PROPERTY(double masterVolume READ masterVolume NOTIFY historyChanged)
    double masterVolume() const;
    Q_INVOKABLE void setMasterVolume(double volume);
    Q_INVOKABLE void setTrackPan(qint64 trackId, double pan);
    // Picos de lo que se oye ahora: {"master": [izq, der], "<id de pista>": [izq, der]}.
    Q_INVOKABLE QVariantMap audioLevels() const;
    // settings: eq (5 ganancias en dB), threshold, ratio, gainDb; lo que no venga se conserva.
    Q_INVOKABLE void setAudioEffects(qint64 clipId, const QVariantMap& settings);
    // Mide la sonoridad del clip en segundo plano y ajusta su ganancia para llegar a `targetLufs`.
    Q_PROPERTY(bool normalizing READ isNormalizing NOTIFY normalizingChanged)
    bool isNormalizing() const { return m_normalizing; }
    Q_INVOKABLE void normalizeLoudness(qint64 clipId, double targetLufs);
    // Un solo gesto para la voz: reduce el ruido, ecualiza para que se entienda, comprime un poco y
    // lleva la sonoridad a `targetLufs`. Lo último se mide aparte (otro paso de deshacer).
    Q_INVOKABLE void enhanceVoice(qint64 clipId, double targetLufs = -16.0);
    Q_INVOKABLE void removeDucking(const QVariantList& clipIds);

    // --- Reparar video ---
    // settings: denoise, lens, stabilize (segundos), deflicker; lo que no venga se conserva. Si la
    // estabilización o el parpadeo necesitan analizar el material, se hace en segundo plano y se
    // aplica al terminar.
    Q_INVOKABLE void repairVideo(qint64 clipId, const QVariantMap& settings);
    // Avance del análisis en curso (0..1) o −1 si no hay ninguno.
    Q_PROPERTY(double analysisProgress READ analysisProgress NOTIFY analysisChanged)
    double analysisProgress() const { return m_analysisProgress; }
    Q_INVOKABLE void cancelAnalysis();

    // --- Voz en off ---
    Q_PROPERTY(VoiceoverController* voiceover READ voiceover CONSTANT)
    VoiceoverController* voiceover() { return &m_voiceover; }
    Q_PROPERTY(RecordController* recorder READ recorder CONSTANT)
    RecordController* recorder() { return &m_recording; }

    // --- Fotogramas ---
    // Congela durante `seconds` el fotograma del cabezal del clip seleccionado (o del que se ve).
    Q_INVOKABLE bool freezeFrame(double seconds = 2.0);
    Q_INVOKABLE void setClipFlip(qint64 clipId, bool flipX, bool flipY);
    // Guarda el fotograma del cabezal como imagen (PNG o JPEG según la extensión).
    Q_INVOKABLE void saveFrame(const QUrl& url);
    Q_INVOKABLE QUrl suggestedFrameFile() const;

    // --- Marcadores ---
    // [{frame, label, color}] de la secuencia activa.
    Q_PROPERTY(QVariantList markers READ markers NOTIFY timelineChanged)
    QVariantList markers() const;
    Q_INVOKABLE void addMarker();                       // en el cabezal
    Q_INVOKABLE void removeMarker(qint64 frame);
    Q_INVOKABLE void clearMarkers();
    Q_INVOKABLE void jumpToMarker(bool forward);
    // Transiciones propias: [{type, name, category}].
    Q_PROPERTY(QVariantList transitionCatalog READ transitionCatalog CONSTANT)
    QVariantList transitionCatalog() const;
    // type: "none", uno de transitionCatalog o "ofx:<plugin>".
    Q_INVOKABLE bool setTransition(qint64 clipId, const QString& type, double seconds);
    // Aplica una transición en el corte más cercano a `frame` en la pista de la fila `trackRow`.
    Q_INVOKABLE bool dropTransition(const QString& type, qint64 trackId, qint64 frame);
    Q_INVOKABLE bool addTitle(int preset, qint64 trackId = -1, qint64 frame = -1);
    Q_INVOKABLE void setTitleStyle(qint64 clipId, const QVariantMap& style);
    Q_INVOKABLE void detachAudio(qint64 clipId);
    Q_INVOKABLE void setTrackVolume(qint64 trackId, double volume);
    // Títulos predefinidos seguidos de las plantillas del usuario ({name, text, user}); el índice es
    // el que recibe addTitle().
    Q_PROPERTY(QVariantList titlePresets READ titlePresets NOTIFY templatesChanged)
    QVariantList titlePresets() const;

    // --- Plantillas propias ---
    Q_PROPERTY(QStringList projectTemplates READ projectTemplates NOTIFY templatesChanged)
    QStringList projectTemplates() const;
    Q_INVOKABLE bool saveTitleTemplate(qint64 clipId, const QString& name);
    Q_INVOKABLE void removeTitleTemplate(int presetIndex);
    Q_INVOKABLE bool saveProjectTemplate(const QString& name);
    Q_INVOKABLE void removeProjectTemplate(const QString& name);
    // Proyecto nuevo (sin guardar) a partir de la plantilla.
    Q_INVOKABLE bool newFromTemplate(const QString& name);

    // --- Scripts (JavaScript, ver ScriptHost.h y docs/SCRIPTS.md) ---
    // Los incluidos y los de la carpeta del usuario: {name, description, path, builtin}.
    Q_PROPERTY(QVariantList scripts READ scripts NOTIFY scriptsChanged)
    QVariantList scripts() const { return m_scripts; }
    Q_INVOKABLE void reloadScripts();
    Q_INVOKABLE bool runScript(const QString& path); // un solo paso de deshacer
    Q_INVOKABLE void openScriptsFolder();
    Q_INVOKABLE void openLogsFolder(); // registros de la aplicación y volcados de fallos (ver AppLog.h)
    QString scriptsFolder() const;

    // --- Color (F3) ---
    // Corrección completa del clip: valores básicos, ruedas [r, g, b, master], curvas [[x, y]...],
    // hsl [[tono, saturación, luminancia] × 8], lutPath/lutName/lutIntensity e "identity".
    Q_INVOKABLE QVariantMap colorGrade(qint64 clipId) const;
    // key: "exposure", "contrast"..., "lift.r", "gamma.master", "hsl.3.saturation", "lutIntensity".
    Q_INVOKABLE void setColorValue(qint64 clipId, const QString& key, double value);
    // Corrige automáticamente exposición, balance de blancos, negro/blanco e intensidad del clip
    // según su imagen. Devuelve false (y avisa) si no se puede.
    Q_INVOKABLE bool autoColor(qint64 clipId);
    // Visión nocturna: aclara una toma oscura (sombras, exposición y color) y reduce el ruido que aparece.
    Q_INVOKABLE bool nightVision(qint64 clipId);
    // Acerca el aspecto del clip al de otro (luminancia, color, contraste y saturación medios).
    Q_INVOKABLE bool matchColor(qint64 clipId, qint64 referenceClipId);
    // Mueve una rueda ("lift", "gamma", "gain") de una vez (r, g, b sin tocar su master).
    Q_INVOKABLE void setColorWheel(qint64 clipId, const QString& wheel, double r, double g, double b);
    // channel: "master", "red", "green", "blue"; points: [[x, y], ...].
    Q_INVOKABLE void setColorCurve(qint64 clipId, const QString& channel, const QVariantList& points);
    Q_INVOKABLE bool setColorLut(qint64 clipId, const QUrl& file);
    // Espacios de cámara de OpenColorIO: [{name, family}]; "" quita la transformación de entrada.
    Q_INVOKABLE QVariantList ocioInputSpaces() const;
    Q_INVOKABLE void setColorInputSpace(qint64 clipId, const QString& space);
    // section: "basic", "wheels", "curves", "hsl", "lut" o "all".
    Q_INVOKABLE void resetColor(qint64 clipId, const QString& section);
    Q_INVOKABLE void toggleColorKeyframe(qint64 clipId);
    Q_INVOKABLE void copyColor(qint64 clipId);
    Q_INVOKABLE void pasteColor(); // a todos los clips de video seleccionados
    Q_PROPERTY(bool canPasteColor READ canPasteColor NOTIFY clipboardChanged)
    bool canPasteColor() const { return m_colorClipboard.has_value(); }

    // --- Croma, máscara y fusión (F3) ---
    // Cambia los campos presentes de {enabled, color, tolerance, softness, spill}.
    Q_INVOKABLE void setChromaKey(qint64 clipId, const QVariantMap& values);
    // Toma como color clave el del clip en (u, v), coordenadas de la propia capa (0..1).
    Q_INVOKABLE bool pickKeyColor(qint64 clipId, double u, double v);
    // Máscaras (shape: "rectangle", "ellipse", "linear", "path"; mode: "add", "subtract", "intersect").
    // Sus valores animables son las propiedades "mask.<índice>.x" (y, width, height, rotation, feather).
    Q_INVOKABLE int addMask(qint64 clipId, const QString& shape);
    Q_INVOKABLE void removeMask(qint64 clipId, int index);
    Q_INVOKABLE void setMaskShape(qint64 clipId, int index, const QString& shape);
    Q_INVOKABLE void setMaskOptions(qint64 clipId, int index, const QString& mode, bool invert);
    // points: [[x, y, inX, inY, outX, outY], ...] en el sistema de la máscara.
    Q_INVOKABLE void setMaskPoints(qint64 clipId, int index, const QVariantList& points);
    // Puntos de una máscara de forma libre con tangentes suaves (Catmull-Rom) o con esquinas.
    Q_INVOKABLE QVariantList smoothMaskPoints(const QVariantList& points, bool smooth) const;
    Q_INVOKABLE void setBlendMode(qint64 clipId, const QString& mode);
    // Mate de IA (recorte de fondo): invertir o quitar.
    Q_INVOKABLE void setMatteInvert(qint64 clipId, bool invert);
    Q_INVOKABLE void removeMatte(qint64 clipId);

    // --- Clips compuestos ---
    // Nombres de las secuencias abiertas, de la principal a la activa (para la ruta de navegación).
    Q_PROPERTY(QStringList sequencePath READ sequencePath NOTIFY timelineChanged)
    Q_PROPERTY(bool inCompound READ inCompound NOTIFY timelineChanged)
    QStringList sequencePath() const;
    bool inCompound() const { return !project().sequencePath.empty(); }
    Q_INVOKABLE void createCompound();              // con los clips seleccionados
    Q_INVOKABLE void openCompound(qint64 clipId);    // editar su secuencia
    Q_INVOKABLE void openSequenceLevel(int level);   // volver a un nivel de la ruta (0 = principal)
    Q_INVOKABLE void breakCompound(qint64 clipId);   // devolver su contenido a la línea de tiempo

    // --- Portapapeles e inserción ---
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void cutSelection();
    Q_INVOKABLE void paste();
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(bool insertMode READ insertMode WRITE setInsertMode NOTIFY insertModeChanged)
    bool canPaste() const { return !m_clipboard.empty(); }
    bool insertMode() const { return m_insertMode; }
    void setInsertMode(bool on);
    Q_INVOKABLE void endInteraction();
    Q_INVOKABLE void addTrack(const QString& kind);
    Q_INVOKABLE void removeTrack(qint64 trackId);
    Q_INVOKABLE void renameTrack(qint64 trackId, const QString& name);
    Q_INVOKABLE void moveTrack(qint64 trackId, bool up); // una fila hacia arriba o hacia abajo
    Q_INVOKABLE void setTrackFlag(qint64 trackId, const QString& flag, bool value);
    Q_INVOKABLE QVariantMap clipInfo(qint64 clipId) const;
    Q_INVOKABLE QVariantList snapPoints(const QVariantList& excludeClipIds) const;
    Q_INVOKABLE QString timecode(qint64 frame) const;

    // --- Multicámara ---
    // Vista del visor con todos los ángulos de los clips multicámara en cuadrícula.
    Q_PROPERTY(bool multicamView READ multicamView WRITE setMulticamView NOTIFY multicamViewChanged)
    bool multicamView() const { return m_multicamView; }
    void setMulticamView(bool on);
    // Crea un clip multicámara con los medios (sincronizados por su audio o alineados al inicio) al
    // final de la línea de tiempo. Se hace en segundo plano (`importing`).
    Q_INVOKABLE void createMulticam(const QVariantList& mediaIds, bool syncByAudio);
    // Clip multicámara visible en el fotograma (el de la pista de video más alta): {clipId, angle,
    // audioAngle, angles: [nombres], audioSources: [nombres]}; vacío si no hay.
    Q_INVOKABLE QVariantMap multicamAt(qint64 frame) const;
    // Corta en el cabezal al ángulo indicado del clip multicámara visible (también reproduciendo).
    Q_INVOKABLE bool switchAngle(int angle);
    Q_INVOKABLE void setMulticamAngle(qint64 clipId, int angle);
    Q_INVOKABLE void setMulticamAudio(qint64 clipId, int audioAngle); // −1 = el del ángulo que se ve

    // --- Proxies: copias ligeras de los medios pesados para la vista previa ---
    Q_PROPERTY(bool useProxies READ useProxies WRITE setUseProxies NOTIFY proxiesChanged)
    Q_PROPERTY(int proxyRevision READ proxyRevision NOTIFY proxiesChanged) // cambia con cada estado
    bool useProxies() const;
    void setUseProxies(bool on);
    int proxyRevision() const { return m_proxyRevision; }
    // "" (sin proxy), "ready" o el porcentaje mientras se crea ("37").
    Q_INVOKABLE QString proxyState(qint64 mediaId) const;
    Q_INVOKABLE void createProxy(qint64 mediaId);
    Q_INVOKABLE void removeProxy(qint64 mediaId);
    QString proxyFolder() const;

    // --- Biblioteca ---
public:
    // Favoritas («fx/<efecto>», «tr/<transición>», «anim/<animación>»); se guardan en los ajustes.
    Q_PROPERTY(QStringList favorites READ favorites NOTIFY favoritesChanged)
    QStringList favorites() const;
    Q_INVOKABLE void toggleFavorite(const QString& key);
    // Añade el efecto a los clips de video seleccionados (un solo paso de deshacer).
    Q_INVOKABLE bool addEffectToSelection(const QString& type);
    // Efecto soltado en la línea de tiempo: al clip de esa pista en `frame` (o a toda la selección,
    // si el clip forma parte de ella).
    Q_INVOKABLE bool dropEffect(const QString& type, qint64 trackId, qint64 frame);

    // --- Efectos propios (ProjectControllerEffects.cpp) ---public:
    // Catálogo: [{id, name, category}].
    Q_PROPERTY(QVariantList effectCatalog READ effectCatalog CONSTANT)
    QVariantList effectCatalog() const;
    // Efectos del clip con sus parámetros en el cabezal.
    Q_INVOKABLE QVariantList clipEffects(qint64 clipId) const;
    Q_INVOKABLE bool addClipEffect(qint64 clipId, const QString& type);
    Q_INVOKABLE void removeClipEffect(qint64 clipId, int index);
    Q_INVOKABLE void setClipEffectEnabled(qint64 clipId, int index, bool enabled);
    Q_INVOKABLE void moveClipEffect(qint64 clipId, int from, int to);
    // `value`: un número o, en los colores, su texto (#AARRGGBB).
    Q_INVOKABLE void setClipEffectParam(qint64 clipId, int index, const QString& key, const QVariant& value);
    Q_INVOKABLE void toggleClipEffectKeyframe(qint64 clipId, int index, const QString& key);
    Q_INVOKABLE void setClipEffectKeyInterpolation(qint64 clipId, int index, const QString& key, const QString& interp);
    Q_INVOKABLE void resetClipEffect(qint64 clipId, int index);

    // --- Animaciones de los clips (ProjectControllerEffects.cpp) ---
    // Catálogo: [{id, name, category, combo, timed, seconds}].
    Q_PROPERTY(QVariantList animationCatalog READ animationCatalog CONSTANT)
    QVariantList animationCatalog() const;
    // Los tres huecos del clip (0 entrada, 1 salida, 2 combinada): {type, name, known, timed, seconds}.
    Q_INVOKABLE QVariantList clipAnimations(qint64 clipId) const;
    // Pone la animación (o la quita, con `type` vacío) en los clips de video seleccionados.
    // Las animaciones comunes a los clips de video seleccionados, como clipAnimations(): `mixed`
    // indica que no coinciden y `any`, que alguno tiene.
    Q_INVOKABLE QVariantList selectionAnimations() const;
    Q_INVOKABLE bool setSelectionAnimation(int slot, const QString& type);
    // Duración de la animación de ese hueco en los seleccionados que la tienen.
    Q_INVOKABLE void setSelectionAnimationSeconds(int slot, double seconds);

    // --- Efectos OpenFX (ProjectControllerOfx.cpp) ---
    // Plugins instalados de cada papel (filtros, generadores, transiciones): {id, label, group, description}.
    Q_PROPERTY(QVariantList ofxPlugins READ ofxPlugins NOTIFY ofxPluginsChanged)
    Q_PROPERTY(QVariantList ofxGenerators READ ofxGenerators NOTIFY ofxPluginsChanged)
    Q_PROPERTY(QVariantList ofxTransitions READ ofxTransitions NOTIFY ofxPluginsChanged)
    QVariantList ofxPlugins() const;
    QVariantList ofxGenerators() const;
    QVariantList ofxTransitions() const;
    // Clip generado por un plugin (5 s) en la pista y el fotograma dados, o en el cabezal encima de
    // todo (como addTitle). Queda seleccionado.
    Q_INVOKABLE bool addGenerator(const QString& pluginId, qint64 trackId = -1, qint64 frame = -1);
    // Capa de ajuste de 5 s en el cabezal (o en `frame`): en la pista indicada, en la superior si
    // está libre o en una nueva. Queda seleccionada.
    Q_INVOKABLE bool addAdjustmentLayer(qint64 trackId = -1, qint64 frame = -1);
    // --- Formas, dibujo, stickers y pantalla dividida (ProjectControllerElements.cpp) ---
    // Formas incluidas: {id, name, category}.
    Q_PROPERTY(QVariantList shapeCatalog READ shapeCatalog CONSTANT)
    QVariantList shapeCatalog() const;
    // Stickers incluidos y los importados: {source, name, category, user}.
    Q_PROPERTY(QVariantList stickerCatalog READ stickerCatalog NOTIFY stickersChanged)
    QVariantList stickerCatalog() const;
    // Disposiciones de pantalla dividida: {id, name, category, cells}.
    Q_PROPERTY(QVariantList layoutCatalog READ layoutCatalog CONSTANT)
    QVariantList layoutCatalog() const;
    // Clips de 5 s en la pista y el fotograma dados, o en el cabezal encima de todo (como
    // addTitle). Quedan seleccionados.
    Q_INVOKABLE bool addShape(const QString& presetId, qint64 trackId = -1, qint64 frame = -1);
    Q_INVOKABLE bool addSticker(const QString& source, qint64 trackId = -1, qint64 frame = -1);
    // Forma dibujada en el visor: points [[x, y, inX, inY, outX, outY], ...] en fracciones del
    // lienzo. `freehand`: trazo a mano, que se simplifica y suaviza. look: {stroke, strokeWidth, fill}.
    Q_INVOKABLE bool addDrawing(const QVariantList& points, bool closed, bool freehand, const QVariantMap& look);
    // Cambian los campos presentes del estilo (los colores vacíos se quitan).
    Q_INVOKABLE void setShapeStyle(qint64 clipId, const QVariantMap& values);
    Q_INVOKABLE void setStickerStyle(qint64 clipId, const QVariantMap& values);
    // Puntos de un trazado, en el sistema de su caja.
    Q_INVOKABLE void setShapePoints(qint64 clipId, const QVariantList& points);
    // Añade un archivo Lottie a «Mis stickers» (false si no se puede leer).
    Q_INVOKABLE bool importSticker(const QUrl& file);
    Q_INVOKABLE void removeUserSticker(const QString& source);
    // Montaje al ritmo (edit::beatMontage) con los clips de video seleccionados y los marcadores
    // «Pulso» (o, si no hay, todos). montageInfo(): {beats, clips}.
    Q_INVOKABLE QVariantMap montageInfo() const;
    Q_INVOKABLE bool beatMontage(int beatsPerCut, bool repeat, bool muteClips);
    // Reiluminación del clip. values: {enabled, azimuth, elevation, intensity, relief, color}.
    Q_INVOKABLE void setRelightOptions(qint64 clipId, const QVariantMap& values);
    Q_INVOKABLE void removeRelight(qint64 clipId);
    // Clavado a un plano seguido (ver AiController::trackPlane): activarlo o quitarlo.
    Q_INVOKABLE void setPinEnabled(qint64 clipId, bool enabled);
    Q_INVOKABLE void removePin(qint64 clipId);
    // Caras pixeladas o retocadas del clip. values: {enabled, blocks, margin, smooth, shine}.
    Q_INVOKABLE void setFaceOptions(qint64 clipId, const QVariantMap& values);
    Q_INVOKABLE void setFaceHidden(qint64 clipId, int index, bool hidden); // `hidden`: si se tapa
    Q_INVOKABLE void removeFaceBlur(qint64 clipId);
    // Lleva el cabezal a donde se ve la cara.
    Q_INVOKABLE void showFace(qint64 clipId, int index);
    // Da a todos los títulos de la pista del clip su misma apariencia.
    Q_INVOKABLE void applyTitleStyleToTrack(qint64 clipId);
    // Coloca los clips de video seleccionados en la disposición; gap: fracción del alto del lienzo.
    Q_INVOKABLE bool applyLayout(const QString& layoutId, double gap = 0.0);
private:
    std::vector<movix::core::FramePos> beatFrames() const;
    int m_unanalyzedFaces = 0; // clips con caras pixeladas que usan un tramo sin analizar
    void checkFaceCoverage();
    // Proyectos guardados sin aplicar la orientación de los videos: corrige las medidas de esos
    // medios y devuelve sus nombres.
    static QStringList adoptOrientation(movix::core::LoadResult& result);
    // Avisa de lo que haya que revisar al abrir: medios que faltan y videos que ahora se giran.
    void reportLoad(const QStringList& reoriented);
    std::vector<movix::core::Id> selectedVideoClips() const;
public:

    // Mate de pista del clip (core::TrackMatte).
    Q_INVOKABLE void setTrackMatte(qint64 clipId, int matte);
    // Desenfoque de movimiento: ángulo de obturador en grados (0 = sin él).
    Q_INVOKABLE void setMotionBlur(qint64 clipId, double angle);
    Q_INVOKABLE void rescanOfx();
    Q_INVOKABLE void openOfxFolder();
    QString ofxFolder() const;
    // Efectos del clip con la definición de sus parámetros y su valor en el cabezal: {index, pluginId,
    // label, enabled, installed, params: [{name, label, hint, type, value, defaults, min, max, options,
    // animates, animated, keyHere, interp, hasPrev, hasNext}]}. `kind`: "effects" (los del clip),
    // "generator" (el del clip generador, index −1) o "transition" (la de entrada, index −2; sus
    // parámetros no se animan). Los demás métodos reciben ese mismo `index`.
    Q_INVOKABLE QVariantList ofxEffects(qint64 clipId, const QString& kind = QStringLiteral("effects")) const;
    Q_INVOKABLE void addOfxEffect(qint64 clipId, const QString& pluginId);
    Q_INVOKABLE void removeOfxEffect(qint64 clipId, int index);
    Q_INVOKABLE void setOfxEnabled(qint64 clipId, int index, bool enabled);
    Q_INVOKABLE void moveOfxEffect(qint64 clipId, int from, int to);
    Q_INVOKABLE void setOfxParam(qint64 clipId, int index, const QString& name, const QVariantList& value);
    // Keyframe del parámetro en el cabezal (añadir o quitar) y cómo se llega al siguiente.
    Q_INVOKABLE void toggleOfxKeyframe(qint64 clipId, int index, const QString& name);
    Q_INVOKABLE void setOfxKeyInterpolation(qint64 clipId, int index, const QString& name, const QString& interp);
    // Interfaz del plugin sobre el visor: la del efecto `index` del clip ({clipId, index}; vacío si
    // no se muestra ninguna). Mostrar la de otro efecto oculta la anterior; la misma, la quita.
    Q_PROPERTY(QVariantMap ofxOverlay READ ofxOverlay NOTIFY ofxOverlayChanged)
    QVariantMap ofxOverlay() const;
    Q_INVOKABLE void toggleOfxOverlay(qint64 clipId, int index);
    // Para la interfaz sobre el visor: el efecto (con su papel), el tamaño de la imagen que recibe
    // y el fotograma del clip en el cabezal.
    const movix::core::OfxEffect* ofxEffectAt(qint64 clipId, int index, movix::ofx::Role* role) const;
    QSize ofxImageSize(qint64 clipId) const;
    movix::core::FramePos ofxFrame(qint64 clipId, int index) const;

    // --- Selección ---
    Q_INVOKABLE void select(qint64 clipId, bool additive);
    Q_INVOKABLE void clearSelection();
    // Selección por recuadro: los clips que tocan [fromFrame, toFrame) en las filas firstRow..lastRow
    // de la línea de tiempo (las de video de arriba abajo y luego las de audio).
    Q_INVOKABLE void selectRange(qint64 fromFrame, qint64 toFrame, int firstRow, int lastRow, bool additive);
    // Varios clips a la vez: {count, video, audio, opacity, volume, scale, speed, enabled, reverse,
    // fadeIn, fadeOut, audioFadeIn, audioFadeOut} (los valores, del primero).
    Q_INVOKABLE QVariantMap selectionSummary() const;
    // Aplica a todos los seleccionados en un paso de deshacer: "opacity", "volume", "scale" (en el
    // cabezal, como keyframe si están animados), "speed", "enabled", "reverse" o los fundidos
    // ("fadeIn", "fadeOut", "audioFadeIn", "audioFadeOut", en segundos).
    Q_INVOKABLE void editSelection(const QString& what, const QVariant& value);
    Q_INVOKABLE void selectAll();
    // "video", "audio", "mixed" o "" según las pistas de los clips seleccionados.
    Q_INVOKABLE QString selectionKind() const;

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

signals:
    void mediaFilterChanged();
    void mediaTagsChanged();
    void projectOpened(); // otro proyecto (nuevo o abierto) sustituyó al que había; antes de fileChanged()
    void fileChanged();
    void historyChanged();
    void settingsChanged();
    void timelineChanged();
    void selectionChanged();
    void importingChanged();
    void sourceChanged();
    void errorOccurred(const QString& message);
    void notice(const QString& message);
    void recoveryAvailable(const QString& when, const QString& name);
    void recentProjectsChanged();
    void missingFilesChanged();
    void missingFilesFound(); // al abrir un proyecto al que le faltan archivos
    void clipboardChanged();
    void insertModeChanged();
    void linkedEditingChanged();
    void normalizingChanged();
    void analysisChanged();
    void multicamViewChanged();
    void templatesChanged();
    void favoritesChanged();
    void stickersChanged();
    void scriptsChanged();
    void ofxPluginsChanged();
    void ofxOverlayChanged();
    void keyCurveRequested(const QVariantMap& target);
    void proxiesChanged();

private:
    movix::core::FramePos playheadRel(const movix::core::Clip& c) const;
    bool apply(const QString& text, const std::function<bool(movix::core::Project&)>& edit, const QString& mergeKey = {});
    void refresh();
    void updateMediaTags();
    void resetTo(movix::core::Project project, const QUrl& url, const QStringList& missing = {});
    void autosave();
    static QString dataFolder(const QString& name);
    void rememberProject(const QString& path, bool keep = true); // false: lo quita de los recientes
    void updateMissing();
    void locate(const QStringList& paths, const QString& place, bool chosen);
    void finishImport();
    void finishAnalysis(movix::core::Id clipId, movix::core::Id mediaId, movix::TimeUs from, movix::TimeUs to, const QVariantMap& settings,
                        const std::shared_ptr<const movix::core::MotionTrack>& motion);
    void finishNormalization(const movix::core::Project& measuredOn, movix::core::Id clipId, double targetLufs,
                             const std::optional<movix::engine::ClipLoudness>& measured);

    bool m_normalizing = false;
    double m_analysisProgress = -1;
    std::shared_ptr<std::atomic<bool>> m_analysisCancel;
    movix::core::History m_history;
    std::shared_ptr<const movix::core::Project> m_snapshot;
    bool m_multicamView = false;
    // Proxies listos (ruta del original → proxy) y si se usan: lo consulta el hilo del reproductor.
    struct ProxyIndex {
        std::mutex mutex;
        bool enabled = true;
        std::map<std::string, std::string> ready;
    };
    std::shared_ptr<ProxyIndex> m_proxies = std::make_shared<ProxyIndex>();
    std::map<std::string, int> m_proxyBuilding; // ruta → porcentaje
    int m_proxyRevision = 0;
    void queueProxies(); // los que faltan de los medios pesados
    void startProxy(const movix::core::MediaItem& media);
    void runNextProxy();
    std::vector<movix::core::MediaItem> m_proxyQueue;
    bool m_proxyRunning = false;
    std::shared_ptr<std::atomic<bool>> m_proxyCancel = std::make_shared<std::atomic<bool>>(false);
    TemplateStore m_templates;
    // Título de la plantilla preset (propia o del usuario); nullopt si no existe.
    std::optional<TemplateStore::Title> titlePreset(int preset) const;
    // Coloca un clip generado con `place` en la pista dada o encima de todo y lo selecciona.
    bool addGraphic(const QString& text, qint64 trackId, qint64 frame, double seconds,
                    const std::function<movix::core::Id(movix::core::Project&, movix::core::Id, movix::core::FramePos,
                                                        movix::core::FramePos, movix::core::edit::PlaceMode)>& place);
    // Tamaño de cada sticker en su dibujo (para el recuadro del visor).
    mutable std::map<std::string, QSizeF> m_stickerSizes;
    QVariantList m_scripts;
    QUrl m_fileUrl;
    MediaListModel m_media;
    QStringList m_mediaTags;
    TrackListModel m_tracks;
    ClipListModel m_clips;
    QSet<movix::core::Id> m_selection;
    std::unique_ptr<movix::playback::TimelinePlayer> m_player;
    std::unique_ptr<movix::playback::TimelinePlayer> m_sourcePlayer;
    ExportController m_exporter;
    VoiceoverController m_voiceover{this};
    RecordController m_recording{this};
    QString m_sourceName;
    QTimer m_autosaveTimer;
    uint64_t m_autosavedRevision = 0;
    bool m_autosaveFailed = false;
    AutosaveStore m_autosaves{dataFolder(QStringLiteral("autosave"))};
    ProjectVersions m_versions{dataFolder(QStringLiteral("versiones"))};
    QSet<QString> m_missing;     // rutas que no se encontraron al abrir (deshacer puede volver a ellas)
    QVariantList m_missingFiles; // las que el proyecto usa ahora
    bool m_locating = false;
    std::shared_ptr<std::atomic<bool>> m_locateCancel = std::make_shared<std::atomic<bool>>(false);
    int m_importing = 0;
    std::vector<std::pair<int, movix::core::MediaItem>> m_imported; // (orden, medio)
    QStringList m_importErrors;
    int m_importOrder = 0;
    movix::core::edit::Clipboard m_clipboard;
    std::optional<movix::core::AnimatedGrade> m_colorClipboard;
    std::vector<movix::core::Id> editTargets() const; // la selección con sus vinculados
    bool m_linkedEditing = true;
    bool m_insertMode = false;
    qint64 m_overlayClip = 0; // 0: ninguna interfaz OpenFX sobre el visor
    int m_overlayIndex = 0;
};
