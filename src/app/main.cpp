// Nova MovixStudio — editor de video libre y de código abierto.
// Copyright (C) 2026 Colaboradores de Nova MovixStudio
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ColorWheelProvider.h"
#include "LibraryPreviews.h"
#include "ThumbnailProvider.h"

#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QTranslator>
#include <QUrl>

extern "C" {
#include <libavutil/log.h>
}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    // Con estos nombres se guardan los ajustes y los datos (autoguardado, plantillas, scripts...):
    // se conservan los anteriores al cambio de nombre para no perderlos al actualizar.
    QGuiApplication::setOrganizationName(QStringLiteral("MovixStudio"));
    QGuiApplication::setApplicationName(QStringLiteral("MovixStudio"));
    QGuiApplication::setApplicationVersion(QStringLiteral(MOVIX_VERSION));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/MovixStudio/icons/logo.svg")));
    QQuickStyle::setStyle(QStringLiteral("Fusion"));
    av_log_set_level(AV_LOG_ERROR);

    // Español de Perú, sea cual sea el idioma del sistema: punto decimal y los textos propios de Qt.
    QLocale::setDefault(QLocale(QLocale::Spanish, QLocale::Peru));
    QTranslator qtSpanish;
    if (qtSpanish.load(QStringLiteral(":/i18n/qtbase_es.qm")))
        QGuiApplication::installTranslator(&qtSpanish);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("thumbs"), new ThumbnailProvider); // el motor toma la propiedad
    engine.addImageProvider(QStringLiteral("colorwheel"), new ColorWheelProvider);
    engine.addImageProvider(QStringLiteral("library"), new movix::app::LibraryPreviewProvider);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("archivo"), QStringLiteral("Proyecto (.mxproj) o medio que se abrirá al iniciar."));
    parser.process(app);

    QVariantMap initial;
    if (!parser.positionalArguments().isEmpty())
        initial.insert(QStringLiteral("initialFile"), QUrl::fromLocalFile(QDir::current().absoluteFilePath(parser.positionalArguments().first())));
    engine.setInitialProperties(initial);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(-1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("MovixStudio", "Main");
    return QGuiApplication::exec();
}
