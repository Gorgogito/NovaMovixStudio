#include "core/Timeline.h"

#include "core/Animations.h"
#include "core/Edits.h"
#include "core/Subtitles.h"
#include "core/Transitions.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

namespace movix::core {

namespace {

// Factor de un fundido de entrada/salida en el fotograma `rel` de un clip de `duration`.
double fadeFactor(FramePos fadeIn, FramePos fadeOut, FramePos rel, FramePos duration)
{
    double f = 1.0;
    if (fadeIn > 0)
        f *= std::clamp(double(rel) / double(fadeIn), 0.0, 1.0);
    if (fadeOut > 0)
        f *= std::clamp(double(duration - 1 - rel) / double(fadeOut), 0.0, 1.0);
    return f;
}

// Clave de la aparición de un clip dentro de la de su compuesto (0 = línea de tiempo activa).
std::uint64_t instanceKey(std::uint64_t outer, Id clip)
{
    if (outer == 0)
        return clip;
    std::uint64_t h = outer * 0x9E3779B97F4A7C15ull ^ (clip + 0x632BE59BD9B4E019ull);
    h ^= h >> 31;
    return h | (1ull << 63); // nunca coincide con un id de la línea de tiempo activa
}

std::vector<VideoLayer> layersOf(const Project& p, std::span<const Track> tracks, FramePos frame, std::uint64_t outer, int depth);
void applyTextAnimation(const ProjectSettings& s, const TitleStyle& style, double rel, FramePos duration, VideoLayer& l);

bool contributesVideo(const Project& p, const Clip& c)
{
    if (!c.enabled)
        return false;
    if (c.isGenerated())
        return true;
    const MediaItem* m = p.findMedia(c.mediaId);
    return m && m->hasVideo;
}

// Animaciones del clip en el instante `rel` (en fotogramas; entre dos, para el desenfoque de
// movimiento). `enter` y `leave`: se aplican la de entrada y la de salida (no, si en ese borde manda
// una transición).
void applyAnimations(const ProjectSettings& s, const Clip& c, double rel, bool enter, bool leave, VideoLayer& l)
{
    const size_t effectsBefore = l.effects.size();
    // Frames de la entrada y la salida: como mucho el clip; si entre las dos no caben, se reparten.
    auto edge = [&](AnimationSlot slot, bool use) -> FramePos {
        const ClipAnimation& a = c.animation(slot);
        const AnimationDef* def = use && a.active() ? findAnimation(a.type) : nullptr;
        return def && !def->combo ? std::min(a.frames, c.duration) : 0;
    };
    FramePos in = edge(AnimationSlot::In, enter), out = edge(AnimationSlot::Out, leave);
    if (in + out > c.duration && in > 0 && out > 0) {
        in = std::clamp<FramePos>(c.duration * in / (in + out), 1, std::max<FramePos>(1, c.duration - 1));
        out = c.duration - in;
    }
    // El primer fotograma ya algo visible y el último aún algo visible.
    if (in > 0 && rel < double(in))
        applyPose(animationPose(*findAnimation(c.animation(AnimationSlot::In).type), std::min(1.0, (rel + 1.0) / double(in)), false),
                  l);
    if (out > 0 && double(c.duration) - rel <= double(out))
        applyPose(animationPose(*findAnimation(c.animation(AnimationSlot::Out).type),
                                std::min(1.0, 1.0 - (double(c.duration) - rel) / double(out)), true),
                  l);
    const ClipAnimation& combo = c.animation(AnimationSlot::Combo);
    if (const AnimationDef* def = combo.active() ? findAnimation(combo.type) : nullptr; def && def->combo) {
        const double phase = def->timed() ? rel / double(combo.frames) : rel / double(std::max<FramePos>(1, c.duration - 1));
        applyPose(comboPose(*def, phase), l);
    }
    if (l.effects.size() > effectsBefore)
        l.effectTime = toSeconds(s.frameToTime(FramePos(std::floor(rel))));
}

constexpr int kMotionSteps = 8; // tramos en que se reparte la apertura del obturador

// Lo que se mueve la capa mientras el obturador está abierto (desde el fotograma `rel`), por sus
// keyframes y animaciones. Vacío si no se mueve.
std::vector<LayerTransform> motionSamples(const ProjectSettings& s, const Clip& c, FramePos rel, bool extended, bool enter,
                                          bool leave)
{
    const double open = std::clamp(c.motionBlur / kMaxMotionBlur, 0.0, 1.0);
    std::vector<LayerTransform> steps;
    steps.reserve(kMotionSteps + 1);
    for (int i = 0; i <= kMotionSteps; ++i) {
        // Siempre antes del fotograma siguiente: un salto (interpolación «Mantener») no deja estela.
        const double at = double(rel) + std::min(open * i / kMotionSteps, 1.0 - 1e-6);
        const Transform& t = c.transform;
        VideoLayer l;
        l.transform = {t.x.atTime(at),       t.y.atTime(at),       std::max(0.0, t.scale.atTime(at)), t.rotation.atTime(at),
                       t.anchorX.atTime(at), t.anchorY.atTime(at), t.flipX,                          t.flipY};
        if (c.title && !extended)
            applyTextAnimation(s, *c.title, at, c.duration, l);
        applyAnimations(s, c, at, enter, leave, l);
        steps.push_back(l.transform);
    }
    if (std::all_of(steps.begin(), steps.end(), [&](const LayerTransform& t) { return t == steps.front(); }))
        steps.clear();
    return steps;
}

// Capa de un clip en el fotograma `f`. `extended`: el clip se usa fuera de sus bordes (pierna
// de una transición), sin fundidos. `enter` y `leave`: ver applyAnimations.
VideoLayer makeLayer(const Project& p, const Clip& c, int trackIndex, FramePos f, bool extended, bool enter, bool leave,
                     std::uint64_t outer, int depth)
{
    VideoLayer l;
    l.clipId = c.id;
    l.instance = instanceKey(outer, c.id);
    l.trackIndex = trackIndex;
    if (c.adjustment) {
        l.adjustment = true;
    } else if (c.title) {
        l.title = &*c.title;
        if (c.title->wordEffect != WordEffect::None)
            l.titleWord = activeWord(*c.title, toSeconds(p.settings.frameToTime(std::max<FramePos>(0, f - c.start))),
                                     toSeconds(p.settings.frameToTime(c.duration)));
    } else if (c.generator) {
        l.generator = &*c.generator;
    } else if (c.shape) {
        l.shape = &*c.shape;
        // El trazo se dibuja al empezar (dentro de una transición se ve ya entero).
        if (c.shape->drawSeconds > 0 && !extended) {
            const FramePos frames = std::clamp<FramePos>(p.settings.framesIn(TimeUs(c.shape->drawSeconds * kUsPerSecond)), 1,
                                                         std::max<FramePos>(1, c.duration));
            l.shapeProgress = std::clamp(double(f - c.start + 1) / double(frames), 0.0, 1.0);
        }
    } else if (c.sticker) {
        l.sticker = &*c.sticker;
        // sourceIn avanza al dividir el clip: la segunda parte sigue por donde iba.
        l.stickerSeconds = toSeconds(c.sourceIn + p.settings.frameToTime(std::max<FramePos>(0, f - c.start))) * c.sticker->speed;
    } else if (c.isCompound()) {
        l.compound = true;
        const FramePos nestedFrame = p.settings.timeToFrame(std::max<TimeUs>(0, sourceTimeAt(p.settings, c, f)));
        const auto* tracks = p.videoTracksOf(c.sequenceId);
        if (!tracks || depth >= kMaxNesting) {
        } else if (!c.isMulticam()) {
            l.nested = layersOf(p, *tracks, nestedFrame, l.instance, depth + 1);
        } else if (p.multicamGrid) {
            // Todos los ángulos, cada uno reducido a su celda (de izquierda a derecha y de arriba abajo).
            const int angles = int(tracks->size());
            const MulticamGrid grid = multicamGridFor(angles);
            for (int a = 0; a < angles; ++a) {
                VideoLayer cell;
                cell.clipId = c.id;
                cell.instance = instanceKey(l.instance, Id(a) + 1);
                cell.trackIndex = a;
                cell.compound = true;
                const auto rect = grid.cell(a);
                cell.transform = {rect.x + rect.width / 2 - 0.5, rect.y + rect.height / 2 - 0.5, grid.scale(), 0.0};
                cell.nested = layersOf(p, std::span(&(*tracks)[size_t(a)], 1), nestedFrame, cell.instance, depth + 1);
                l.nested.push_back(std::move(cell));
            }
        } else if (c.angle < int(tracks->size())) {
            l.nested = layersOf(p, std::span(&(*tracks)[size_t(c.angle)], 1), nestedFrame, l.instance, depth + 1);
        }
    } else {
        l.media = p.findMedia(c.mediaId);
        l.mediaId = c.mediaId;
        l.sourceTime = l.media && l.media->isStill ? 0 : std::max<TimeUs>(0, sourceTimeAt(p.settings, c, f));
    }
    const FramePos rel = f - c.start;
    double aspect = double(p.settings.width) / double(p.settings.height);
    if (l.media && l.media->width > 0 && l.media->height > 0)
        aspect = double(l.media->width) / double(l.media->height);
    // Una capa de ajuste ocupa siempre todo el cuadro: ni transformación, ni recorte, ni croma.
    if (!c.adjustment)
        l.transform = layerTransformAt(c, rel, l.sourceTime, aspect);
    l.denoise = c.fix.denoise;
    l.lens = c.fix.lens;
    if (c.fix.deflicker > 0)
        l.gain = fixAt(c.fix, l.sourceTime, aspect).gain;
    l.opacity = std::clamp(c.transform.opacity.at(rel), 0.0, 1.0);
    const Transform& tr = c.transform;
    if (!c.adjustment)
        l.crop = {std::clamp(tr.cropLeft.at(rel), 0.0, 1.0), std::clamp(tr.cropTop.at(rel), 0.0, 1.0),
                  1.0 - std::clamp(tr.cropRight.at(rel), 0.0, 1.0), 1.0 - std::clamp(tr.cropBottom.at(rel), 0.0, 1.0)};
    if (!c.color.isIdentity()) {
        const AnimatedGrade::Sample g = c.color.at(rel);
        l.grade = g.from;
        l.gradeTo = g.to;
        l.gradeMix = g.t;
    }
    if (!c.adjustment)
        l.chromaKey = c.chromaKey;
    for (const Mask& m : c.masks) {
        if (!m.active())
            continue;
        LayerMask lm{m.shape, m.invert, m.x.at(rel), m.y.at(rel), std::max(0.0, m.width.at(rel)), std::max(0.0, m.height.at(rel)),
                     m.rotation.at(rel), std::max(0.0, m.feather.at(rel)), m.mode, {}};
        if (m.shape == MaskShape::Path)
            lm.points = m.pathAt(rel);
        l.masks.push_back(std::move(lm));
    }
    if (c.matte.active() && !c.isGenerated())
        l.matte = &c.matte;
    if (c.faces && c.faces->enabled && l.media) {
        l.faceBlur = true;
        l.faces = facesAt(*c.faces, l.sourceTime);
        l.faceBlocks = c.faces->blocks;
        l.faceMode = c.faces->mode;
        l.faceSmooth = c.faces->smooth;
        l.faceShine = c.faces->shine;
        l.faceSkin = c.faces->skinPath;
        l.faceSkinStart = c.faces->skinStart;
    }
    if (c.relight.active() && l.media)
        l.relight = &c.relight;
    if (c.pin.active() && !c.adjustment) {
        l.pinned = true;
        l.pin = c.pin.at(rel);
    }
    if (!c.ofx.empty() && !c.adjustment)
        l.ofx = &c.ofx;
    l.clipFrame = rel;
    if (!c.effects.empty()) {
        l.effects = effectsAt(c.effects, rel);
        l.effectTime = toSeconds(p.settings.frameToTime(rel));
    }
    l.blend = c.blend;
    if (!extended)
        l.opacity *= fadeFactor(c.fadeIn, c.fadeOut, rel, c.duration);
    if (c.title && !extended)
        applyTextAnimation(p.settings, *c.title, rel, c.duration, l);
    if (!c.adjustment) {
        applyAnimations(p.settings, c, double(rel), enter, leave, l);
        if (c.motionBlur > 0.0)
            l.motion = motionSamples(p.settings, c, rel, extended, enter, leave);
    }
    return l;
}

// Caracteres (puntos de código) de un texto UTF-8.
int codePoints(const std::string& s)
{
    return int(std::count_if(s.begin(), s.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; }));
}

// Animaciones de entrada y salida de un título en el fotograma `rel` del clip.
void applyTextAnimation(const ProjectSettings& s, const TitleStyle& style, double rel, FramePos duration, VideoLayer& l)
{
    const FramePos frames = std::clamp<FramePos>(s.framesIn(TimeUs(style.animSeconds * kUsPerSecond)), 1, std::max<FramePos>(1, duration / 2));
    auto apply = [&](TextAnimation anim, double t) { // t: 0 = oculto, 1 = en su sitio
        if (anim == TextAnimation::None || t >= 1.0)
            return;
        const double e = 1.0 - std::pow(1.0 - std::clamp(t, 0.0, 1.0), 3.0); // desaceleración
        const double shift = 0.15 * (1.0 - e);
        switch (anim) {
        case TextAnimation::Fade: l.opacity *= e; break;
        case TextAnimation::SlideUp: l.transform.y += shift, l.opacity *= e; break;
        case TextAnimation::SlideDown: l.transform.y -= shift, l.opacity *= e; break;
        case TextAnimation::SlideLeft: l.transform.x += shift, l.opacity *= e; break;
        case TextAnimation::SlideRight: l.transform.x -= shift, l.opacity *= e; break;
        case TextAnimation::Zoom: l.transform.scale *= 0.6 + 0.4 * e, l.opacity *= e; break;
        case TextAnimation::Typewriter: {
            const int total = codePoints(style.text);
            const int shown = int(std::floor(double(total) * std::clamp(t, 0.0, 1.0)));
            l.titleChars = l.titleChars < 0 ? shown : std::min(l.titleChars, shown);
            break;
        }
        case TextAnimation::None: break;
        }
    };
    // Con el fotograma 0 ya algo visible y el último aún algo visible.
    apply(style.animIn, (rel + 1.0) / double(frames));
    apply(style.animOut, (double(duration) - rel) / double(frames));
}

} // namespace

