// Formas, dibujo, stickers animados y pantalla dividida.
#include "ProjectController.h"

#include "EffectNames.h"
#include "LibraryPreviews.h"

#include "core/Edits.h"
#include "core/Layouts.h"
#include "core/Shapes.h"
#include "render/GraphicsRenderer.h"

#include <QSettings>

#include <algorithm>
#include <cmath>

using namespace movix;
using namespace movix::core;
using movix::app::colorValue;

namespace {

const QString kUserStickers = QStringLiteral("biblioteca/stickers");
constexpr double kGraphicSeconds = 5.0;

std::vector<PathPoint> pathPoints(const QVariantList& list)
{
    std::vector<PathPoint> points;
    for (const QVariant& v : list) {
        const QVariantList a = v.toList();
        if (a.size() >= 2)
            points.push_back({a[0].toDouble(), a[1].toDouble(), a.value(2).toDouble(), a.value(3).toDouble(),
                              a.value(4).toDouble(), a.value(5).toDouble()});
    }
    return points;
}

} // namespace

// --- Catálogos ---

QVariantList ProjectController::shapeCatalog() const
{
    QVariantList list;
    for (const ShapePreset& p : shapePresets())
        list.append(QVariantMap{{"id", QString::fromStdString(p.id)},
                                {"name", QString::fromStdString(p.name)},
                                {"category", QString::fromStdString(p.category)},
                                {"preview", QStringLiteral("shape/") + QString::fromStdString(p.id)}});
    return list;
}

QVariantList ProjectController::stickerCatalog() const
{
    QVariantList list;
    auto add = [&](const QString& source, const QString& name, const QString& category, bool user) {
        list.append(QVariantMap{{"source", source},
                                {"name", name},
                                {"category", category},
                                {"user", user},
                                {"preview", QStringLiteral("sticker/") + app::stickerPreviewKey(source)}});
    };
    for (const BuiltinSticker& b : builtinStickers())
        add(QString::fromStdString(kBuiltinStickerPrefix + b.id), QString::fromStdString(b.name),
            QString::fromStdString(b.category), false);
    for (const QString& path : QSettings().value(kUserStickers).toStringList())
        add(path, QString::fromStdString(stickerName(path.toStdString())), tr("Mis stickers"), true);
    return list;
}

QVariantList ProjectController::layoutCatalog() const
{
    QVariantList list;
    for (const SplitLayout& l : splitLayouts())
        list.append(QVariantMap{{"id", QString::fromStdString(l.id)},
                                {"name", QString::fromStdString(l.name)},
                                {"category", QString::fromStdString(l.category)},
                                {"cells", int(l.cells.size())},
                                {"preview", QStringLiteral("layout/") + QString::fromStdString(l.id)}});
    return list;
}

bool ProjectController::importSticker(const QUrl& file)
{
    const QString path = file.toLocalFile();
    if (path.isEmpty() || !render::stickerInfo(path.toStdString())) {
        emit notice(tr("No es una animación Lottie (.json o .lot) que se pueda leer."));
        return false;
    }
    QStringList list = QSettings().value(kUserStickers).toStringList();
    if (!list.contains(path)) {
        list.append(path);
        QSettings().setValue(kUserStickers, list);
        emit stickersChanged();
    }
    return true;
}

void ProjectController::removeUserSticker(const QString& source)
{
    QStringList list = QSettings().value(kUserStickers).toStringList();
    if (list.removeAll(source) > 0) {
        QSettings().setValue(kUserStickers, list);
        emit stickersChanged();
    }
}

// --- Añadir ---

