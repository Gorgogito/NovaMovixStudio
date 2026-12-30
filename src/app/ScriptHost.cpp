#include "ScriptHost.h"

#include "core/ClipEffects.h"
#include "core/Edits.h"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QRegularExpression>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

using namespace movix::core;

namespace movix::app {

namespace {

std::vector<Id> toIds(const QVariant& v)
{
    std::vector<Id> ids;
    if (v.canConvert<QVariantList>() && v.typeId() != QMetaType::Double && v.typeId() != QMetaType::QString) {
        for (const QVariant& x : v.toList())
            if (x.toDouble() > 0)
                ids.push_back(Id(x.toDouble()));
    } else if (v.toDouble() > 0) {
        ids.push_back(Id(v.toDouble()));
    }
    return ids;
}

} // namespace

// --- Lista de scripts ---

ScriptInfo scriptInfo(const QString& path, const QString& code)
{
    ScriptInfo info;
    info.path = path;
    info.builtin = path.startsWith(QLatin1Char(':'));
    info.name = QFileInfo(path).completeBaseName();
    static const QRegularExpression tag(QStringLiteral(R"(^\s*//\s*@(name|description)\s+(.+?)\s*$)"), QRegularExpression::MultilineOption);
    for (auto it = tag.globalMatch(code); it.hasNext();) {
        const auto m = it.next();
        (m.captured(1) == QLatin1String("name") ? info.name : info.description) = m.captured(2);
    }
    return info;
}

std::vector<ScriptInfo> listScripts(const QString& userDir)
{
    std::vector<ScriptInfo> out;
    for (const QString& dirPath : {QStringLiteral(":/scripts"), userDir}) {
        if (dirPath.isEmpty())
            continue;
        const QDir dir(dirPath);
        for (const QFileInfo& f : dir.entryInfoList({QStringLiteral("*.js")}, QDir::Files, QDir::Name | QDir::IgnoreCase)) {
            QFile file(f.filePath());
            if (file.open(QIODevice::ReadOnly))
                out.push_back(scriptInfo(f.filePath(), QString::fromUtf8(file.readAll())));
        }
    }
    return out;
}

// --- Ejecución ---

namespace {

QString assistantHelpers()
{
    QFile f(QStringLiteral(":/asistente/ayudas.js"));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

// Con `assistant`, el código ve las funciones de ayudas.js en lugar de `movix`.
ScriptResult run(const QString& code, Project& project, FramePos playhead, const std::vector<Id>& selection, int timeoutMs,
                 AssistantResult* assistant)
{
    ScriptResult result;
    QJSEngine engine;
    engine.installExtensions(QJSEngine::ConsoleExtension); // console.log → registro de Qt
    ScriptApi api(project, playhead, selection);
    QJSEngine::setObjectOwnership(&api, QJSEngine::CppOwnership);
    QJSValue out = engine.newObject();
    if (assistant) {
        for (const char* key : {"steps", "say", "after"})
            out.setProperty(QLatin1String(key), engine.newArray());
        const QJSValue setup = engine.evaluate(assistantHelpers(), QStringLiteral("ayudas.js"));
        const QJSValue ready = setup.isCallable() ? setup.call({engine.newQObject(&api), out, engine.globalObject()}) : setup;
        if (!setup.isCallable() || ready.isError()) {
            result.error = QStringLiteral("ayudas.js: ") + ready.toString();
            return result;
        }
    } else {
        engine.globalObject().setProperty(QStringLiteral("movix"), engine.newQObject(&api));
    }

    // Vigilante: un bucle infinito no debe colgar el editor.
    std::mutex mutex;
    std::condition_variable done;
    bool finished = false, timedOut = false;
    std::thread watchdog([&] {
        std::unique_lock lock(mutex);
        if (!done.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return finished; })) {
            timedOut = true;
            engine.setInterrupted(true);
        }
    });
    const QJSValue value = engine.evaluate(code, QStringLiteral("script.js"));
    {
        std::lock_guard lock(mutex);
        finished = true;
    }
    done.notify_all();
    watchdog.join();