void applyPose(const AnimationPose& pose, VideoLayer& l)
{
    l.transform.x += pose.x;
    l.transform.y += pose.y;
    l.transform.scale *= pose.scale;
    l.transform.rotation += pose.rotation;
    l.opacity *= std::clamp(pose.opacity, 0.0, 1.0);
    // La cortina actúa sobre la parte que el recorte del clip deja ver.
    const CropRect crop = l.crop;
    const double w = std::max(0.0, crop.right - crop.left), h = std::max(0.0, crop.bottom - crop.top);
    if (pose.left > 0.0 || pose.right < 1.0) {
        l.crop.left = crop.left + pose.left * w;
        l.crop.right = crop.left + pose.right * w;
    }
    if (pose.top > 0.0 || pose.bottom < 1.0) {
        l.crop.top = crop.top + pose.top * h;
        l.crop.bottom = crop.top + pose.bottom * h;
    }
    l.effects.insert(l.effects.end(), pose.effects.begin(), pose.effects.end());
}

// Aplica el efecto de transición con progreso t ∈ (0, 1) a la capa saliente (a) y la entrante (b).
// Devuelve qué capas deben dibujarse.
void applyTransition(TransitionType type, double t, VideoLayer& a, VideoLayer& b, bool& drawA, bool& drawB)
{
    drawA = drawB = true;
    switch (type) {
    case TransitionType::Dissolve:
        b.opacity *= t;
        break;
    case TransitionType::DipToBlack:
        if (t < 0.5) {
            a.opacity *= 1.0 - 2.0 * t;
            drawB = false;
        } else {
            b.opacity *= 2.0 * t - 1.0;
            drawA = false;
        }
        break;
    case TransitionType::WipeLeft: // la entrante aparece desde la derecha
        b.crop.left = std::max(b.crop.left, 1.0 - t);
        break;
    case TransitionType::WipeRight:
        b.crop.right = std::min(b.crop.right, t);
        break;
    case TransitionType::PushLeft:
        a.transform.x -= t;
        b.transform.x += 1.0 - t;
        break;
    case TransitionType::PushRight:
        a.transform.x += t;
        b.transform.x -= 1.0 - t;
        break;
    case TransitionType::SlideLeft:
        b.transform.x += 1.0 - t;
        break;
    case TransitionType::None:
        drawA = false;
        break;
    case TransitionType::Ofx: // las mezclan el plugin o el compositor
    case TransitionType::Shader:
        break;
    }
}

