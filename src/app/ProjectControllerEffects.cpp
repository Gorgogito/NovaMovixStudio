// Efectos propios del controlador del proyecto: catálogo y efectos de cada clip.
#include "ProjectController.h"

#include "EffectNames.h"
#include "core/ClipEffects.h"
#include "core/Edits.h"

using namespace movix;
using namespace movix::core;

namespace {

QString interpolationName(Interpolation i)
{
    return i == Interpolation::Hold ? QStringLiteral("hold") : i == Interpolation::Smooth ? QStringLiteral("smooth") : QStringLiteral("linear");
}

// Fotograma del clip en el cabezal (dentro del clip).
FramePos clipRel(const Clip& c, FramePos playhead)
{
    return std::clamp<FramePos>(playhead - c.start, 0, std::max<FramePos>(0, c.duration - 1));
}

QString effectName(const std::string& type)
{
    const FxDef* def = findEffect(type);
    return QString::fromStdString(def ? def->name : type);
}

} // namespace

QVariantList ProjectController::effectCatalog() const
{
    QVariantList out;
    for (const FxDef& d : core::effectCatalog())
        out.append(QVariantMap{{"id", QString::fromStdString(d.id)},
                               {"name", QString::fromStdString(d.name)},
                               {"category", QString::fromStdString(d.category)}});
    return out;
}

QVariantList ProjectController::clipEffects(qint64 clipId) const
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return {};
    const FramePos rel = clipRel(*c, m_player->positionFrame());
    QVariantList out;
    for (const ClipEffect& e : c->effects) {
        const FxDef* def = findEffect(e.type);
        QVariantList params;
        if (def) {
            for (const FxParam& p : def->params) {
                const auto it = e.params.find(p.key);
                const Animated a = it == e.params.end() ? Animated(p.def) : it->second;
                bool prev = false, next = false;
                for (const Keyframe& k : a.keys) {
                    prev = prev || k.frame < rel;
                    next = next || k.frame > rel;
                }
                const Keyframe* here = a.keyAt(rel);
                const bool color = p.kind == FxParamKind::Color;
                params.append(QVariantMap{
                    {"key", QString::fromStdString(p.key)},
                    {"name", QString::fromStdString(p.name)},
                    {"kind", color ? QStringLiteral("color") : p.kind == FxParamKind::Toggle ? QStringLiteral("toggle")
                                                                                              : QStringLiteral("number")},
                    {"value", color ? QVariant(app::colorName(std::uint32_t(a.at(rel)))) : QVariant(a.at(rel))},
                    {"defaultValue", color ? QVariant(app::colorName(std::uint32_t(p.def))) : QVariant(p.def)},
                    {"min", p.min},
                    {"max", p.max},
                    {"decimals", p.decimals},
                    {"animated", a.isAnimated()},
                    {"keyHere", here != nullptr},
                    {"interp", here ? interpolationName(here->interp) : QString()},
                    {"hasPrev", prev},
                    {"hasNext", next}});
            }
        }
        out.append(QVariantMap{{"type", QString::fromStdString(e.type)},
                               {"name", effectName(e.type)},
                               {"known", def != nullptr},
                               {"enabled", e.enabled},
                               {"params", params}});
    }
    return out;
}

bool ProjectController::addClipEffect(qint64 clipId, const QString& type)
{
    return apply(tr("Añadir efecto «%1»").arg(effectName(type.toStdString())),
                 [&](Project& p) { return edit::addEffect(p, Id(clipId), type.toStdString()) >= 0; });
}

void ProjectController::removeClipEffect(qint64 clipId, int index)
{
    apply(tr("Quitar efecto"), [&](Project& p) { return edit::removeEffect(p, Id(clipId), index); });
}

void ProjectController::setClipEffectEnabled(qint64 clipId, int index, bool enabled)
{
    apply(enabled ? tr("Activar efecto") : tr("Desactivar efecto"),
          [&](Project& p) { return edit::setEffectEnabled(p, Id(clipId), index, enabled); });
}

void ProjectController::moveClipEffect(qint64 clipId, int from, int to)
{
    apply(tr("Reordenar efectos"), [&](Project& p) { return edit::moveEffect(p, Id(clipId), from, to); });
}

void ProjectController::setClipEffectParam(qint64 clipId, int index, const QString& key, const QVariant& value)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    double v = 0.0;
    if (value.typeId() == QMetaType::QString) { // un color
        const std::uint32_t argb = app::colorValue(value, 0);
        if (argb == 0)
            return;
        v = double(argb);
    } else {
        v = value.toDouble();
    }
    const FramePos rel = clipRel(*c, m_player->positionFrame());
    // Arrastrar un deslizador es un solo paso de deshacer.
    apply(tr("Ajustar efecto"), [&](Project& p) { return edit::setEffectParam(p, Id(clipId), index, key.toStdString(), v, rel); },
          QStringLiteral("fx:%1:%2:%3").arg(clipId).arg(index).arg(key));
}

void ProjectController::toggleClipEffectKeyframe(qint64 clipId, int index, const QString& key)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    const FramePos rel = clipRel(*c, m_player->positionFrame());
    apply(tr("Keyframe"), [&](Project& p) { return edit::toggleEffectKey(p, Id(clipId), index, key.toStdString(), rel); });
}

void ProjectController::setClipEffectKeyInterpolation(qint64 clipId, int index, const QString& key, const QString& interp)
{
    const Clip* c = project().findClip(Id(clipId));
    if (!c)
        return;
    const FramePos rel = clipRel(*c, m_player->positionFrame());
    const Interpolation mode = interp == QLatin1String("hold") ? Interpolation::Hold
                               : interp == QLatin1String("smooth") ? Interpolation::Smooth
                                                                   : Interpolation::Linear;
    apply(tr("Interpolación del keyframe"),
          [&](Project& p) { return edit::setEffectKeyInterpolation(p, Id(clipId), index, key.toStdString(), rel, mode); });
}

void ProjectController::resetClipEffect(qint64 clipId, int index)
{
    apply(tr("Restablecer efecto"), [&](Project& p) { return edit::resetEffect(p, Id(clipId), index); });
}
