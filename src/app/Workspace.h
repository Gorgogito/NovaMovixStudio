#pragma once

#include <QList>
#include <QObject>
#include <QRect>
#include <QTimer>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class QWindow;

// Espacio de trabajo que se recuerda entre sesiones: posición y tamaño de la ventana, medidas de los
// paneles, secciones plegadas… Se guarda en la configuración, grupo "espacio".
class Workspace : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit Workspace(QObject* parent = nullptr);

    // Lo guardado con ese nombre, convertido al tipo de `fallback`; `fallback` si no hay nada que sirva.
    Q_INVOKABLE QVariant value(const QString& key, const QVariant& fallback) const;
    Q_INVOKABLE void set(const QString& key, const QVariant& value);

    // Coloca la ventana donde estaba y sigue sus cambios; saveWindow() los guarda.
    Q_INVOKABLE void restoreWindow(QWindow* window);
    Q_INVOKABLE void saveWindow();
    // Olvida todo lo guardado; quien use valores vuelve a los de fábrica con wasReset().
    Q_INVOKABLE void reset();

    // El rectángulo guardado, ajustado a las pantallas que hay ahora. Vacío si no se vería la barra de
    // título en ninguna (un monitor que ya no está).
    static QRect fitToScreens(const QRect& saved, const QList<QRect>& screens, const QSize& minimum);

signals:
    void wasReset();

private:
    QWindow* m_window = nullptr;
    QTimer m_settle;  // al maximizar, el tamaño cambia antes que el estado
    QRect m_normal;   // sin maximizar
};