MulticamGrid multicamGridFor(int angles)
{
    MulticamGrid g;
    g.cols = std::max(1, int(std::ceil(std::sqrt(double(std::max(1, angles))))));
    g.rows = std::max(1, (std::max(1, angles) + g.cols - 1) / g.cols);
    return g;
}

MulticamGrid::Rect MulticamGrid::cell(int angle) const
{
    const double w = 1.0 / cols, h = 1.0 / rows;
    return {double(angle % cols) * w, double(angle / cols) * h, w, h};
}

MulticamGrid::Rect MulticamGrid::image(int angle) const
{
    const Rect c = cell(angle);
    const double s = scale();
    return {c.x + (c.width - s) / 2, c.y + (c.height - s) / 2, s, s};
}

int MulticamGrid::angleAt(double x, double y, int angles) const
{
    for (int a = 0; a < angles; ++a) {
        const Rect r = image(a);
        if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height)
            return a;
    }
    return -1;
}

LayerTransform layerTransformAt(const Clip& c, FramePos rel, TimeUs sourceTime, double aspect)
{
    const Transform& t = c.transform;
    LayerTransform out{t.x.at(rel), t.y.at(rel), std::max(0.0, t.scale.at(rel)), t.rotation.at(rel),
                       t.anchorX.at(rel), t.anchorY.at(rel), t.flipX, t.flipY};
    if (c.fix.stabilize > 0) {
        const FixAt fix = fixAt(c.fix, sourceTime, aspect);
        out.stabX = fix.x;
        out.stabY = fix.y;
        out.stabRotation = fix.angle * 180.0 / std::numbers::pi;
        out.stabZoom = fix.zoom;
    }
    return out;
}

