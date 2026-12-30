#include "core/ProjectFile.h"

#include "core/MediaSearch.h"
#include "core/Shapes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <cmath>

namespace movix::core {

namespace {

const QString kFormatName = QStringLiteral("movixstudio-project");

// Nombres estables de los enumerados en el archivo (no dependen del orden en el código).
const char* const kTransitionNames[] = {"none", "dissolve", "dipToBlack", "wipeLeft", "wipeRight", "pushLeft", "pushRight", "slideLeft", "ofx", "shader"};
const char* const kInterpolationNames[] = {"linear", "hold", "smooth", "bezier"};
const char* const kBlendNames[] = {"normal",    "multiply",  "screen",    "overlay",    "darken",    "lighten", "colorDodge",
                                   "colorBurn", "hardLight", "softLight", "difference", "exclusion", "add",     "subtract"};
const char* const kMaskNames[] = {"none", "rectangle", "ellipse", "linear", "path"};
const char* const kMaskModeNames[] = {"add", "subtract", "intersect"};
const char* const kWordEffectNames[] = {"none", "color", "box", "karaoke", "reveal", "pop"};
static_assert(std::size(kWordEffectNames) == kWordEffectCount);
const char* const kShapeNames[] = {"rectangle", "ellipse", "polygon", "star", "line", "arrow", "bubble", "heart", "path"};
static_assert(std::size(kShapeNames) == kShapeKindCount);
const char* const kColorModeNames[] = {"sdr", "pq", "hlg"};
const char* const kTextAnimationNames[] = {"none", "fade", "slideUp", "slideDown", "slideLeft", "slideRight", "zoom", "typewriter"};
const char* const kAnimationSlotNames[] = {"in", "out", "combo"};
static_assert(std::size(kAnimationSlotNames) == kAnimationSlots);
static_assert(std::size(kBlendNames) == kBlendModeCount);
const char* const kTrackMatteNames[] = {"none", "alpha", "alphaInverted", "luma", "lumaInverted"};
static_assert(std::size(kTrackMatteNames) == kTrackMatteCount);

QJsonArray bezierToJson(const BezierEase& b)
{
    return QJsonArray{b.x1, b.y1, b.x2, b.y2};
}

BezierEase bezierFromJson(const QJsonValue& v)
{
    const QJsonArray a = v.toArray();
    const BezierEase def;
    return clamped({a.at(0).toDouble(def.x1), a.at(1).toDouble(def.y1), a.at(2).toDouble(def.x2), a.at(3).toDouble(def.y2)});
}

template <typename E, size_t N>
E enumFromName(const QString& name, const char* const (&names)[N], E fallback)
{
    for (size_t i = 0; i < N; ++i)
        if (name == QLatin1String(names[i]))
            return E(i);
    return fallback;
}

// Un valor constante se guarda como número; uno animado, con su lista de keyframes.
QJsonValue animatedToJson(const Animated& a)
{
    if (!a.isAnimated())
        return a.value;
    QJsonArray keys;
    for (const Keyframe& k : a.keys) { // [fotograma, valor, interpolación] y, si es Bézier, su curva
        QJsonArray key{qint64(k.frame), k.value, QLatin1String(kInterpolationNames[int(k.interp)])};
        if (k.interp == Interpolation::Bezier)
            key.append(bezierToJson(k.bezier));
        keys.append(key);
    }
    return QJsonObject{{"value", a.value}, {"keys", keys}};
}

Animated animatedFromJson(const QJsonValue& v, double fallback)
{
    if (v.isDouble())
        return Animated(v.toDouble());
    Animated a(fallback);
    if (!v.isObject())
        return a;
    const QJsonObject o = v.toObject();
    a.value = o["value"].toDouble(fallback);
    for (const QJsonValue& kv : o["keys"].toArray()) {
        const QJsonArray k = kv.toArray();
        a.setKey(k.at(0).toInteger(), k.at(1).toDouble(),
                 enumFromName(k.at(2).toString(), kInterpolationNames, Interpolation::Linear));
        for (Keyframe& added : a.keys)
            if (k.size() > 3 && added.frame == k.at(0).toInteger())
                added.bezier = bezierFromJson(k.at(3));
    }
    return a;
}

QString argb(std::uint32_t c)
{
    return QStringLiteral("#%1").arg(c, 8, 16, QLatin1Char('0'));
}

std::uint32_t argbFromJson(const QJsonValue& v, std::uint32_t fallback)
{
    bool ok = false;
    const std::uint32_t c = v.toString().mid(1).toUInt(&ok, 16);
    return ok ? c : fallback;
}

} // namespace

QJsonObject titleToJson(const TitleStyle& s)
{
    QJsonObject o{
        {"text", QString::fromStdString(s.text)},
        {"font", QString::fromStdString(s.font)},
        {"size", s.size},
        {"color", argb(s.color)},
        {"bold", s.bold},
        {"italic", s.italic},
        {"align", s.align},
        {"outline", s.outline},
        {"outlineColor", argb(s.outlineColor)},
        {"shadow", s.shadow},
        {"background", argb(s.background)},
        {"animIn", QLatin1String(kTextAnimationNames[int(s.animIn)])},
        {"animOut", QLatin1String(kTextAnimationNames[int(s.animOut)])},
        {"animSeconds", s.animSeconds},
        {"color2", argb(s.color2)},
        {"gradientAngle", s.gradientAngle},
        {"glow", s.glow},
        {"glowColor", argb(s.glowColor)},
        {"curve", s.curve},
        {"spacing", s.spacing},
    };
    if (s.wordEffect != WordEffect::None || !s.wordTimes.empty()) {
        o["wordEffect"] = QLatin1String(kWordEffectNames[int(s.wordEffect)]);
        o["highlightColor"] = argb(s.highlightColor);
        QJsonArray times;
        for (double t : s.wordTimes)
            times.append(t);
        o["wordTimes"] = times;
    }
    return o;
}

TitleStyle titleFromJson(const QJsonObject& o)
{
    TitleStyle s;
    s.text = o["text"].toString(QString::fromStdString(s.text)).toStdString();
    s.font = o["font"].toString(QString::fromStdString(s.font)).toStdString();
    s.size = o["size"].toDouble(s.size);
    s.color = argbFromJson(o["color"], s.color);
    s.bold = o["bold"].toBool(s.bold);
    s.italic = o["italic"].toBool(s.italic);
    s.align = o["align"].toInt(s.align);
    s.outline = o["outline"].toDouble(s.outline);
    s.outlineColor = argbFromJson(o["outlineColor"], s.outlineColor);
    s.shadow = o["shadow"].toBool(s.shadow);
    s.background = argbFromJson(o["background"], s.background);
    s.animIn = enumFromName(o["animIn"].toString(), kTextAnimationNames, TextAnimation::None);
    s.animOut = enumFromName(o["animOut"].toString(), kTextAnimationNames, TextAnimation::None);
    s.animSeconds = std::clamp(o["animSeconds"].toDouble(s.animSeconds), 0.05, 10.0);
    s.color2 = argbFromJson(o["color2"], s.color2);
    s.gradientAngle = std::clamp(o["gradientAngle"].toDouble(s.gradientAngle), 0.0, 360.0);
    s.glow = std::clamp(o["glow"].toDouble(s.glow), 0.0, 1.0);
    s.glowColor = argbFromJson(o["glowColor"], s.glowColor);
    s.curve = std::clamp(o["curve"].toDouble(s.curve), -360.0, 360.0);
    s.spacing = std::clamp(o["spacing"].toDouble(s.spacing), -0.1, 1.0);
    s.wordEffect = enumFromName(o["wordEffect"].toString(), kWordEffectNames, WordEffect::None);
    s.highlightColor = argbFromJson(o["highlightColor"], s.highlightColor);
    for (const QJsonValue& v : o["wordTimes"].toArray())
        if (s.wordTimes.size() < 2000)
            s.wordTimes.push_back(v.toDouble());
    return s;
}

QJsonObject facesToJson(const FaceBlur& faces)
{
    QJsonObject o{{"blocks", faces.blocks}, {"margin", faces.margin}, {"enabled", faces.enabled}};
    if (faces.mode == FaceMode::Retouch) {
        o["mode"] = QStringLiteral("retouch");
        o["smooth"] = faces.smooth;
        o["shine"] = faces.shine;
    }
    QJsonArray excluded;
    for (int i : faces.excluded)
        excluded.append(i);
    if (!excluded.isEmpty())
        o["excluded"] = excluded;
    if (faces.data) {
        QJsonArray tracks;
        for (const FaceTrack& t : faces.data->tracks) {
            QJsonArray keys; // de cinco en cinco: instante, centro y tamaño
            for (const FaceKey& k : t.keys) {
                keys.append(qint64(k.time));
                for (float v : {k.x, k.y, k.width, k.height})
                    keys.append(std::round(double(v) * 1e5) / 1e5);
            }
            tracks.append(keys);
        }
        o["from"] = qint64(faces.data->from);
        o["to"] = qint64(faces.data->to);
        o["tracks"] = tracks;
    }
    return o;
}

FaceBlur facesFromJson(const QJsonObject& o)
{
    FaceBlur faces;
    faces.blocks = std::clamp(o["blocks"].toInt(faces.blocks), kMinFaceBlocks, kMaxFaceBlocks);
    faces.margin = std::clamp(o["margin"].toDouble(faces.margin), 0.0, 1.5);
    faces.enabled = o["enabled"].toBool(true);
    if (o["mode"].toString() == QLatin1String("retouch")) {
        faces.mode = FaceMode::Retouch;
        faces.smooth = std::clamp(o["smooth"].toDouble(faces.smooth), 0.0, 1.0);
        faces.shine = std::clamp(o["shine"].toDouble(faces.shine), 0.0, 1.0);
    }
    if (!o.contains("tracks"))
        return faces; // sin análisis
    auto data = std::make_shared<FaceData>();
    data->from = o["from"].toInteger();
    data->to = o["to"].toInteger();
    for (const QJsonValue& v : o["tracks"].toArray()) {
        const QJsonArray keys = v.toArray();
        FaceTrack track;
        for (qsizetype i = 0; i + 4 < keys.size(); i += 5)
            track.keys.push_back({keys.at(i).toInteger(), float(keys.at(i + 1).toDouble()), float(keys.at(i + 2).toDouble()),
                                  float(keys.at(i + 3).toDouble()), float(keys.at(i + 4).toDouble())});
        std::sort(track.keys.begin(), track.keys.end(), [](const FaceKey& a, const FaceKey& b) { return a.time < b.time; });
        data->tracks.push_back(std::move(track));
    }
    for (const QJsonValue& v : o["excluded"].toArray())
        if (const int i = v.toInt(-1); i >= 0 && i < int(data->tracks.size()))
            faces.excluded.push_back(i);
    std::sort(faces.excluded.begin(), faces.excluded.end());
    faces.data = FaceDataRef(std::shared_ptr<const FaceData>(std::move(data)));
    return faces;
}

QJsonObject shapeToJson(const ShapeStyle& s)
{
    QJsonObject o{
        {"kind", QLatin1String(kShapeNames[int(s.kind)])},
        {"width", s.width},
        {"height", s.height},
        {"fill", argb(s.fill)},
        {"fill2", argb(s.fill2)},
        {"gradientAngle", s.gradientAngle},
        {"stroke", argb(s.stroke)},
        {"strokeWidth", s.strokeWidth},
        {"dash", s.dash},
        {"radius", s.radius},
        {"sides", s.sides},
        {"inner", s.inner},
        {"shadow", s.shadow},
        {"glow", s.glow},
        {"glowColor", argb(s.glowColor)},
        {"drawSeconds", s.drawSeconds},
    };
    if (s.kind == ShapeKind::Path) {
        QJsonArray points;
        for (const PathPoint& p : s.points)
            points.append(QJsonArray{p.x, p.y, p.inX, p.inY, p.outX, p.outY});
        o["points"] = points;
        o["closed"] = s.closed;
    }
    return o;
}

ShapeStyle shapeFromJson(const QJsonObject& o)
{
    ShapeStyle s;
    s.kind = enumFromName(o["kind"].toString(), kShapeNames, ShapeKind::Rectangle);
    s.width = o["width"].toDouble(s.width);
    s.height = o["height"].toDouble(s.height);
    s.fill = argbFromJson(o["fill"], s.fill);
    s.fill2 = argbFromJson(o["fill2"], s.fill2);
    s.gradientAngle = o["gradientAngle"].toDouble(s.gradientAngle);
    s.stroke = argbFromJson(o["stroke"], s.stroke);
    s.strokeWidth = o["strokeWidth"].toDouble(s.strokeWidth);
    s.dash = o["dash"].toDouble(s.dash);
    s.radius = o["radius"].toDouble(s.radius);
    s.sides = o["sides"].toInt(s.sides);
    s.inner = o["inner"].toDouble(s.inner);
    s.shadow = o["shadow"].toBool(s.shadow);
    s.glow = o["glow"].toDouble(s.glow);
    s.glowColor = argbFromJson(o["glowColor"], s.glowColor);
    s.drawSeconds = o["drawSeconds"].toDouble(s.drawSeconds);
    for (const QJsonValue& v : o["points"].toArray()) {
        const QJsonArray a = v.toArray();
        s.points.push_back({a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble(), a.at(4).toDouble(),
                            a.at(5).toDouble()});
    }
    s.closed = o["closed"].toBool(true);
    return sanitizedShape(std::move(s));
}

QJsonObject stickerToJson(const StickerStyle& s)
{
    return QJsonObject{{"source", QString::fromStdString(s.source)}, {"size", s.size}, {"speed", s.speed}, {"loop", s.loop}};
}

StickerStyle stickerFromJson(const QJsonObject& o)
{
    StickerStyle s;
    s.source = o["source"].toString().toStdString();
    s.size = o["size"].toDouble(s.size);
    s.speed = o["speed"].toDouble(s.speed);
    s.loop = o["loop"].toBool(s.loop);
    return sanitizedSticker(s);
}

QJsonObject animationsToJson(const std::array<ClipAnimation, kAnimationSlots>& animations)
{
    QJsonObject o;
    for (size_t i = 0; i < animations.size(); ++i)
        if (animations[i].active())
            o[QLatin1String(kAnimationSlotNames[i])] =
                QJsonObject{{"type", QString::fromStdString(animations[i].type)}, {"frames", qint64(animations[i].frames)}};
    return o;
}

std::array<ClipAnimation, kAnimationSlots> animationsFromJson(const QJsonObject& o)
{
    std::array<ClipAnimation, kAnimationSlots> animations;
    for (size_t i = 0; i < animations.size(); ++i) {
        const QJsonObject a = o[QLatin1String(kAnimationSlotNames[i])].toObject();
        ClipAnimation read{a["type"].toString().toStdString(), std::max<qint64>(0, a["frames"].toInteger())};
        if (read.active()) // las que no se conocen se conservan
            animations[i] = std::move(read);
    }
    return animations;
}

QJsonObject ofxEffectToJson(const OfxEffect& e)
{
    QJsonObject params;
    for (const auto& [name, components] : e.params) {
        QJsonArray v; // cada componente, un número o (animado) sus keyframes
        for (const Animated& a : components)
            v.append(animatedToJson(a));
        params[QString::fromStdString(name)] = v;
    }
    return QJsonObject{{"plugin", QString::fromStdString(e.pluginId)}, {"enabled", e.enabled}, {"params", params}};
}

OfxEffect ofxEffectFromJson(const QJsonObject& o)
{
    OfxEffect e;
    e.pluginId = o["plugin"].toString().toStdString();
    e.enabled = o["enabled"].toBool(true);
    const QJsonObject params = o["params"].toObject();
    for (auto it = params.begin(); it != params.end(); ++it) {
        std::vector<Animated> components;
        for (const QJsonValue& x : it.value().toArray())
            components.push_back(animatedFromJson(x, 0.0));
        if (!components.empty())
            e.params[it.key().toStdString()] = std::move(components);
    }
    return e;
}

namespace {

QJsonArray wheelToJson(const ColorWheel& w)
{
    return QJsonArray{w.r, w.g, w.b, w.master};
}

ColorWheel wheelFromJson(const QJsonValue& v)
{
    const QJsonArray a = v.toArray();
    return {a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble()};
}

QJsonArray curveToJson(const std::vector<CurvePoint>& curve)
{
    QJsonArray a;
    for (const CurvePoint& pt : curve)
        a.append(QJsonArray{pt.x, pt.y});
    return a;
}

std::vector<CurvePoint> curveFromJson(const QJsonValue& v)
{
    std::vector<CurvePoint> curve;
    for (const QJsonValue& pt : v.toArray())
        curve.push_back({pt.toArray().at(0).toDouble(), pt.toArray().at(1).toDouble()});
    return curve;
}

// La LUT se guarda como los medios: ruta absoluta y relativa al proyecto.
QJsonObject gradeToJson(const ColorGrade& g, const QDir& projectDir)
{
    QJsonArray hsl;
    for (const HslBand& b : g.hsl)
        hsl.append(QJsonArray{b.hue, b.saturation, b.luminance});
    QJsonObject o{
        {"exposure", g.exposure},
        {"contrast", g.contrast},
        {"saturation", g.saturation},
        {"vibrance", g.vibrance},
        {"temperature", g.temperature},
        {"tint", g.tint},
        {"highlights", g.highlights},
        {"shadows", g.shadows},
        {"whites", g.whites},
        {"blacks", g.blacks},
        {"lift", wheelToJson(g.lift)},
        {"gamma", wheelToJson(g.gamma)},
        {"gain", wheelToJson(g.gain)},
        {"curves", QJsonObject{{"master", curveToJson(g.curveMaster)},
                               {"red", curveToJson(g.curveRed)},
                               {"green", curveToJson(g.curveGreen)},
                               {"blue", curveToJson(g.curveBlue)}}},
        {"hsl", hsl},
    };
    if (!g.inputSpace.empty())
        o["inputSpace"] = QString::fromStdString(g.inputSpace);
    if (!g.lutPath.empty()) {
        const QString path = QString::fromStdString(g.lutPath);
        o["lut"] = QJsonObject{{"path", QDir::fromNativeSeparators(path)},
                               {"relativePath", projectDir.relativeFilePath(path)},
                               {"intensity", g.lutIntensity}};
    }
    return o;
}

ColorGrade gradeFromJson(const QJsonObject& o, const QDir& projectDir, QStringList& missing)
{
    ColorGrade g;
    g.exposure = o["exposure"].toDouble();
    g.contrast = o["contrast"].toDouble();
    g.saturation = o["saturation"].toDouble();
    g.vibrance = o["vibrance"].toDouble();
    g.temperature = o["temperature"].toDouble();
    g.tint = o["tint"].toDouble();
    g.highlights = o["highlights"].toDouble();
    g.shadows = o["shadows"].toDouble();
    g.whites = o["whites"].toDouble();
    g.blacks = o["blacks"].toDouble();
    g.inputSpace = o["inputSpace"].toString().toStdString();
    g.lift = wheelFromJson(o["lift"]);
    g.gamma = wheelFromJson(o["gamma"]);
    g.gain = wheelFromJson(o["gain"]);
    const QJsonObject curves = o["curves"].toObject();
    g.curveMaster = curveFromJson(curves["master"]);
    g.curveRed = curveFromJson(curves["red"]);
    g.curveGreen = curveFromJson(curves["green"]);
    g.curveBlue = curveFromJson(curves["blue"]);
    const QJsonArray hsl = o["hsl"].toArray();
    for (qsizetype i = 0; i < hsl.size() && i < qsizetype(g.hsl.size()); ++i) {
        const QJsonArray b = hsl.at(i).toArray();
        g.hsl[size_t(i)] = {b.at(0).toDouble(), b.at(1).toDouble(), b.at(2).toDouble()};
    }
    if (o.contains("lut")) {
        const QJsonObject lut = o["lut"].toObject();
        QString path = lut["path"].toString();
        if (!QFileInfo::exists(path)) {
            const QString relative = projectDir.absoluteFilePath(lut["relativePath"].toString());
            if (QFileInfo::exists(relative))
                path = QDir::cleanPath(relative);
            else if (!missing.contains(QDir::toNativeSeparators(path)))
                missing.append(QDir::toNativeSeparators(path));
        }
        g.lutPath = QDir::toNativeSeparators(path).toStdString();
        g.lutIntensity = lut["intensity"].toDouble(1.0);
    }
    return g;
}

// Sin keyframes, la corrección se guarda tal cual; con ellos, {value, keys: [{frame, interp, grade}]}.
QJsonObject animatedGradeToJson(const AnimatedGrade& a, const QDir& projectDir)
{
    if (!a.isAnimated())
        return gradeToJson(a.value, projectDir);
    QJsonArray keys;
    for (const GradeKey& k : a.keys) {
        QJsonObject key{{"frame", qint64(k.frame)},
                        {"interp", QLatin1String(kInterpolationNames[int(k.interp)])},
                        {"grade", gradeToJson(k.grade, projectDir)}};
        if (k.interp == Interpolation::Bezier)
            key["curve"] = bezierToJson(k.bezier);
        keys.append(key);
    }
    return QJsonObject{{"value", gradeToJson(a.value, projectDir)}, {"keys", keys}};
}

AnimatedGrade animatedGradeFromJson(const QJsonObject& o, const QDir& projectDir, QStringList& missing)
{
    AnimatedGrade a;
    if (!o.contains("keys")) {
        a.value = gradeFromJson(o, projectDir, missing);
        return a;
    }
    a.value = gradeFromJson(o["value"].toObject(), projectDir, missing);
    for (const QJsonValue& v : o["keys"].toArray()) {
        const QJsonObject k = v.toObject();
        a.setKey(k["frame"].toInteger(), gradeFromJson(k["grade"].toObject(), projectDir, missing),
                 enumFromName(k["interp"].toString(), kInterpolationNames, Interpolation::Linear));
        for (GradeKey& added : a.keys)
            if (k.contains("curve") && added.frame == k["frame"].toInteger())
                added.bezier = bezierFromJson(k["curve"]);
    }
    return a;
}

QJsonObject maskToJson(const Mask& m)
{
    QJsonObject o{{"shape", QLatin1String(kMaskNames[int(m.shape)])},
                  {"mode", QLatin1String(kMaskModeNames[int(m.mode)])},
                  {"invert", m.invert},
                  {"x", animatedToJson(m.x)},
                  {"y", animatedToJson(m.y)},
                  {"width", animatedToJson(m.width)},
                  {"height", animatedToJson(m.height)},
                  {"rotation", animatedToJson(m.rotation)},
                  {"feather", animatedToJson(m.feather)}};
    auto pointsToJson = [](const std::vector<PathPoint>& points) {
        QJsonArray pts;
        for (const PathPoint& pt : points)
            pts.append(QJsonArray{pt.x, pt.y, pt.inX, pt.inY, pt.outX, pt.outY});
        return pts;
    };
    if (!m.points.empty())
        o["points"] = pointsToJson(m.points);
    if (!m.pathKeys.empty()) {
        QJsonArray keys;
        for (const PathKey& k : m.pathKeys) {
            QJsonObject key{{"frame", qint64(k.frame)},
                            {"interp", QLatin1String(kInterpolationNames[int(k.interp)])},
                            {"points", pointsToJson(k.points)}};
            if (k.interp == Interpolation::Bezier)
                key["curve"] = bezierToJson(k.bezier);
            keys.append(key);
        }
        o["pathKeys"] = keys;
    }
    return o;
}

Mask maskFromJson(const QJsonObject& m)
{
    Mask mask;
    const Mask def;
    mask.shape = enumFromName(m["shape"].toString(), kMaskNames, MaskShape::None);
    mask.mode = enumFromName(m["mode"].toString(), kMaskModeNames, MaskMode::Add);
    mask.invert = m["invert"].toBool();
    mask.x = animatedFromJson(m["x"], def.x.value);
    mask.y = animatedFromJson(m["y"], def.y.value);
    mask.width = animatedFromJson(m["width"], def.width.value);
    mask.height = animatedFromJson(m["height"], def.height.value);
    mask.rotation = animatedFromJson(m["rotation"], def.rotation.value);
    mask.feather = animatedFromJson(m["feather"], def.feather.value);
    auto pointsFromJson = [](const QJsonArray& arr) {
        std::vector<PathPoint> points;
        for (const QJsonValue& v : arr) {
            const QJsonArray a = v.toArray();
            points.push_back({a.at(0).toDouble(), a.at(1).toDouble(), a.at(2).toDouble(), a.at(3).toDouble(), a.at(4).toDouble(),
                              a.at(5).toDouble()});
        }
        return points;
    };
    mask.points = pointsFromJson(m["points"].toArray());
    for (const QJsonValue& v : m["pathKeys"].toArray()) {
        const QJsonObject k = v.toObject();
        PathKey key{k["frame"].toInteger(), pointsFromJson(k["points"].toArray()),
                    enumFromName(k["interp"].toString(), kInterpolationNames, Interpolation::Linear)};
        if (k.contains("curve"))
            key.bezier = bezierFromJson(k["curve"]);
        // Todos los keyframes con los mismos puntos (como al editarlos).
        if (key.points.size() >= 3 && (mask.pathKeys.empty() || key.points.size() == mask.pathKeys.front().points.size()))
            mask.pathKeys.push_back(std::move(key));
    }
    std::sort(mask.pathKeys.begin(), mask.pathKeys.end(), [](const PathKey& a, const PathKey& b) { return a.frame < b.frame; });
    return mask;
}

QJsonObject trackToJson(const Track& t, const QDir& projectDir)
{
    QJsonArray clips;
    for (const Clip& c : t.clips) {
        QJsonObject o{
            {"id", qint64(c.id)},
            {"mediaId", qint64(c.mediaId)},
            {"sequenceId", qint64(c.sequenceId)},
            {"start", qint64(c.start)},
            {"duration", qint64(c.duration)},
            {"sourceIn", qint64(c.sourceIn)},
            {"speed", c.speed},
            {"enabled", c.enabled},
            {"volume", animatedToJson(c.volume)},
            {"transform", QJsonObject{{"x", animatedToJson(c.transform.x)},
                                      {"y", animatedToJson(c.transform.y)},
                                      {"scale", animatedToJson(c.transform.scale)},
                                      {"rotation", animatedToJson(c.transform.rotation)},
                                      {"opacity", animatedToJson(c.transform.opacity)},
                                      {"crop", QJsonArray{animatedToJson(c.transform.cropLeft), animatedToJson(c.transform.cropTop),
                                                          animatedToJson(c.transform.cropRight),
                                                          animatedToJson(c.transform.cropBottom)}},
                                      {"anchor", QJsonArray{animatedToJson(c.transform.anchorX), animatedToJson(c.transform.anchorY)}},
                                      {"flip", QJsonArray{c.transform.flipX, c.transform.flipY}}}},
            {"fades", QJsonArray{qint64(c.fadeIn), qint64(c.fadeOut)}},
            {"audioFades", QJsonArray{qint64(c.audioFadeIn), qint64(c.audioFadeOut)}},
            {"audioDetached", c.audioDetached},
        };
        if (c.link != kNoId)
            o["link"] = qint64(c.link);
        if (c.denoise > 0)
            o["denoise"] = c.denoise;
        if (c.audioFx != AudioEffectParams{}) {
            QJsonArray eq;
            for (double gain : c.audioFx.eq)
                eq.append(gain);
            o["audioFx"] = QJsonObject{{"eq", eq},
                                       {"threshold", c.audioFx.threshold},
                                       {"ratio", c.audioFx.ratio},
                                       {"gainDb", c.audioFx.gainDb}};
        }
        if (c.ducking != Animated(1.0))
            o["ducking"] = animatedToJson(c.ducking);
        if (c.fix != VideoFix{}) {
            QJsonObject fix{{"denoise", c.fix.denoise}, {"lens", c.fix.lens}, {"stabilize", c.fix.stabilize},
                            {"deflicker", c.fix.deflicker}, {"zoom", c.fix.zoom}};
            if (c.fix.motion) {
                QJsonArray frames; // [instante, x, y, giro, brillo]
                for (const FrameMotion& f : c.fix.motion->frames)
                    frames.append(QJsonArray{qint64(f.time), double(f.x), double(f.y), double(f.angle), double(f.luma)});
                fix["motion"] = frames;
            }
            o["fix"] = fix;
        }
        if (c.hasRamp())
            o["speedRamp"] = animatedToJson(c.speedRamp);
        if (c.reverse)
            o["reverse"] = true;
        if (c.freeze)
            o["freeze"] = true;
        if (c.isMulticam())
            o["multicam"] = QJsonObject{{"angle", c.angle}, {"audioAngle", c.audioAngle}};
        if (c.title)
            o["title"] = titleToJson(*c.title);
        if (c.generator)
            o["generator"] = ofxEffectToJson(*c.generator);
        if (c.adjustment)
            o["adjustment"] = true;
        if (c.shape)
            o["shape"] = shapeToJson(*c.shape);
        if (c.sticker)
            o["sticker"] = stickerToJson(*c.sticker);
        if (c.trackMatte != TrackMatte::None)
            o["trackMatte"] = QLatin1String(kTrackMatteNames[int(c.trackMatte)]);
        if (c.motionBlur > 0)
            o["motionBlur"] = c.motionBlur;
        if (c.faces) {
            QJsonObject faces = facesToJson(*c.faces);
            if (!c.faces->skinPath.empty()) {
                const QString path = QString::fromStdString(c.faces->skinPath);
                faces["skin"] = QJsonObject{{"path", QDir::fromNativeSeparators(path)},
                                            {"relativePath", projectDir.relativeFilePath(path)},
                                            {"start", qint64(c.faces->skinStart)}};
            }
            o["faces"] = faces;
        }
        if (c.transitionIn.active()) {
            QJsonObject ti{{"type", QLatin1String(kTransitionNames[int(c.transitionIn.type)])}, {"duration", qint64(c.transitionIn.duration)}};
            if (c.transitionIn.type == TransitionType::Ofx)
                ti["ofx"] = ofxEffectToJson(c.transitionIn.ofx);
            if (c.transitionIn.type == TransitionType::Shader)
                ti["shader"] = QString::fromStdString(c.transitionIn.shader);
            o["transitionIn"] = ti;
        }
        if (!c.color.isIdentity())
            o["color"] = animatedGradeToJson(c.color, projectDir);
        if (!c.ofx.empty()) {
            QJsonArray effects;
            for (const OfxEffect& e : c.ofx)
                effects.append(ofxEffectToJson(e));
            o["ofx"] = effects;
        }
        if (!c.effects.empty()) {
            QJsonArray effects;
            for (const ClipEffect& e : c.effects) {
                QJsonObject params;
                for (const auto& [key, value] : e.params)
                    params[QString::fromStdString(key)] = animatedToJson(value);
                effects.append(QJsonObject{{"type", QString::fromStdString(e.type)}, {"enabled", e.enabled}, {"params", params}});
            }
            o["effects"] = effects;
        }
        if (const QJsonObject animations = animationsToJson(c.animations); !animations.isEmpty())
            o["animations"] = animations;
        if (c.matte.active()) {
            const QString path = QString::fromStdString(c.matte.path);
            o["matte"] = QJsonObject{{"path", QDir::fromNativeSeparators(path)},
                                     {"relativePath", projectDir.relativeFilePath(path)},
                                     {"start", qint64(c.matte.start)},
                                     {"invert", c.matte.invert}};
        }
        if (c.relight.active()) {
            const QString path = QString::fromStdString(c.relight.path);
            const Relight& r = c.relight;
            o["relight"] = QJsonObject{{"path", QDir::fromNativeSeparators(path)},
                                       {"relativePath", projectDir.relativeFilePath(path)},
                                       {"start", qint64(r.start)},
                                       {"enabled", r.enabled},
                                       {"azimuth", r.azimuth},
                                       {"elevation", r.elevation},
                                       {"intensity", r.intensity},
                                       {"relief", r.relief},
                                       {"color", qint64(r.color)}};
        }
        if (!c.pin.keys.empty()) {
            QJsonArray keys;
            for (const PinKey& k : c.pin.keys) {
                QJsonArray corners;
                for (double v : k.corners)
                    corners.append(v);
                keys.append(QJsonObject{{"frame", qint64(k.frame)}, {"corners", corners}});
            }
            o["pin"] = QJsonObject{{"enabled", c.pin.enabled}, {"keys", keys}};
        }
        if (c.chromaKey != ChromaKey{}) {
            const ChromaKey& k = c.chromaKey;
            o["chromaKey"] = QJsonObject{{"enabled", k.enabled},
                                         {"color", argb(k.color)},
                                         {"tolerance", k.tolerance},
                                         {"softness", k.softness},
                                         {"spill", k.spill}};
        }
        if (!c.masks.empty()) {
            QJsonArray masks;
            for (const Mask& m : c.masks)
                masks.append(maskToJson(m));
            o["masks"] = masks;
        }
        if (c.blend != BlendMode::Normal)
            o["blend"] = QLatin1String(kBlendNames[int(c.blend)]);
        clips.append(o);
    }
    return QJsonObject{
        {"id", qint64(t.id)},
        {"name", QString::fromStdString(t.name)},
        {"muted", t.muted},
        {"hidden", t.hidden},
        {"locked", t.locked},
        {"volume", t.volume},
        {"pan", t.pan},
        {"clips", clips},
    };
}

Track trackFromJson(const QJsonObject& o, TrackKind kind, const QDir& projectDir, QStringList& missing)
{
    Track t;
    t.id = Id(o["id"].toInteger());
    t.kind = kind;
    t.name = o["name"].toString().toStdString();
    t.muted = o["muted"].toBool();
    t.hidden = o["hidden"].toBool();
    t.locked = o["locked"].toBool();
    t.volume = o["volume"].toDouble(1.0);
    t.pan = std::clamp(o["pan"].toDouble(0.0), -1.0, 1.0);
    for (const QJsonValue& v : o["clips"].toArray()) {
        const QJsonObject c = v.toObject();
        Clip clip;
        clip.id = Id(c["id"].toInteger());
        clip.mediaId = Id(c["mediaId"].toInteger());
        clip.sequenceId = Id(c["sequenceId"].toInteger());
        clip.start = c["start"].toInteger();
        clip.duration = c["duration"].toInteger();
        clip.sourceIn = c["sourceIn"].toInteger();
        clip.speed = c["speed"].toDouble(1.0);
        clip.speedRamp = c.contains("speedRamp") ? animatedFromJson(c["speedRamp"], clip.speed) : Animated(clip.speed);
        clip.reverse = c["reverse"].toBool();
        clip.freeze = c["freeze"].toBool();
        clip.enabled = c["enabled"].toBool(true);
        // Versión 1: el volumen era un número llamado "gain".
        clip.volume = c.contains("volume") ? animatedFromJson(c["volume"], 1.0) : Animated(c["gain"].toDouble(1.0));
        const QJsonObject tr = c["transform"].toObject();
        clip.transform.x = animatedFromJson(tr["x"], 0.0);
        clip.transform.y = animatedFromJson(tr["y"], 0.0);
        clip.transform.scale = animatedFromJson(tr["scale"], 1.0);
        clip.transform.rotation = animatedFromJson(tr["rotation"], 0.0);
        clip.transform.opacity = animatedFromJson(tr["opacity"], 1.0);
        const QJsonArray crop = tr["crop"].toArray();
        clip.transform.cropLeft = animatedFromJson(crop.at(0), 0.0);
        clip.transform.cropTop = animatedFromJson(crop.at(1), 0.0);
        clip.transform.cropRight = animatedFromJson(crop.at(2), 0.0);
        clip.transform.cropBottom = animatedFromJson(crop.at(3), 0.0);
        const QJsonArray anchor = tr["anchor"].toArray();
        clip.transform.anchorX = animatedFromJson(anchor.at(0), 0.5);
        clip.transform.anchorY = animatedFromJson(anchor.at(1), 0.5);
        clip.transform.flipX = tr["flip"].toArray().at(0).toBool();
        clip.transform.flipY = tr["flip"].toArray().at(1).toBool();
        clip.fadeIn = c["fades"].toArray().at(0).toInteger();
        clip.fadeOut = c["fades"].toArray().at(1).toInteger();
        clip.audioFadeIn = c["audioFades"].toArray().at(0).toInteger();
        clip.audioFadeOut = c["audioFades"].toArray().at(1).toInteger();
        clip.audioDetached = c["audioDetached"].toBool();
        clip.link = Id(std::max<qint64>(0, c["link"].toInteger()));
        if (c.contains("audioFx")) {
            const QJsonObject fx = c["audioFx"].toObject();
            const QJsonArray eq = fx["eq"].toArray();
            for (int i = 0; i < kEqBands; ++i)
                clip.audioFx.eq[size_t(i)] = eq.at(i).toDouble(0.0);
            const AudioEffectParams defaults;
            clip.audioFx.threshold = fx["threshold"].toDouble(defaults.threshold);
            clip.audioFx.ratio = fx["ratio"].toDouble(defaults.ratio);
            clip.audioFx.gainDb = fx["gainDb"].toDouble(0.0);
        }
        if (c.contains("ducking"))
            clip.ducking = animatedFromJson(c["ducking"], 1.0);
        if (c.contains("fix")) {
            const QJsonObject fix = c["fix"].toObject();
            clip.fix.denoise = std::clamp(fix["denoise"].toDouble(), 0.0, 1.0);
            clip.fix.lens = std::clamp(fix["lens"].toDouble(), -0.5, 0.5);
            clip.fix.stabilize = std::clamp(fix["stabilize"].toDouble(), 0.0, 5.0);
            clip.fix.deflicker = std::clamp(fix["deflicker"].toDouble(), 0.0, 1.0);
            clip.fix.zoom = std::clamp(fix["zoom"].toDouble(1.0), 1.0, kMaxStabilizeZoom);
            if (fix.contains("motion")) {
                auto track = std::make_shared<MotionTrack>();
                for (const QJsonValue& v : fix["motion"].toArray()) {
                    const QJsonArray a = v.toArray();
                    track->frames.push_back({a.at(0).toInteger(), float(a.at(1).toDouble()), float(a.at(2).toDouble()),
                                             float(a.at(3).toDouble()), float(a.at(4).toDouble())});
                }
                std::sort(track->frames.begin(), track->frames.end(),
                          [](const FrameMotion& x, const FrameMotion& y) { return x.time < y.time; });
                if (!track->frames.empty())
                    clip.fix.motion = MotionRef(std::shared_ptr<const MotionTrack>(track));
            }
        }
        if (c.contains("multicam") && clip.isCompound()) {
            const QJsonObject mc = c["multicam"].toObject();
            clip.angle = std::max(0, mc["angle"].toInt());
            clip.audioAngle = std::max(-1, mc["audioAngle"].toInt(-1));
        }
        clip.denoise = std::clamp(c["denoise"].toDouble(0.0), 0.0, 1.0);
        if (c.contains("title"))
            clip.title = titleFromJson(c["title"].toObject());
        else if (c.contains("generator"))
            clip.generator = ofxEffectFromJson(c["generator"].toObject());
        else if (c.contains("shape"))
            clip.shape = shapeFromJson(c["shape"].toObject());
        else if (c.contains("sticker"))
            clip.sticker = stickerFromJson(c["sticker"].toObject());
        else
            clip.adjustment = c["adjustment"].toBool();
        clip.trackMatte = enumFromName(c["trackMatte"].toString(), kTrackMatteNames, TrackMatte::None);
        clip.motionBlur = std::clamp(c["motionBlur"].toDouble(0.0), 0.0, kMaxMotionBlur);
        if (c.contains("faces")) {
            clip.faces = facesFromJson(c["faces"].toObject());
            if (c["faces"].toObject().contains("skin")) {
                const QJsonObject m = c["faces"].toObject()["skin"].toObject();
                QString path = m["path"].toString();
                if (!QFileInfo::exists(path)) {
                    const QString relative = projectDir.absoluteFilePath(m["relativePath"].toString());
                    if (QFileInfo::exists(relative))
                        path = QDir::cleanPath(relative);
                    else if (!missing.contains(QDir::toNativeSeparators(path)))
                        missing.append(QDir::toNativeSeparators(path));
                }
                clip.faces->skinPath = QDir::toNativeSeparators(path).toStdString();
                clip.faces->skinStart = m["start"].toInteger();
            }
        }
        if (c.contains("transitionIn")) {
            const QJsonObject ti = c["transitionIn"].toObject();
            clip.transitionIn.type = enumFromName(ti["type"].toString(), kTransitionNames, TransitionType::None);
            clip.transitionIn.duration = ti["duration"].toInteger();
            if (clip.transitionIn.type == TransitionType::Ofx)
                clip.transitionIn.ofx = ofxEffectFromJson(ti["ofx"].toObject());
            if (clip.transitionIn.type == TransitionType::Ofx && clip.transitionIn.ofx.pluginId.empty())
                clip.transitionIn = {};
            if (clip.transitionIn.type == TransitionType::Shader) {
                clip.transitionIn.shader = ti["shader"].toString().toStdString(); // las desconocidas se conservan
                if (clip.transitionIn.shader.empty())
                    clip.transitionIn = {};
            }
        }
        if (c.contains("color"))
            clip.color = animatedGradeFromJson(c["color"].toObject(), projectDir, missing);
        for (const QJsonValue& ev : c["ofx"].toArray()) {
            OfxEffect e = ofxEffectFromJson(ev.toObject());
            if (!e.pluginId.empty() && clip.ofx.size() < kMaxOfxEffects)
                clip.ofx.push_back(std::move(e));
        }
        for (const QJsonValue& ev : c["effects"].toArray()) {
            const QJsonObject o = ev.toObject();
            ClipEffect e;
            e.type = o["type"].toString().toStdString(); // los que no se conocen se conservan
            e.enabled = o["enabled"].toBool(true);
            const QJsonObject params = o["params"].toObject();
            const FxDef* def = findEffect(e.type);
            for (auto it = params.begin(); it != params.end(); ++it) {
                const FxParam* p = def ? def->param(it.key().toStdString()) : nullptr;
                e.params[it.key().toStdString()] = animatedFromJson(it.value(), p ? p->def : 0.0);
            }
            if (!e.type.empty() && clip.effects.size() < kMaxClipEffects)
                clip.effects.push_back(std::move(e));
        }
        clip.animations = animationsFromJson(c["animations"].toObject());
        if (c.contains("matte")) {
            const QJsonObject m = c["matte"].toObject();
            QString path = m["path"].toString();
            if (!QFileInfo::exists(path)) {
                const QString relative = projectDir.absoluteFilePath(m["relativePath"].toString());
                if (QFileInfo::exists(relative))
                    path = QDir::cleanPath(relative);
                else if (!missing.contains(QDir::toNativeSeparators(path)))
                    missing.append(QDir::toNativeSeparators(path));
            }
            clip.matte.path = QDir::toNativeSeparators(path).toStdString();
            clip.matte.start = m["start"].toInteger();
            clip.matte.invert = m["invert"].toBool();
        }
        if (c.contains("relight")) {
            const QJsonObject m = c["relight"].toObject();
            QString path = m["path"].toString();
            if (!QFileInfo::exists(path)) {
                const QString relative = projectDir.absoluteFilePath(m["relativePath"].toString());
                if (QFileInfo::exists(relative))
                    path = QDir::cleanPath(relative);
                else if (!missing.contains(QDir::toNativeSeparators(path)))
                    missing.append(QDir::toNativeSeparators(path));
            }
            Relight& r = clip.relight;
            const Relight def;
            r.path = QDir::toNativeSeparators(path).toStdString();
            r.start = m["start"].toInteger();
            r.enabled = m["enabled"].toBool(true);
            r.azimuth = m["azimuth"].toDouble(def.azimuth);
            r.elevation = std::clamp(m["elevation"].toDouble(def.elevation), kMinRelightElevation, 90.0);
            r.intensity = std::clamp(m["intensity"].toDouble(def.intensity), -1.0, 1.0);
            r.relief = std::clamp(m["relief"].toDouble(def.relief), 0.0, 1.0);
            r.color = std::uint32_t(m["color"].toInteger(qint64(def.color)));
        }
        if (c.contains("pin")) {
            const QJsonObject m = c["pin"].toObject();
            clip.pin.enabled = m["enabled"].toBool(true);
            for (const QJsonValue& kv : m["keys"].toArray()) {
                const QJsonObject ko = kv.toObject();
                const QJsonArray corners = ko["corners"].toArray();
                if (corners.size() != 8)
                    continue;
                PinKey key;
                key.frame = ko["frame"].toInteger();
                for (int i = 0; i < 8; ++i)
                    key.corners[size_t(i)] = corners[i].toDouble();
                clip.pin.keys.push_back(key);
            }
        }
        if (c.contains("chromaKey")) {
            const QJsonObject k = c["chromaKey"].toObject();
            const ChromaKey def;
            clip.chromaKey = {k["enabled"].toBool(), argbFromJson(k["color"], def.color), k["tolerance"].toDouble(def.tolerance),
                              k["softness"].toDouble(def.softness), k["spill"].toDouble(def.spill)};
        }
        // Versión 3: una sola máscara llamada "mask".
        if (c.contains("mask")) {
            Mask m = maskFromJson(c["mask"].toObject());
            if (m.active())
                clip.masks.push_back(m);
        }
        for (const QJsonValue& mv : c["masks"].toArray()) {
            Mask m = maskFromJson(mv.toObject());
            if (m.active() && clip.masks.size() < kMaxMasks)
                clip.masks.push_back(m);
        }
        clip.blend = enumFromName(c["blend"].toString(), kBlendNames, BlendMode::Normal);
        t.clips.push_back(clip);
    }
    return t;
}

} // namespace

// Cada palabra es [inicio µs, fin µs, texto, confianza] para que el archivo no crezca de más.
QJsonObject transcriptToJson(const Transcript& t)
{
    QJsonArray words;
    for (const TranscriptWord& w : t.words)
        words.append(QJsonArray{qint64(w.start), qint64(w.end), QString::fromStdString(w.text),
                                std::round(double(w.probability) * 1000.0) / 1000.0});
    return QJsonObject{{"language", QString::fromStdString(t.language)},
                       {"model", QString::fromStdString(t.model)},
                       {"words", words}};
}

Transcript transcriptFromJson(const QJsonObject& o)
{
    Transcript t;
    t.language = o["language"].toString().toStdString();
    t.model = o["model"].toString().toStdString();
    for (const QJsonValue& v : o["words"].toArray()) {
        const QJsonArray a = v.toArray();
        TranscriptWord w;
        w.start = a.at(0).toInteger();
        w.end = a.at(1).toInteger();
        w.text = a.at(2).toString().toStdString();
        w.probability = float(a.at(3).toDouble(1.0));
        t.words.push_back(std::move(w));
    }
    return t;
}

static QJsonArray markersToJson(const std::vector<Marker>& markers)
{
    QJsonArray list;
    for (const Marker& m : markers)
        list.append(QJsonArray{qint64(m.frame), QString::fromStdString(m.label), argb(m.color)});
    return list;
}

static std::vector<Marker> markersFromJson(const QJsonValue& v)
{
    std::vector<Marker> markers;
    for (const QJsonValue& e : v.toArray()) {
        const QJsonArray a = e.toArray();
        markers.push_back({a.at(0).toInteger(), a.at(1).toString().toStdString(), argbFromJson(a.at(2), 0xFFFFC266)});
    }
    std::sort(markers.begin(), markers.end(), [](const Marker& a, const Marker& b) { return a.frame < b.frame; });
    return markers;
}

static QJsonArray rangeToJson(const WorkRange& r)
{
    return {qint64(r.in), qint64(r.out)};
}

static WorkRange rangeFromJson(const QJsonValue& v)
{
    const QJsonArray a = v.toArray();
    WorkRange r{std::max<FramePos>(-1, a.at(0).toInteger(-1)), std::max<FramePos>(-1, a.at(1).toInteger(-1))};
    return r.in >= 0 && r.out >= 0 && r.out <= r.in ? WorkRange{} : r;
}

QByteArray serializeProject(const Project& p, const QString& projectFilePath)
{
    const QDir projectDir = QFileInfo(projectFilePath).absoluteDir();

    QJsonArray media;
    for (const MediaItem& m : p.media) {
        const QString path = QString::fromStdString(m.path);
        media.append(QJsonObject{
            {"id", qint64(m.id)},
            {"path", QDir::fromNativeSeparators(path)},
            {"relativePath", projectDir.relativeFilePath(path)},
            {"name", QString::fromStdString(m.name)},
            {"duration", qint64(m.duration)},
            {"hasVideo", m.hasVideo},
            {"hasAudio", m.hasAudio},
            {"width", m.width},
            {"height", m.height},
            {"frameRate", m.frameRate},
            {"isStill", m.isStill},
        });
        if (!m.tags.empty()) {
            QJsonArray tags;
            for (const std::string& t : m.tags)
                tags.append(QString::fromStdString(t));
            QJsonObject o = media.last().toObject();
            o["tags"] = tags;
            media.replace(media.size() - 1, o);
        }
        if (!m.contentTags.empty()) {
            QJsonArray tags;
            for (const std::string& t : m.contentTags)
                tags.append(QString::fromStdString(t));
            QJsonObject o = media.last().toObject();
            o["contentTags"] = tags;
            media.replace(media.size() - 1, o);
        }
        if (m.transcript) {
            QJsonObject o = media.last().toObject();
            o["transcript"] = transcriptToJson(*m.transcript);
            media.replace(media.size() - 1, o);
        }
    }
    QJsonArray video, audio;
    for (const Track& t : p.videoTracks)
        video.append(trackToJson(t, projectDir));
    for (const Track& t : p.audioTracks)
        audio.append(trackToJson(t, projectDir));
    QJsonArray sequences;
    for (const Sequence& seq : p.sequences) {
        QJsonArray sv, sa;
        for (const Track& t : seq.videoTracks)
            sv.append(trackToJson(t, projectDir));
        for (const Track& t : seq.audioTracks)
            sa.append(trackToJson(t, projectDir));
        sequences.append(QJsonObject{{"id", qint64(seq.id)},
                                     {"name", QString::fromStdString(seq.name)},
                                     {"videoTracks", sv},
                                     {"audioTracks", sa},
                                     {"markers", markersToJson(seq.markers)},
                                     {"range", rangeToJson(seq.range)}});
    }
    QJsonArray path;
    for (Id id : p.sequencePath)
        path.append(qint64(id));

    const QJsonObject root{
        {"format", kFormatName},
        {"version", kProjectFormatVersion},
        {"application", QStringLiteral("Nova MovixStudio %1").arg(QCoreApplication::applicationVersion())},
        {"settings",
         QJsonObject{
             {"width", p.settings.width},
             {"height", p.settings.height},
             {"frameRate", QJsonObject{{"num", qint64(p.settings.frameRate.num)}, {"den", qint64(p.settings.frameRate.den)}}},
             {"sampleRate", p.settings.sampleRate},
             {"channels", p.settings.channels},
             {"colorMode", QLatin1String(kColorModeNames[int(p.settings.colorMode)])},
             {"linearLight", p.settings.linearLight},
         }},
        {"nextId", qint64(p.nextId)},
        {"media", media},
        {"videoTracks", video},
        {"audioTracks", audio},
        {"markers", markersToJson(p.markers)},
        {"range", rangeToJson(p.range)},
        {"masterVolume", p.masterVolume},
        // Las pistas de arriba son las de la secuencia activa; el resto, en "sequences".
        {"activeSequence", QJsonObject{{"id", qint64(p.activeSequence)}, {"name", QString::fromStdString(p.activeName)}}},
        {"mainSequence", qint64(p.mainSequence)},
        {"sequencePath", path},
        {"sequences", sequences},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

LoadResult deserializeProject(const QByteArray& json, const QString& projectFilePath)
{
    LoadResult result;
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (doc.isNull() || !doc.isObject()) {
        result.error = QCoreApplication::translate("ProjectFile", "El archivo no es un proyecto válido (%1).").arg(parseError.errorString());
        return result;
    }
    const QJsonObject root = doc.object();
    if (root["format"].toString() != kFormatName) {
        result.error = QCoreApplication::translate("ProjectFile", "El archivo no es un proyecto de Nova MovixStudio.");
        return result;
    }
    result.version = root["version"].toInt();
    if (result.version > kProjectFormatVersion) {
        result.error = QCoreApplication::translate("ProjectFile", "El proyecto se creó con una versión más reciente de Nova MovixStudio.");
        return result;
    }

    Project p;
    const QJsonObject s = root["settings"].toObject();
    p.settings.width = s["width"].toInt(1920);
    p.settings.height = s["height"].toInt(1080);
    p.settings.frameRate.num = s["frameRate"].toObject()["num"].toInteger(30);
    p.settings.frameRate.den = s["frameRate"].toObject()["den"].toInteger(1);
    p.settings.sampleRate = s["sampleRate"].toInt(48000);
    p.settings.channels = s["channels"].toInt(2);
    p.settings.colorMode = enumFromName(s["colorMode"].toString(), kColorModeNames, ColorMode::SDR);
    p.settings.linearLight = s["linearLight"].toBool(false);
    p.nextId = Id(root["nextId"].toInteger(1));

    const QDir projectDir = QFileInfo(projectFilePath).absoluteDir();
    for (const QJsonValue& v : root["media"].toArray()) {
        const QJsonObject o = v.toObject();
        MediaItem m;
        m.id = Id(o["id"].toInteger());
        QString path = o["path"].toString();
        if (!QFileInfo::exists(path)) {
            const QString relative = projectDir.absoluteFilePath(o["relativePath"].toString());
            if (QFileInfo::exists(relative))
                path = QDir::cleanPath(relative);
            else
                result.missingMedia.append(QDir::toNativeSeparators(path));
        }
        m.path = QDir::toNativeSeparators(path).toStdString();
        m.name = o["name"].toString().toStdString();
        m.duration = o["duration"].toInteger();
        m.hasVideo = o["hasVideo"].toBool();
        m.hasAudio = o["hasAudio"].toBool();
        m.width = o["width"].toInt();
        m.height = o["height"].toInt();
        m.frameRate = o["frameRate"].toDouble();
        m.isStill = o["isStill"].toBool();
        {
            std::vector<std::string> tags;
            for (const QJsonValue& t : o["tags"].toArray())
                tags.push_back(t.toString().toStdString());
            m.tags = cleanTags(tags);
        }
        {
            std::vector<std::string> tags;
            for (const QJsonValue& t : o["contentTags"].toArray())
                tags.push_back(t.toString().toStdString());
            m.contentTags = cleanTags(tags);
        }
        if (o.contains("transcript"))
            m.transcript = std::make_shared<const Transcript>(transcriptFromJson(o["transcript"].toObject()));
        p.media.push_back(m);
    }
    for (const QJsonValue& v : root["videoTracks"].toArray())
        p.videoTracks.push_back(trackFromJson(v.toObject(), TrackKind::Video, projectDir, result.missingMedia));
    for (const QJsonValue& v : root["audioTracks"].toArray())
        p.audioTracks.push_back(trackFromJson(v.toObject(), TrackKind::Audio, projectDir, result.missingMedia));
    p.markers = markersFromJson(root["markers"]);
    p.range = rangeFromJson(root["range"]);
    p.masterVolume = std::clamp(root["masterVolume"].toDouble(1.0), 0.0, 4.0);
    for (const QJsonValue& v : root["sequences"].toArray()) {
        const QJsonObject o = v.toObject();
        Sequence seq;
        seq.id = Id(o["id"].toInteger());
        seq.name = o["name"].toString().toStdString();
        for (const QJsonValue& t : o["videoTracks"].toArray())
            seq.videoTracks.push_back(trackFromJson(t.toObject(), TrackKind::Video, projectDir, result.missingMedia));
        for (const QJsonValue& t : o["audioTracks"].toArray())
            seq.audioTracks.push_back(trackFromJson(t.toObject(), TrackKind::Audio, projectDir, result.missingMedia));
        seq.markers = markersFromJson(o["markers"]);
        seq.range = rangeFromJson(o["range"]);
        p.sequences.push_back(std::move(seq));
    }
    if (root.contains("activeSequence")) {
        const QJsonObject active = root["activeSequence"].toObject();
        p.activeSequence = Id(active["id"].toInteger());
        p.activeName = active["name"].toString().toStdString();
        p.mainSequence = Id(root["mainSequence"].toInteger());
        for (const QJsonValue& v : root["sequencePath"].toArray())
            p.sequencePath.push_back(Id(v.toInteger()));
    } else { // versiones 1 a 3: solo la principal
        p.mainSequence = p.activeSequence = p.newId();
        p.activeName = "Principal";
    }

    // Los vínculos comparten numeración con los ids: uno fuera de rango chocaría con los nuevos.
    p.forEachTrack([&](Track& t) {
        for (Clip& c : t.clips)
            if (c.link >= p.nextId)
                c.link = kNoId;
    });

    std::string why;
    if (!p.validate(&why)) {
        result.error = QCoreApplication::translate("ProjectFile", "El proyecto está dañado: %1").arg(QString::fromStdString(why));
        return result;
    }
    result.project = std::move(p);
    return result;
}

bool saveProjectFile(const Project& project, const QString& path, QString* error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    file.write(serializeProject(project, path));
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }
    return true;
}

LoadResult loadProjectFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        LoadResult r;
        r.error = QCoreApplication::translate("ProjectFile", "No se pudo abrir el proyecto: %1").arg(file.errorString());
        return r;
    }
    return deserializeProject(file.readAll(), path);
}

} // namespace movix::core