    result.log = api.logLines();
    if (assistant) {
        assistant->steps = out.property(QStringLiteral("steps")).toVariant().toStringList();
        assistant->say = out.property(QStringLiteral("say")).toVariant().toStringList();
        assistant->after = out.property(QStringLiteral("after")).toVariant().toStringList();
        if (!value.isError() && value.isString())
            result.log = {value.toString()}; // el resultado del programa (describeForAssistant)
    }
    if (timedOut) {
        result.error = QCoreApplication::translate("ScriptHost", "El script tardó más de %1 s y se detuvo.").arg(timeoutMs / 1000.0);
        return result;
    }
    if (value.isError()) {
        result.error = QCoreApplication::translate("ScriptHost", "Línea %1: %2").arg(value.property(QStringLiteral("lineNumber")).toInt()).arg(value.toString());
        return result;
    }
    result.ok = true;
    result.changed = api.changed();
    return result;
}

} // namespace

ScriptResult runScript(const QString& code, Project& project, FramePos playhead, const std::vector<Id>& selection, int timeoutMs)
{
    return run(code, project, playhead, selection, timeoutMs, nullptr);
}

AssistantResult runAssistant(const QString& code, Project& project, FramePos playhead, const std::vector<Id>& selection, int timeoutMs)
{
    AssistantResult result;
    // En su propio bloque: el código puede declarar nombres como los de las funciones (`const color = …`).
    result.script = run(QStringLiteral("\"use strict\";{") + code + QStringLiteral("\n}"), project, playhead, selection, timeoutMs, &result);
    return result;
}

QString describeForAssistant(const Project& project, FramePos playhead, const std::vector<Id>& selection)
{
    Project copy = project;
    AssistantResult out;
    const ScriptResult r = run(QStringLiteral("describe()"), copy, playhead, selection, 5000, &out);
    return r.ok && !r.log.isEmpty() ? r.log.first() : QString();
}

// --- API ---

ScriptApi::ScriptApi(Project& project, FramePos playhead, std::vector<Id> selection)
    : m_p(project), m_playhead(playhead), m_selection(std::move(selection))
{
}

QVariantMap ScriptApi::clipMap(const Clip& c, const Track& t) const
{
    const MediaItem* m = c.isGenerated() ? nullptr : m_p.findMedia(c.mediaId);
    return {
        {"id", double(c.id)},
        {"trackId", double(t.id)},
        {"start", double(c.start)},
        {"duration", double(c.duration)},
        {"end", double(c.end())},
        {"mediaId", double(c.mediaId)},
        {"name", c.title ? QString::fromStdString(c.title->text)
                 : c.isCompound() ? QString::fromStdString(m_p.sequenceName(c.sequenceId))
                 : m ? QString::fromStdString(m->name) : QString()},
        {"enabled", c.enabled},
        {"speed", c.speed},
        {"sourceIn", double(c.sourceIn) / double(kUsPerSecond)},
        {"isTitle", c.title.has_value()},
        {"isCompound", c.isCompound()},
        {"isStill", m && m->isStill},
        {"graded", !c.color.isIdentity()},
        {"volume", c.volume.value},
        {"opacity", c.transform.opacity.value},
    };
}

QVariantMap ScriptApi::info() const
{
    QVariantList sel;
    for (Id id : m_selection)
        if (m_p.findClip(id))
            sel.append(double(id));
    const auto& s = m_p.settings;
    return {{"width", s.width},          {"height", s.height}, {"fps", s.frameRate.value()}, {"duration", double(m_p.duration())},
            {"playhead", double(m_playhead)}, {"selection", sel}};
}

QVariantList ScriptApi::tracks() const
{
    QVariantList out;
    for (const auto* list : {&m_p.videoTracks, &m_p.audioTracks}) {
        for (const Track& t : *list) {
            QVariantList clips;
            for (const Clip& c : t.clips)
                clips.append(clipMap(c, t));
            out.append(QVariantMap{{"id", double(t.id)},
                                   {"kind", t.kind == TrackKind::Video ? QStringLiteral("video") : QStringLiteral("audio")},
                                   {"name", QString::fromStdString(t.name)},
                                   {"muted", t.muted},
                                   {"hidden", t.hidden},
                                   {"locked", t.locked},
                                   {"clips", clips}});
        }
    }
    return out;
}

QVariant ScriptApi::clip(double clipId) const
{
    const Track* t = m_p.trackOfClip(Id(clipId));
    const Clip* c = m_p.findClip(Id(clipId));
    return c && t ? QVariant(clipMap(*c, *t)) : QVariant();
}