// Coloca un clip generado en la pista indicada o encima de todo y lo deja seleccionado.
bool ProjectController::addGraphic(const QString& text, qint64 trackId, qint64 frame, double seconds,
                                   const std::function<Id(Project&, Id, FramePos, FramePos, edit::PlaceMode)>& place)
{
    const auto& s = project().settings;
    const FramePos duration = std::max<FramePos>(1, s.framesIn(TimeUs(seconds * kUsPerSecond)));
    const FramePos at = frame >= 0 ? frame : m_player->positionFrame();
    Id clip = kNoId;
    const bool ok = apply(text, [&](Project& p) {
        Id target = trackId > 0 ? Id(trackId) : kNoId;
        // La superior si está libre en ese tramo; si no, una nueva (debajo de un video no se vería).
        if (target == kNoId) {
            const Track& top = p.videoTracks.back();
            const bool free = std::none_of(top.clips.begin(), top.clips.end(),
                                           [&](const Clip& c) { return c.start < at + duration && c.end() > at; });
            target = free && !top.locked ? top.id : edit::addTrack(p, TrackKind::Video);
        }
        clip = place(p, target, at, duration, m_insertMode ? edit::PlaceMode::Insert : edit::PlaceMode::Overwrite);
        return clip != kNoId;
    });
    if (ok) {
        m_selection = {clip};
        m_clips.sync(project(), m_selection);
        emit selectionChanged();
    }
    return ok;
}

bool ProjectController::addShape(const QString& presetId, qint64 trackId, qint64 frame)
{
    const ShapePreset* preset = findShapePreset(presetId.toStdString());
    if (!preset)
        return false;
    const auto& s = project().settings;
    const double aspect = double(s.width) / double(s.height);
    ShapeStyle style = preset->style;
    double x = preset->x;
    if (preset->fullWidth) {
        style.width = aspect;
    } else if (style.width > 0.9 * aspect) { // en un lienzo estrecho se reduce para que quepa
        const double k = 0.9 * aspect / style.width;
        style.width *= k;
        style.height *= k;
        x *= k;
    }
    return addGraphic(tr("Añadir forma"), trackId, frame, preset->seconds,
                      [&](Project& p, Id track, FramePos at, FramePos duration, edit::PlaceMode mode) {
                          const Id clip = edit::placeShape(p, track, at, duration, style, mode);
                          if (Clip* c = p.findClip(clip)) {
                              c->transform.x = x;
                              c->transform.y = preset->y;
                              c->transform.rotation = preset->rotation;
                              for (size_t i = 0; i < preset->animations.size(); ++i) {
                                  const TemplateAnimation& a = preset->animations[i];
                                  if (!a.type.empty())
                                      edit::setAnimation(p, clip, AnimationSlot(i), a.type,
                                                         a.seconds > 0 ? p.settings.framesIn(TimeUs(a.seconds * kUsPerSecond)) : 0);
                              }
                          }
                          return clip;
                      });
}

bool ProjectController::addSticker(const QString& source, qint64 trackId, qint64 frame)
{
    const std::string name = source.toStdString();
    if (!render::stickerInfo(name)) {
        emit notice(tr("No se puede leer el sticker «%1».").arg(QString::fromStdString(stickerName(name))));
        return false;
    }
    StickerStyle style;
    style.source = name;
    if (const BuiltinSticker* builtin = findBuiltinSticker(name))
        style.size = builtin->size;
    const auto& s = project().settings;
    const double aspect = double(s.width) / double(s.height);
    if (style.size < 1.0) // en un lienzo estrecho, que no se salga por los lados
        style.size = std::min(style.size, 0.9 * aspect);
    return addGraphic(tr("Añadir sticker"), trackId, frame, kGraphicSeconds,
                      [&](Project& p, Id track, FramePos at, FramePos duration, edit::PlaceMode mode) {
                          return edit::placeSticker(p, track, at, duration, style, mode);
                      });
}

bool ProjectController::addDrawing(const QVariantList& points, bool closed, bool freehand, const QVariantMap& look)
{
    const auto& s = project().settings;
    // Llegan en fracciones del lienzo.
    std::vector<PathPoint> path = pathPoints(points);
    for (PathPoint& p : path) {
        p.x *= s.width, p.inX *= s.width, p.outX *= s.width;
        p.y *= s.height, p.inY *= s.height, p.outY *= s.height;
    }
    if (freehand)
        path = smoothPath(simplifyStroke(path, 0.004 * s.height), closed);
    if (path.size() < 2)
        return false;
    closed = closed && path.size() >= 3;
    ShapeStyle style;
    style.fill = closed && !look["fill"].toString().isEmpty() ? colorValue(look["fill"], 0) : 0;
    style.stroke = colorValue(look["stroke"], 0xFFFFFFFF);
    style.strokeWidth = look.value("strokeWidth", 0.01).toDouble();
    if (style.fill == 0 && style.strokeWidth <= 0)
        style.strokeWidth = 0.01; // sin relleno ni contorno no se vería
    const DrawnShape drawn = shapeFromDrawing(path, closed, s.width, s.height, style);
    return addGraphic(tr("Dibujar forma"), -1, -1, kGraphicSeconds,
                      [&](Project& p, Id track, FramePos at, FramePos duration, edit::PlaceMode mode) {
                          const Id clip = edit::placeShape(p, track, at, duration, drawn.style, mode);
                          if (Clip* c = p.findClip(clip)) {
                              c->transform.x = drawn.x;
                              c->transform.y = drawn.y;
                          }
                          return clip;
                      });
}