LayerPlacement placeLayer(const LayerTransform& t, double canvasWidth, double canvasHeight, double fitWidth, double fitHeight)
{
    // El punto de anclaje queda donde estaría sin escala ni giro; el centro se mueve alrededor de él.
    const double ax = (t.anchorX - 0.5) * fitWidth, ay = (t.anchorY - 0.5) * fitHeight;
    const double r = t.rotation * std::numbers::pi / 180.0, c = std::cos(r), s = std::sin(r);
    LayerPlacement p;
    p.centerX = canvasWidth * (0.5 + t.x) + ax - t.scale * (c * ax - s * ay);
    p.centerY = canvasHeight * (0.5 + t.y) + ay - t.scale * (s * ax + c * ay);
    p.halfWidth = fitWidth / 2 * t.scale;
    p.halfHeight = fitHeight / 2 * t.scale;
    // La estabilización mueve la imagen dentro de la capa (reflejada, si la capa lo está).
    const double ox = (t.flipX ? -1.0 : 1.0) * t.stabX * 2 * p.halfWidth * t.stabZoom;
    const double oy = (t.flipY ? -1.0 : 1.0) * t.stabY * 2 * p.halfHeight * t.stabZoom;
    p.centerX += c * ox - s * oy;
    p.centerY += s * ox + c * oy;
    p.halfWidth *= t.stabZoom;
    p.halfHeight *= t.stabZoom;
    p.rotation = t.rotation + (t.flipX != t.flipY ? -t.stabRotation : t.stabRotation);
    return p;
}