QVariantList ScriptApi::media() const
{
    QVariantList out;
    for (const MediaItem& m : m_p.media)
        out.append(QVariantMap{{"id", double(m.id)},
                               {"name", QString::fromStdString(m.name)},
                               {"path", QString::fromStdString(m.path)},
                               {"duration", double(m.duration) / double(kUsPerSecond)},
                               {"isStill", m.isStill},
                               {"hasVideo", m.hasVideo},
                               {"hasAudio", m.hasAudio}});
    return out;
}

QVariantList ScriptApi::markers() const
{
    QVariantList out;
    for (const Marker& m : m_p.markers)
        out.append(QVariantMap{{"frame", double(m.frame)}, {"label", QString::fromStdString(m.label)}});
    return out;
}

double ScriptApi::secondsToFrames(double seconds) const
{
    return double(m_p.settings.timeToFrame(TimeUs(std::llround(seconds * kUsPerSecond))));
}

double ScriptApi::framesToSeconds(double frames) const
{
    return double(m_p.settings.frameToTime(FramePos(frames))) / double(kUsPerSecond);
}

double ScriptApi::split(double clipId, double frame)
{
    const Id id = edit::splitClip(m_p, Id(clipId), FramePos(frame));
    mark(id != kNoId);
    return id == kNoId ? -1 : double(id);
}

QVariantList ScriptApi::splitAll(double frame)
{
    QVariantList out;
    for (Id id : edit::splitAt(m_p, FramePos(frame)))
        out.append(double(id));
    mark(!out.isEmpty());
    return out;
}

bool ScriptApi::remove(const QVariant& clipIds, bool ripple)
{
    return mark(edit::deleteClips(m_p, toIds(clipIds), ripple));
}

bool ScriptApi::move(const QVariant& clipIds, double delta, int trackOffset)
{
    return mark(edit::moveClips(m_p, toIds(clipIds), FramePos(delta), trackOffset));
}

double ScriptApi::trim(double clipId, const QString& edge, double frame)
{
    const auto applied = edit::trimClip(m_p, Id(clipId), edge == QLatin1String("start") ? edit::Edge::Start : edit::Edge::End,
                                        FramePos(frame));
    mark(applied.has_value());
    return applied ? double(*applied) : -1;
}

double ScriptApi::place(double mediaId, double trackId, double frame, double durationFrames)
{
    const Id id = edit::placeClip(m_p, Id(trackId), Id(mediaId), FramePos(frame), 0, FramePos(durationFrames));
    mark(id != kNoId);
    return id == kNoId ? -1 : double(id);
}

double ScriptApi::addTitle(const QString& text, double frame, double durationFrames, double trackId)
{
    Id target = trackId > 0 ? Id(trackId) : kNoId;
    const FramePos at = FramePos(frame), duration = std::max<FramePos>(1, FramePos(durationFrames));
    if (target == kNoId) { // la pista de video superior si está libre; si no, una nueva encima
        const Track& top = m_p.videoTracks.back();
        const bool free = std::none_of(top.clips.begin(), top.clips.end(), [&](const Clip& c) { return c.start < at + duration && c.end() > at; });
        target = free && !top.locked ? top.id : edit::addTrack(m_p, TrackKind::Video);
    }
    TitleStyle style;
    style.text = text.toStdString();
    const Id id = edit::placeTitle(m_p, target, at, duration, style);
    mark(id != kNoId);
    return id == kNoId ? -1 : double(id);
}

double ScriptApi::addTrack(const QString& kind)
{
    mark(true);
    return double(edit::addTrack(m_p, kind == QLatin1String("audio") ? TrackKind::Audio : TrackKind::Video));
}

bool ScriptApi::addMarker(double frame, const QString& label)
{
    return mark(edit::addMarkers(m_p, {FramePos(frame)}, label.toStdString()) > 0);
}

bool ScriptApi::removeMarker(double frame)
{
    return mark(edit::removeMarker(m_p, FramePos(frame)));
}

double ScriptApi::removeRanges(const QVariantList& ranges)
{
    std::vector<FrameRange> list;
    for (const QVariant& r : ranges) {
        const QVariantList pair = r.toList();
        if (pair.size() == 2)
            list.push_back({FramePos(pair[0].toDouble()), FramePos(pair[1].toDouble())});
    }
    const FramePos removed = edit::removeRanges(m_p, std::move(list));
    mark(removed > 0);
    return double(removed);
}