// --- Editar ---

void ProjectController::setShapeStyle(qint64 clipId, const QVariantMap& v)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->shape)
        return;
    ShapeStyle s = *c->shape;
    if (v.contains("kind")) {
        const ShapeKind kind = ShapeKind(std::clamp(v["kind"].toInt(), 0, kShapeKindCount - 1));
        if (kind == ShapeKind::Path)
            s = toPathShape(s); // conserva el contorno que se veía
        else
            s.kind = kind;
    }
    auto number = [&](const char* key, double& value) {
        if (v.contains(QLatin1String(key)))
            value = v[QLatin1String(key)].toDouble();
    };
    // Un color vacío lo quita.
    auto color = [&](const char* key, std::uint32_t& value) {
        if (v.contains(QLatin1String(key)))
            value = v[QLatin1String(key)].toString().isEmpty() ? 0 : colorValue(v[QLatin1String(key)], value);
    };
    number("width", s.width);
    number("height", s.height);
    color("fill", s.fill);
    color("fill2", s.fill2);
    number("gradientAngle", s.gradientAngle);
    color("stroke", s.stroke);
    number("strokeWidth", s.strokeWidth);
    number("dash", s.dash);
    number("radius", s.radius);
    if (v.contains("sides"))
        s.sides = v["sides"].toInt();
    number("inner", s.inner);
    if (v.contains("shadow"))
        s.shadow = v["shadow"].toBool();
    number("glow", s.glow);
    color("glowColor", s.glowColor);
    number("drawSeconds", s.drawSeconds);
    if (v.contains("closed"))
        s.closed = v["closed"].toBool();
    apply(tr("Editar forma"), [&](Project& p) { return edit::setShapeStyle(p, Id(clipId), s); },
          QStringLiteral("shape:%1:%2").arg(clipId).arg(v.keys().join(QLatin1Char(','))));
}

void ProjectController::setShapePoints(qint64 clipId, const QVariantList& points)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->shape || c->shape->kind != ShapeKind::Path)
        return;
    ShapeStyle s = *c->shape;
    s.points = pathPoints(points);
    if (s.points.size() < 2)
        return;
    apply(tr("Puntos del trazado"), [&](Project& p) { return edit::setShapeStyle(p, Id(clipId), s); },
          QStringLiteral("shapepts:%1").arg(clipId));
}

void ProjectController::setStickerStyle(qint64 clipId, const QVariantMap& v)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->sticker)
        return;
    StickerStyle s = *c->sticker;
    if (v.contains("size"))
        s.size = v["size"].toDouble();
    if (v.contains("speed"))
        s.speed = v["speed"].toDouble();
    if (v.contains("loop"))
        s.loop = v["loop"].toBool();
    apply(tr("Editar sticker"), [&](Project& p) { return edit::setStickerStyle(p, Id(clipId), s); },
          QStringLiteral("sticker:%1:%2").arg(clipId).arg(v.keys().join(QLatin1Char(','))));
}

// --- Caras pixeladas ---

// Avisa cuando un cambio deja un tramo sin analizar: ahí las caras se verían.
void ProjectController::checkFaceCoverage()
{
    int count = 0;
    auto look = [&](const std::vector<Track>& tracks) {
        for (const Track& t : tracks)
            for (const Clip& c : t.clips)
                count += c.faces && c.faces->enabled && facesNeedAnalysis(project(), t, c);
    };
    look(project().videoTracks);
    for (const Sequence& seq : project().sequences)
        look(seq.videoTracks);
    if (count > m_unanalyzedFaces)
        emit notice(tr("Atención: un clip con caras pixeladas usa ahora un tramo sin analizar y ahí se verían. "
                       "Vuelve a usar «IA → Imagen → Pixelar caras»."));
    m_unanalyzedFaces = count;
}