TransitionSpan transitionSpan(const TransitionIn& t)
{
    if (!t.active())
        return {};
    return {t.duration / 2, t.duration - t.duration / 2};
}

FramePos transitionStart(const Clip& c)
{
    return c.start - transitionSpan(c.transitionIn).before;
}

std::pair<TimeUs, TimeUs> shownSourceRange(const ProjectSettings& s, const Track& t, const Clip& c, TimeUs mediaDuration)
{
    FramePos first = c.start, last = c.end();
    for (size_t i = 0; i < t.clips.size(); ++i) {
        if (t.clips[i].id != c.id)
            continue;
        if (c.transitionIn.active() && i > 0 && t.clips[i - 1].end() == c.start)
            first -= transitionSpan(c.transitionIn).before;
        if (i + 1 < t.clips.size() && t.clips[i + 1].transitionIn.active() && t.clips[i + 1].start == c.end())
            last += transitionSpan(t.clips[i + 1].transitionIn).after;
    }
    TimeUs a = sourceTimeAtTime(s, c, s.frameToTime(first)), b = sourceTimeAtTime(s, c, s.frameToTime(last));
    if (a > b)
        std::swap(a, b); // al revés
    if (mediaDuration > 0) {
        a = std::min(a, mediaDuration);
        b = std::min(b, mediaDuration);
    }
    return {std::max<TimeUs>(0, a), std::max<TimeUs>(0, b)};
}

bool facesNeedAnalysis(const Project& p, const Track& t, const Clip& c)
{
    if (!c.faces)
        return false;
    if (!c.faces->data)
        return true; // se cambió el medio
    const MediaItem* m = p.findMedia(c.mediaId);
    if (!m || m->isStill)
        return false;
    const auto [from, to] = shownSourceRange(p.settings, t, c, m->duration);
    return !c.faces->covers(from, to);
}