bool ScriptApi::set(double clipId, const QString& property, const QVariant& value)
{
    const Id id = Id(clipId);
    const Clip* c = m_p.findClip(id);
    if (!c)
        return false;
    static const std::pair<const char*, edit::Property> kProps[] = {
        {"volume", edit::Property::Volume}, {"opacity", edit::Property::Opacity},   {"scale", edit::Property::Scale},
        {"x", edit::Property::PositionX},   {"y", edit::Property::PositionY},       {"rotation", edit::Property::Rotation},
        {"anchorX", edit::Property::AnchorX}, {"anchorY", edit::Property::AnchorY},
    };
    for (const auto& [name, prop] : kProps)
        if (property == QLatin1String(name))
            return mark(edit::setProperty(m_p, id, prop, 0, value.toDouble()));
    if (property == QLatin1String("speed"))
        return mark(edit::setClipSpeed(m_p, id, value.toDouble()));
    if (property == QLatin1String("enabled"))
        return mark(edit::setClipEnabled(m_p, id, value.toBool()));
    if (property == QLatin1String("text") && c->title) {
        TitleStyle style = *c->title;
        style.text = value.toString().toStdString();
        return mark(edit::setTitleStyle(m_p, id, style));
    }
    return false;
}

Clip* ScriptApi::editable(double clipId)
{
    const auto loc = m_p.locateClip(Id(clipId));
    return loc.track && !loc.track->locked ? loc.clip() : nullptr;
}

double ScriptApi::trimRipple(double clipId, const QString& edge, double frame)
{
    const auto applied = edit::trimClips(m_p, Id(clipId), edge == QLatin1String("start") ? edit::Edge::Start : edit::Edge::End, FramePos(frame),
                                         edit::TrimMode::Ripple, true);
    mark(applied.has_value());
    return applied ? double(*applied) : -1;
}

QVariantList ScriptApi::linked(const QVariant& clipIds) const
{
    QVariantList out;
    for (Id id : edit::withLinked(m_p, toIds(clipIds)))
        out.append(double(id));
    return out;
}

QVariantList ScriptApi::copy(const QVariant& clipIds, double frame)
{
    QVariantList out;
    for (Id id : edit::pasteClips(m_p, edit::copyClips(m_p, toIds(clipIds)), FramePos(frame)))
        out.append(double(id));
    mark(!out.isEmpty());
    return out;
}

bool ScriptApi::fade(double clipId, double framesIn, double framesOut)
{
    return editable(clipId) && mark(edit::setFades(m_p, Id(clipId), FramePos(framesIn), FramePos(framesOut)));
}

bool ScriptApi::audioFade(double clipId, double framesIn, double framesOut)
{
    return editable(clipId) && mark(edit::setAudioFades(m_p, Id(clipId), FramePos(framesIn), FramePos(framesOut)));
}

bool ScriptApi::transition(double clipId, const QString& type, double frames)
{
    static const std::pair<const char*, TransitionType> kTypes[] = {
        {"none", TransitionType::None},           {"dissolve", TransitionType::Dissolve},   {"black", TransitionType::DipToBlack},
        {"wipeLeft", TransitionType::WipeLeft},   {"wipeRight", TransitionType::WipeRight}, {"pushLeft", TransitionType::PushLeft},
        {"pushRight", TransitionType::PushRight}, {"slideLeft", TransitionType::SlideLeft},
    };
    for (const auto& [name, value] : kTypes)
        if (type == QLatin1String(name))
            return mark(edit::setTransition(m_p, Id(clipId), value, FramePos(frames)));
    return false;
}

bool ScriptApi::color(double clipId, const QVariantMap& values)
{
    const Clip* c = editable(clipId);
    if (!c)
        return false;
    static const std::pair<const char*, double ColorGrade::*> kFields[] = {
        {"exposure", &ColorGrade::exposure},       {"contrast", &ColorGrade::contrast}, {"saturation", &ColorGrade::saturation},
        {"vibrance", &ColorGrade::vibrance},       {"temperature", &ColorGrade::temperature}, {"tint", &ColorGrade::tint},
        {"highlights", &ColorGrade::highlights},   {"shadows", &ColorGrade::shadows},   {"whites", &ColorGrade::whites},
        {"blacks", &ColorGrade::blacks},
    };
    AnimatedGrade grade = c->color; // con color animado, en todos sus keyframes
    for (auto it = values.begin(); it != values.end(); ++it) {
        const auto* field = std::find_if(std::begin(kFields), std::end(kFields), [&](const auto& f) { return it.key() == QLatin1String(f.first); });
        if (field == std::end(kFields))
            return false;
        grade.value.*(field->second) = it.value().toDouble();
        for (GradeKey& k : grade.keys)
            k.grade.*(field->second) = it.value().toDouble();
    }
    return mark(edit::setAnimatedGrade(m_p, Id(clipId), grade));
}