void ProjectController::setFaceOptions(qint64 clipId, const QVariantMap& v)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->faces)
        return;
    FaceBlur f = *c->faces;
    if (v.contains("enabled"))
        f.enabled = v["enabled"].toBool();
    if (v.contains("blocks"))
        f.blocks = v["blocks"].toInt();
    if (v.contains("margin"))
        f.margin = v["margin"].toDouble();
    if (v.contains("smooth"))
        f.smooth = v["smooth"].toDouble();
    if (v.contains("shine"))
        f.shine = v["shine"].toDouble();
    apply(f.mode == FaceMode::Retouch ? tr("Retoque de caras") : tr("Pixelado de caras"), [&](Project& p) { return edit::setFaceBlur(p, Id(clipId), f); },
          QStringLiteral("faces:%1:%2").arg(clipId).arg(v.keys().join(QLatin1Char(','))));
}

void ProjectController::setFaceHidden(qint64 clipId, int index, bool hidden)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->faces)
        return;
    FaceBlur f = *c->faces;
    std::erase(f.excluded, index);
    if (!hidden)
        f.excluded.push_back(index);
    apply(hidden ? tr("Pixelar una cara") : tr("Dejar visible una cara"),
          [&](Project& p) { return edit::setFaceBlur(p, Id(clipId), f); });
}

void ProjectController::setRelightOptions(qint64 clipId, const QVariantMap& v)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || c->relight.path.empty())
        return;
    Relight r = c->relight;
    if (v.contains("enabled"))
        r.enabled = v["enabled"].toBool();
    if (v.contains("azimuth"))
        r.azimuth = std::fmod(std::fmod(v["azimuth"].toDouble(), 360.0) + 360.0, 360.0);
    if (v.contains("elevation"))
        r.elevation = v["elevation"].toDouble();
    if (v.contains("intensity"))
        r.intensity = v["intensity"].toDouble();
    if (v.contains("relief"))
        r.relief = v["relief"].toDouble();
    if (v.contains("color"))
        r.color = colorValue(v["color"], r.color);
    apply(tr("Reiluminar"), [&](Project& p) { return edit::setRelight(p, Id(clipId), r); },
          QStringLiteral("relight:%1:%2").arg(clipId).arg(v.keys().join(QLatin1Char(','))));
}

void ProjectController::removeRelight(qint64 clipId)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    Relight r = c->relight;
    r.path.clear();
    r.start = 0;
    apply(tr("Quitar la reiluminación"), [&](Project& p) { return edit::setRelight(p, Id(clipId), r); });
}

void ProjectController::setPinEnabled(qint64 clipId, bool enabled)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    PlanarPin pin = c->pin;
    pin.enabled = enabled;
    apply(enabled ? tr("Clavar al plano") : tr("Soltar del plano"), [&](Project& p) { return edit::setPlanarPin(p, Id(clipId), pin); });
}

void ProjectController::removePin(qint64 clipId)
{
    apply(tr("Quitar el seguimiento de plano"), [&](Project& p) { return edit::setPlanarPin(p, Id(clipId), PlanarPin{}); });
}

void ProjectController::removeFaceBlur(qint64 clipId)
{
    apply(tr("Quitar el pixelado de caras"), [&](Project& p) { return edit::setFaceBlur(p, Id(clipId), std::nullopt); });
}

void ProjectController::showFace(qint64 clipId, int index)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c || !c->faces || !c->faces->data || index < 0 || index >= int(c->faces->data->tracks.size()))
        return;
    const auto& keys = c->faces->data->tracks[size_t(index)].keys;
    if (keys.empty())
        return;
    // El fotograma del clip cuyo instante del medio cae más cerca del centro del recorrido (vale
    // también con velocidad variable o al revés).
    const TimeUs wanted = keys[keys.size() / 2].time;
    FramePos best = c->start;
    TimeUs distance = INT64_MAX;
    for (FramePos f = c->start; f < c->end(); ++f) {
        const TimeUs d = std::llabs(sourceTimeAt(project().settings, *c, f) - wanted);
        if (d < distance)
            distance = d, best = f;
    }
    m_player->pause();
    m_player->seekFrame(best);
}