namespace {

// Capas de una sola pista (dos dentro de una transición propia).
std::vector<VideoLayer> trackLayers(const Project& p, const Track& t, int track, FramePos frame, std::uint64_t outer, int depth)
{
    std::vector<VideoLayer> layers;
    if (t.hidden)
        return layers;
    if (const Clip* c = edit::clipAt(t, frame)) {
        const size_t idx = size_t(c - t.clips.data());

        // ¿Estamos dentro de una transición? Entrante (segunda mitad) o saliente (primera mitad).
        const Clip* outgoing = nullptr;
        const Clip* incoming = nullptr;
        if (c->transitionIn.active() && idx > 0 && frame < c->start + transitionSpan(c->transitionIn).after) {
            outgoing = &t.clips[idx - 1];
            incoming = c;
        } else if (idx + 1 < t.clips.size()) {
            const Clip& next = t.clips[idx + 1];
            if (next.transitionIn.active() && next.start == c->end() && frame >= next.start - transitionSpan(next.transitionIn).before) {
                outgoing = c;
                incoming = &next;
            }
        }

        // ¿El clip i se une al anterior con una transición? Allí no hay animación de salida ni de
        // entrada.
        auto joined = [&](size_t i) {
            return i > 0 && i < t.clips.size() && t.clips[i].transitionIn.active() && t.clips[i - 1].end() == t.clips[i].start;
        };
        auto layerOf = [&](const Clip& clip, bool extended) {
            const size_t i = size_t(&clip - t.clips.data());
            return makeLayer(p, clip, track, frame, extended, !joined(i), !joined(i + 1), outer, depth);
        };

        if (outgoing && incoming && contributesVideo(p, *outgoing) && contributesVideo(p, *incoming)) {
            const FramePos k = frame - transitionStart(*incoming); // 0..duration-1
            const double progress = (double(k) + 0.5) / double(incoming->transitionIn.duration);
            VideoLayer a = layerOf(*outgoing, outgoing != c);
            VideoLayer b = layerOf(*incoming, incoming != c);
            TransitionType type = incoming->transitionIn.type;
            if (type == TransitionType::Shader && !findTransition(incoming->transitionIn.shader))
                type = TransitionType::Dissolve; // de una versión más nueva
            if (type == TransitionType::Ofx || type == TransitionType::Shader) {
                VideoLayer mix;
                mix.clipId = incoming->id;
                mix.instance = b.instance;
                mix.trackIndex = track;
                if (type == TransitionType::Ofx)
                    mix.transition = &incoming->transitionIn.ofx;
                else
                    mix.shaderTransition = &incoming->transitionIn.shader;
                mix.transitionProgress = progress;
                mix.transitionFrame = k;
                mix.nested = {std::move(a), std::move(b)};
                layers.push_back(std::move(mix));
                return layers;
            }
            bool drawA = true, drawB = true;
            applyTransition(type, progress, a, b, drawA, drawB);
            if (drawA)
                layers.push_back(a);
            if (drawB)
                layers.push_back(b);
            return layers;
        }
        if (contributesVideo(p, *c))
            layers.push_back(layerOf(*c, false));
    }
    return layers;
}

// Lo que dibuja la pista `ti`. Si su clip usa un mate de pista, se combina con la de encima (que a
// su vez puede usar el de la siguiente); `next` recibe la primera pista que queda por dibujar.
std::vector<VideoLayer> trackStack(const Project& p, std::span<const Track> tracks, size_t ti, FramePos frame, std::uint64_t outer,
                                   int depth, size_t& next)
{
    next = ti + 1;
    const Track& t = tracks[ti];
    std::vector<VideoLayer> own = trackLayers(p, t, int(ti), frame, outer, depth);
    const Clip* c = edit::clipAt(t, frame);
    if (!c || !c->enabled || c->adjustment || c->trackMatte == TrackMatte::None || ti + 1 >= tracks.size())
        return own;
    std::vector<VideoLayer> matte = trackStack(p, tracks, ti + 1, frame, outer, depth, next);
    if (own.empty())
        return own; // con la pista oculta, su mate tampoco se dibuja
    VideoLayer mixed;
    mixed.clipId = c->id;
    mixed.instance = instanceKey(outer, c->id);
    mixed.trackIndex = int(ti);
    mixed.trackMatte = c->trackMatte;
    if (own.size() == 1) // el modo de fusión actúa sobre lo de debajo, ya recortado
        std::swap(mixed.blend, own.front().blend);
    mixed.nested = std::move(own);
    mixed.matteSource = std::move(matte);
    return {std::move(mixed)};
}

std::vector<VideoLayer> layersOf(const Project& p, std::span<const Track> tracks, FramePos frame, std::uint64_t outer, int depth)
{
    std::vector<VideoLayer> layers;
    for (size_t ti = 0; ti < tracks.size();) {
        size_t next = ti + 1;
        for (VideoLayer& l : trackStack(p, tracks, ti, frame, outer, depth, next))
            layers.push_back(std::move(l));
        ti = next;
    }
    return layers;
}

} // namespace

