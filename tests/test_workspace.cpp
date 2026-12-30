// Espacio de trabajo: valores recordados y posición de la ventana con las pantallas que hay ahora.
#include "Workspace.h"

#include <catch2/catch_test_macros.hpp>

#include <QSettings>
#include <QSignalSpy>
#include <QTest>
#include <QWindow>

TEST_CASE("Espacio de trabajo: la ventana vuelve a donde se vea", "[app][workspace]")
{
    const QList<QRect> two{{0, 0, 1920, 1040}, {1920, 0, 2560, 1400}};
    const QList<QRect> one{{0, 0, 1920, 1040}};
    const QSize minimum(1100, 680);
    const QRect second(2100, 100, 1440, 900);
    CHECK(Workspace::fitToScreens(second, two, minimum) == second);
    CHECK_FALSE(Workspace::fitToScreens(second, one, minimum).isValid()); // el monitor ya no está
    CHECK_FALSE(Workspace::fitToScreens({}, one, minimum).isValid());
    CHECK_FALSE(Workspace::fitToScreens({100, -500, 1440, 900}, one, minimum).isValid()); // sin barra de título
    // En una pantalla más pequeña, cabe; nunca menos que el mínimo.
    CHECK(Workspace::fitToScreens({0, 0, 2560, 1400}, one, minimum) == QRect(0, 0, 1920, 1040));
    CHECK(Workspace::fitToScreens({10, 10, 300, 200}, one, minimum).size() == minimum);
}

TEST_CASE("Espacio de trabajo: recuerda valores y se restablece", "[app][workspace]")
{
    Workspace w;
    w.reset();
    CHECK(w.value("biblioteca", 320).toInt() == 320);
    w.set("biblioteca", 410);
    w.set("iman", false);
    QSettings().setValue("espacio/roto", QStringLiteral("no es un número"));
    CHECK(Workspace().value("biblioteca", 320).toInt() == 410);
    CHECK(Workspace().value("iman", true).toBool() == false);
    CHECK(w.value("roto", 58).toInt() == 58);

    {
        QWindow window;
        window.setMinimumSize({300, 200});
        window.setGeometry(40, 50, 500, 400);
        window.show();
        w.restoreWindow(&window);
        window.setGeometry(60, 70, 520, 420);
        QTest::qWait(300);
        w.saveWindow();
    }
    QWindow again;
    again.setMinimumSize({300, 200});
    Workspace next;
    next.restoreWindow(&again);
    CHECK(again.geometry() == QRect(60, 70, 520, 420));

    QSignalSpy reset(&w, &Workspace::wasReset);
    w.reset();
    CHECK(reset.count() == 1);
    CHECK(w.value("biblioteca", 320).toInt() == 320);
    CHECK_FALSE(QSettings().contains("espacio/ventana"));
}