QVariantList ScriptApi::effects() const
{
    QVariantList out;
    for (const FxDef& d : effectCatalog()) {
        QStringList params;
        for (const FxParam& p : d.params)
            params.append(QString::fromStdString(p.key));
        out.append(QVariantMap{{"id", QString::fromStdString(d.id)}, {"name", QString::fromStdString(d.name)}, {"params", params}});
    }
    return out;
}

bool ScriptApi::effect(double clipId, const QString& id, const QVariantMap& params)
{
    const Clip* c = editable(clipId);
    if (!c)
        return false;
    const auto it = std::find_if(c->effects.begin(), c->effects.end(), [&](const ClipEffect& e) { return e.type == id.toStdString(); });
    const bool had = it != c->effects.end();
    const int index = had ? int(it - c->effects.begin()) : edit::addEffect(m_p, Id(clipId), id.toStdString());
    if (index < 0)
        return false;
    mark(!had);
    for (auto p = params.begin(); p != params.end(); ++p)
        mark(edit::setEffectParam(m_p, Id(clipId), index, p.key().toStdString(), p.value().toDouble()));
    return true;
}

bool ScriptApi::removeEffects(double clipId)
{
    bool any = false;
    for (const Clip* c = editable(clipId); c && !c->effects.empty() && edit::removeEffect(m_p, Id(clipId), 0); c = editable(clipId))
        any = true;
    return mark(any);
}

bool ScriptApi::titleStyle(double clipId, const QVariantMap& values)
{
    const Clip* c = editable(clipId);
    if (!c || !c->title)
        return false;
    TitleStyle style = *c->title;
    static const char* const kAnimations[] = {"none", "fade", "slideUp", "slideDown", "slideLeft", "slideRight", "zoom", "typewriter"};
    for (auto it = values.begin(); it != values.end(); ++it) {
        const QString& key = it.key();
        const QVariant& v = it.value();
        if (key == QLatin1String("color") || key == QLatin1String("background") || key == QLatin1String("outlineColor")) {
            const QColor color(v.toString());
            if (!color.isValid())
                return false;
            (key == QLatin1String("color") ? style.color : key == QLatin1String("background") ? style.background : style.outlineColor) = color.rgba();
        } else if (key == QLatin1String("animIn") || key == QLatin1String("animOut")) {
            const auto* a = std::find_if(std::begin(kAnimations), std::end(kAnimations), [&](const char* n) { return v.toString() == QLatin1String(n); });
            if (a == std::end(kAnimations))
                return false;
            (key == QLatin1String("animIn") ? style.animIn : style.animOut) = TextAnimation(a - std::begin(kAnimations));
        } else if (key == QLatin1String("size"))
            style.size = std::clamp(v.toDouble(), 0.01, 1.0);
        else if (key == QLatin1String("outline"))
            style.outline = std::clamp(v.toDouble(), 0.0, 1.0);
        else if (key == QLatin1String("bold"))
            style.bold = v.toBool();
        else if (key == QLatin1String("italic"))
            style.italic = v.toBool();
        else
            return false;
    }
    mark(edit::setTitleStyle(m_p, Id(clipId), style));
    return true;
}

bool ScriptApi::reverse(double clipId, bool on)
{
    return mark(edit::setReverse(m_p, Id(clipId), on));
}

bool ScriptApi::flip(double clipId, bool horizontal, bool vertical)
{
    return editable(clipId) && mark(edit::setClipFlip(m_p, Id(clipId), horizontal, vertical));
}

double ScriptApi::freeze(double clipId, double frame, double frames)
{
    const Id id = edit::freezeFrame(m_p, Id(clipId), FramePos(frame), FramePos(frames));
    mark(id != kNoId);
    return id == kNoId ? -1 : double(id);
}

void ScriptApi::log(const QString& text)
{
    m_log.append(text);
}

} // namespace movix::app