std::vector<VideoLayer> videoLayersAt(const Project& p, FramePos frame)
{
    return layersOf(p, p.videoTracks, frame, 0, 0);
}

namespace {

void collectAudio(const Project& p, std::span<const Track> vtracks, std::span<const Track> atracks, TimeUs t0, TimeUs t1,
                  std::uint64_t outer, int depth, std::vector<AudioSegment>& segments)
{
    const auto& s = p.settings;

    auto collect = [&](const Track& t, bool videoTrack) {
        if (t.muted)
            return;
        // Balance: se atenúa el canal contrario; en el centro los dos quedan igual.
        const float panLeft = float(std::min(1.0, 1.0 - t.pan)), panRight = float(std::min(1.0, 1.0 + t.pan));
        for (size_t i = 0; i < t.clips.size(); ++i) {
            const Clip& c = t.clips[i];
            if (!c.enabled || c.isSynthetic() || (videoTrack && c.audioDetached))
                continue;
            const MediaItem* m = c.isCompound() ? nullptr : p.findMedia(c.mediaId);
            if (!c.isCompound() && (!m || !m->hasAudio))
                continue;

            const TimeUs cs = s.frameToTime(c.start);
            const TimeUs ce = s.frameToTime(c.end());
            // Las transiciones prolongan el audio a ambos lados del corte con un fundido cruzado.
            TimeUs xs = cs, xe = ce;          // intervalo sonoro
            TimeUs inFrom = cs, inTo = cs;    // fundido cruzado de entrada
            TimeUs outFrom = ce, outTo = ce;  // fundido cruzado de salida
            if (c.transitionIn.active() && i > 0 && t.clips[i - 1].end() == c.start) {
                const TransitionSpan span = transitionSpan(c.transitionIn);
                inFrom = xs = s.frameToTime(c.start - span.before);
                inTo = s.frameToTime(c.start + span.after);
            }
            if (i + 1 < t.clips.size()) {
                const Clip& next = t.clips[i + 1];
                if (next.transitionIn.active() && next.start == c.end()) {
                    const TransitionSpan span = transitionSpan(next.transitionIn);
                    outFrom = s.frameToTime(next.start - span.before);
                    outTo = xe = s.frameToTime(next.start + span.after);
                }
            }
            if (xe <= t0 || xs >= t1)
                continue;

            const TimeUs fadeInEnd = cs + s.frameToTime(c.audioFadeIn);
            const TimeUs fadeOutStart = ce - s.frameToTime(c.audioFadeOut);
            auto gainAt = [&](TimeUs time) {
                const FramePos rel = s.timeToFrame(std::clamp(time, cs, ce - 1)) - c.start;
                double g = t.volume * std::max(0.0, c.volume.at(rel)) * std::max(0.0, c.ducking.at(rel));
                if (c.audioFx.gainDb != 0.0)
                    g *= std::pow(10.0, c.audioFx.gainDb / 20.0);
                if (c.audioFadeIn > 0 && time < fadeInEnd)
                    g *= std::clamp(double(time - cs) / double(fadeInEnd - cs), 0.0, 1.0);
                if (c.audioFadeOut > 0 && time > fadeOutStart)
                    g *= std::clamp(double(ce - time) / double(ce - fadeOutStart), 0.0, 1.0);
                // Potencia constante: sin(πx/2) al entrar y cos(πx/2) al salir.
                if (inTo > inFrom && time < inTo)
                    g *= std::sin(std::clamp(double(time - inFrom) / double(inTo - inFrom), 0.0, 1.0) * std::numbers::pi / 2);
                if (outTo > outFrom && time > outFrom)
                    g *= std::cos(std::clamp(double(time - outFrom) / double(outTo - outFrom), 0.0, 1.0) * std::numbers::pi / 2);
                return float(g);
            };

            const TimeUs from = std::max(t0, xs), to = std::min(t1, xe);
            if (c.isCompound()) {
                // El audio de la secuencia en el tramo, llevado al tiempo de esta línea de tiempo.
                const auto* nv = p.videoTracksOf(c.sequenceId);
                const auto* na = p.audioTracksOf(c.sequenceId);
                if (!nv || !na || depth >= kMaxNesting)
                    continue;
                std::span<const Track> sv = *nv, sa = *na;
                if (c.isMulticam()) { // solo la pista del ángulo que suena
                    const int source = c.audioAngle >= 0 ? c.audioAngle : c.angle;
                    const int videoCount = int(nv->size());
                    sv = source < videoCount ? sv.subspan(size_t(source), 1) : std::span<const Track>();
                    sa = source >= videoCount && source - videoCount < int(na->size()) ? sa.subspan(size_t(source - videoCount), 1)
                                                                                      : std::span<const Track>();
                }
                std::vector<AudioSegment> nested;
                collectAudio(p, sv, sa, sourceTimeAtTime(s, c, from), sourceTimeAtTime(s, c, to), instanceKey(outer, c.id),
                             depth + 1, nested);
                auto toOuter = [&](TimeUs nt) { return cs + TimeUs(std::llround(double(nt - c.sourceIn) / c.speed)); };
                for (AudioSegment n : nested) {
                    n.timelineStart = std::clamp(toOuter(n.timelineStart), from, to);
                    n.timelineEnd = std::clamp(toOuter(n.timelineEnd), from, to);
                    if (n.timelineEnd <= n.timelineStart)
                        continue;
                    n.speed *= c.speed;
                    n.gainStart *= gainAt(n.timelineStart);
                    n.gainEnd *= gainAt(n.timelineEnd);
                    n.trackId = t.id;
                    n.left *= panLeft;
                    n.right *= panRight;
                    segments.push_back(n);
                }
                continue;
            }

            auto emit = [&](TimeUs a, TimeUs b) {
                AudioSegment seg;
                seg.clipId = c.id;
                seg.instance = instanceKey(outer, c.id);
                seg.media = m;
                seg.timelineStart = a;
                seg.timelineEnd = b;
                seg.sourceStart = sourceTimeAtTime(s, c, a);
                seg.speed = c.speed;
                if (c.hasRamp() || c.reverse) {
                    seg.sourceEnd = sourceTimeAtTime(s, c, b);
                    seg.speed = b > a ? double(std::llabs(seg.sourceEnd - seg.sourceStart)) / double(b - a) : c.speed;
                }
                seg.denoise = c.denoise;
                seg.effects = c.audioFx;
                seg.trackId = t.id;
                seg.left = panLeft;
                seg.right = panRight;
                seg.gainStart = gainAt(a);
                seg.gainEnd = gainAt(b);
                segments.push_back(seg);
            };
            if (c.hasRamp()) { // un tramo por fotograma: la velocidad cambia de uno a otro
                for (TimeUs a = from; a < to;) {
                    const TimeUs b = std::min(to, s.frameToTime(s.timeToFrame(a) + 1));
                    emit(a, std::max(b, a + 1));
                    a = std::max(b, a + 1);
                }
            } else {
                emit(from, to);
            }
        }
    };
    for (const Track& t : vtracks)
        collect(t, true);
    for (const Track& t : atracks)
        collect(t, false);
}

} // namespace

TimeUs AudioSegment::timelineFor(TimeUs source) const
{
    if (varispeed()) {
        const TimeUs span = sourceEnd - sourceStart;
        if (span == 0)
            return timelineStart;
        return timelineStart + TimeUs(std::llround(double(source - sourceStart) * double(timelineEnd - timelineStart) / double(span)));
    }
    return timelineStart + TimeUs(std::llround(double(source - sourceStart) / (speed > 0 ? speed : 1.0)));
}

std::vector<AudioSegment> audioSegmentsIn(const Project& p, TimeUs t0, TimeUs t1)
{
    std::vector<AudioSegment> segments;
    collectAudio(p, p.videoTracks, p.audioTracks, t0, t1, 0, 0, segments);
    return segments;
}

} // namespace movix::core