// --- Montaje al ritmo ---

std::vector<FramePos> ProjectController::beatFrames() const
{
    std::vector<FramePos> beats, all;
    const std::string label = tr("Pulso").toStdString();
    for (const Marker& m : project().markers) {
        all.push_back(m.frame);
        if (m.label == label)
            beats.push_back(m.frame);
    }
    return beats.size() >= 2 ? beats : all;
}

std::vector<Id> ProjectController::selectedVideoClips() const
{
    std::vector<Id> ids;
    for (const Id id : m_selection) {
        const Track* t = project().trackOfClip(id);
        const Clip* c = project().findClip(id);
        if (t && c && t->kind == TrackKind::Video && !t->locked && !c->adjustment)
            ids.push_back(id);
    }
    return ids;
}

QVariantMap ProjectController::montageInfo() const
{
    return {{"beats", int(beatFrames().size())}, {"clips", int(selectedVideoClips().size())}};
}

bool ProjectController::beatMontage(int beatsPerCut, bool repeat, bool muteClips)
{
    const std::vector<FramePos> beats = beatFrames();
    const std::vector<Id> clips = selectedVideoClips();
    if (beats.size() < 2) {
        emit notice(tr("Marca primero los pulsos de la música (IA → Montaje → Marcar los pulsos)."));
        return false;
    }
    if (clips.empty()) {
        emit notice(tr("Selecciona los clips de video que quieres montar."));
        return false;
    }
    int placed = 0;
    const bool ok = apply(tr("Montaje al ritmo"), [&](Project& p) {
        edit::MontageOptions options;
        options.beatsPerCut = beatsPerCut;
        options.repeat = repeat;
        options.muteClips = muteClips;
        placed = edit::beatMontage(p, clips, beats, options);
        return placed > 0;
    });
    if (ok) {
        clearSelection();
        emit notice(tr("Montaje al ritmo: %n tramos.", nullptr, placed));
    }
    return ok;
}

void ProjectController::applyTitleStyleToTrack(qint64 clipId)
{
    const Clip* c = project().findClip(Id(clipId));
    const Track* t = project().trackOfClip(Id(clipId));
    if (!c || !c->title || !t)
        return;
    const TitleStyle style = *c->title;
    const Id track = t->id;
    int changed = 0;
    apply(tr("Apariencia para toda la pista"), [&](Project& p) { return (changed = edit::applySubtitleStyle(p, track, style)) > 0; });
    emit notice(changed > 0 ? tr("Apariencia aplicada a %n títulos.", nullptr, changed)
                            : tr("Los demás títulos de la pista ya tienen esa apariencia."));
}

// --- Pantalla dividida ---

bool ProjectController::applyLayout(const QString& layoutId, double gap)
{
    const SplitLayout* layout = findSplitLayout(layoutId.toStdString());
    if (!layout)
        return false;
    int videos = 0;
    for (const Id id : m_selection) {
        const Track* t = project().trackOfClip(id);
        const Clip* c = project().findClip(id);
        videos += t && c && t->kind == TrackKind::Video && !t->locked && !c->adjustment;
    }
    if (videos == 0) {
        emit notice(tr("Selecciona los clips de video que irán en la pantalla dividida."));
        return false;
    }
    const std::vector<Id> ids(m_selection.begin(), m_selection.end());
    const bool ok = apply(tr("Pantalla dividida: %1").arg(QString::fromStdString(layout->name)),
                          [&](Project& p) { return edit::applyLayout(p, ids, *layout, gap) > 0; });
    const int cells = int(layout->cells.size());
    if (videos < cells)
        emit notice(tr("«%1» tiene %2 huecos: selecciona más clips para llenarlos.")
                        .arg(QString::fromStdString(layout->name))
                        .arg(cells));
    else if (videos > cells)
        emit notice(tr("«%1» tiene %2 huecos: los clips que sobran no cambiaron.")
                        .arg(QString::fromStdString(layout->name))
                        .arg(cells));
    return ok;
}
