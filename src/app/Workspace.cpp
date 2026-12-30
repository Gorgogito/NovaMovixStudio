#include "Workspace.h"

#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QWindow>

#include <algorithm>

namespace {
QString path(const QString& key)
{
    return QStringLiteral("espacio/") + key;
}
} // namespace

Workspace::Workspace(QObject* parent) : QObject(parent)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(200);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        if (m_window && m_window->windowStates() == Qt::WindowNoState)
            m_normal = m_window->geometry();
    });
}

QVariant Workspace::value(const QString& key, const QVariant& fallback) const
{
    QVariant v = QSettings().value(path(key));
    if (!v.isValid() || (fallback.isValid() && !v.convert(fallback.metaType())))
        return fallback;
    return v;
}

void Workspace::set(const QString& key, const QVariant& value)
{
    QSettings().setValue(path(key), value);
}

QRect Workspace::fitToScreens(const QRect& saved, const QList<QRect>& screens, const QSize& minimum)
{
    if (!saved.isValid())
        return {};
    // La pantalla en la que se ve más barra de título.
    const QRect title(saved.x(), saved.y(), saved.width(), 40);
    const QRect* best = nullptr;
    int bestWidth = 0;
    for (const QRect& s : screens) {
        const QRect seen = title.intersected(s);
        if (!seen.isEmpty() && seen.height() >= 20 && seen.width() > bestWidth) {
            best = &s;
            bestWidth = seen.width();
        }
    }
    if (!best || bestWidth < 120)
        return {};
    QRect r = saved;
    r.setWidth(std::max(minimum.width(), std::min(saved.width(), best->width())));
    r.setHeight(std::max(minimum.height(), std::min(saved.height(), best->height())));
    return r;
}

void Workspace::restoreWindow(QWindow* window)
{
    if (!window || m_window)
        return;
    m_window = window;
    connect(window, &QObject::destroyed, this, [this] { m_window = nullptr; });
    QList<QRect> screens;
    for (const QScreen* s : QGuiApplication::screens())
        screens.append(s->availableGeometry());
    const QRect r = fitToScreens(value(QStringLiteral("ventana"), QRect()).toRect(), screens, window->minimumSize());
    if (r.isValid())
        window->setGeometry(r);
    m_normal = window->geometry();
    if (value(QStringLiteral("maximizada"), false).toBool())
        window->showMaximized();
    auto changed = [this] { m_settle.start(); };
    connect(window, &QWindow::xChanged, this, changed);
    connect(window, &QWindow::yChanged, this, changed);
    connect(window, &QWindow::widthChanged, this, changed);
    connect(window, &QWindow::heightChanged, this, changed);
}

void Workspace::saveWindow()
{
    if (!m_window)
        return;
    const Qt::WindowStates states = m_window->windowStates();
    if (states == Qt::WindowNoState)
        m_normal = m_window->geometry();
    set(QStringLiteral("ventana"), m_normal);
    if (!(states & Qt::WindowMinimized)) // cerrada desde la barra de tareas: vale lo de la última vez
        set(QStringLiteral("maximizada"), states.testFlag(Qt::WindowMaximized));
}

void Workspace::reset()
{
    QSettings().remove(QStringLiteral("espacio"));
    emit wasReset();
}
