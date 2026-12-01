#pragma once

#include "core/Animated.h"

#include <QString>
#include <QStringList>

#include <optional>

// Nombres de la interpolación de los keyframes que usa QML: "linear", "hold", "smooth" y, para las
// curvas Bézier, "bezier(x1,y1,x2,y2)".
namespace movix::app {

inline QString easingName(core::Interpolation interp, const core::BezierEase& b)
{
    switch (interp) {
    case core::Interpolation::Hold: return QStringLiteral("hold");
    case core::Interpolation::Smooth: return QStringLiteral("smooth");
    case core::Interpolation::Bezier: {
        QStringList values;
        for (double v : {b.x1, b.y1, b.x2, b.y2})
            values.append(QString::number(v, 'g', 4));
        return QStringLiteral("bezier(%1)").arg(values.join(QLatin1Char(',')));
    }
    case core::Interpolation::Linear: break;
    }
    return QStringLiteral("linear");
}

struct KeyEasing {
    core::Interpolation interp = core::Interpolation::Linear;
    std::optional<core::BezierEase> bezier; // sin ella, el keyframe conserva su curva
};

// "bezier" a secas conserva la curva del keyframe; lo que no se reconoce es lineal.
inline KeyEasing easingFromName(const QString& name)
{
    if (name == QLatin1String("hold"))
        return {core::Interpolation::Hold, std::nullopt};
    if (name == QLatin1String("smooth"))
        return {core::Interpolation::Smooth, std::nullopt};
    if (!name.startsWith(QLatin1String("bezier")))
        return {};
    KeyEasing e{core::Interpolation::Bezier, std::nullopt};
    const qsizetype open = name.indexOf(QLatin1Char('(')), close = name.indexOf(QLatin1Char(')'));
    if (open < 0 || close <= open)
        return e;
    const QStringList parts = name.mid(open + 1, close - open - 1).split(QLatin1Char(','));
    if (parts.size() != 4)
        return e;
    double v[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        v[i] = parts[i].trimmed().toDouble(&ok);
        if (!ok)
            return e;
    }
    e.bezier = core::BezierEase{v[0], v[1], v[2], v[3]};
    return e;
}

} // namespace movix::app
