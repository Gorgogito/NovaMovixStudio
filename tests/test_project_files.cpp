#include "AppLog.h"
#include "AutosaveStore.h"
#include "ProjectController.h"
#include "ShortcutController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/MediaFiles.h"
#include "engine/MediaImport.h"

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QKeySequence>
#include <QMap>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>

using namespace movix;
using namespace movix::core;

namespace {

Project named(const std::string& marker)
{
    Project p = Project::createDefault();
    p.videoTracks[0].name = marker;
    return p;
}

std::string markerOf(const QString& file)
{
    const LoadResult r = loadProjectFile(file);
    return r.project ? r.project->videoTracks[0].name : "(ilegible)";
}

QStringList sessions(const QString& root)
{
    return QDir(root).entryList({"sesion-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
}

// Deja en `root` una sesión como la de un cierre inesperado: con copias y sin su ventana.
void crash(const QString& root, const std::string& marker, const QUrl& origin = {})
{
    AutosaveStore store(root);
    REQUIRE(store.write(named(marker), origin));
}

QString nativePath(const QString& path) { return QDir::toNativeSeparators(QDir::cleanPath(path)); }

template <typename F>
bool waitFor(F&& done, int ms = 15000)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}

} // namespace

TEST_CASE("Atajos: ninguno repetido por defecto", "[app][shortcuts]")
{
    QSettings().remove("atajos");
    const ShortcutController keys;
    QMap<QString, QString> owner;
    const QVariantMap all = keys.keys();
    for (auto it = all.begin(); it != all.end(); ++it)
        for (const QString& s : it.value().toStringList()) {
            const QString sequence = QKeySequence(s, QKeySequence::PortableText).toString();
            INFO(sequence.toStdString() << ": " << it.key().toStdString() << " y " << owner.value(sequence).toStdString());
            CHECK_FALSE(owner.contains(sequence));
            owner[sequence] = it.key();
        }
}

TEST_CASE("Autoguardado: cada ventana tiene sus copias", "[app][autosave]")
{
    QTemporaryDir root;
    AutosaveStore first(root.path()), second(root.path());
    REQUIRE(first.write(named("primera"), QUrl()));
    REQUIRE(second.write(named("segunda"), QUrl()));
    CHECK(sessions(root.path()).size() == 2);

    // Ninguna ofrece lo que otra ventana abierta está usando.
    AutosaveStore third(root.path());
    CHECK_FALSE(third.findRecovery());
    CHECK_FALSE(first.findRecovery());

    // Cerrar una no toca las copias de la otra.
    first.discard();
    CHECK(sessions(root.path()).size() == 1);
    second.discard();
    CHECK(sessions(root.path()).isEmpty());
}

TEST_CASE("Autoguardado: recupera un cierre inesperado y conserva varias copias", "[app][autosave]")
{
    QTemporaryDir root;
    const QUrl origin = QUrl::fromLocalFile("C:/videos/viaje.mxproj");
    {
        AutosaveStore store(root.path());
        for (int i = 0; i < AutosaveStore::kCopiesPerSession + 3; ++i) {
            REQUIRE(store.write(named(std::to_string(i)), origin));
            QThread::msleep(5); // el nombre lleva los milisegundos
        }
    } // sin discard(): como si el programa se hubiera cerrado de golpe

    AutosaveStore next(root.path());
    REQUIRE(next.findRecovery());
    const auto found = *next.recovery();
    CHECK(found.origin == origin);
    REQUIRE(found.files.size() == AutosaveStore::kCopiesPerSession);
    CHECK(markerOf(found.files.first()) == "7");
    CHECK(markerOf(found.files.last()) == "3");

    // Reservada: otra ventana no la ofrece a la vez.
    AutosaveStore other(root.path());
    CHECK_FALSE(other.findRecovery());

    next.discard(); // cerrar sin decidir la conserva
    CHECK(sessions(root.path()).size() == 1);
    next.discardRecovery();
    CHECK(sessions(root.path()).isEmpty());
    CHECK_FALSE(next.findRecovery());
}

TEST_CASE("Autoguardado: varios cierres inesperados y la copia de versiones anteriores", "[app][autosave]")
{
    QTemporaryDir root;
    // La copia única de la 0.9.0 y anteriores.
    const QString legacy = root.filePath("recuperacion.mxproj");
    REQUIRE(saveProjectFile(named("antigua"), legacy));
    crash(root.path(), "a");
    QThread::msleep(20);
    crash(root.path(), "b");

    AutosaveStore store(root.path());
    REQUIRE(store.findRecovery());
    CHECK(markerOf(store.recovery()->files.first()) == "b"); // la más reciente primero
    store.discardRecovery();
    REQUIRE(store.findRecovery());
    CHECK(markerOf(store.recovery()->files.first()) == "a");
    store.discardRecovery();
    REQUIRE(store.findRecovery());
    CHECK(markerOf(store.recovery()->files.first()) == "antigua");
    store.discardRecovery();
    CHECK_FALSE(QFile::exists(legacy));
    CHECK_FALSE(store.findRecovery());
}

TEST_CASE("Versiones anteriores: se conserva lo que se sobrescribe", "[app][versions]")
{
    QTemporaryDir root, work;
    ProjectVersions versions(root.path());
    const QString file = work.filePath("p.mxproj");
    CHECK_FALSE(versions.keep(file)); // aún no existe
    CHECK(versions.list(file).empty());

    auto saveAt = [&](const std::string& marker, const QDateTime& when) {
        versions.keep(file);
        REQUIRE(saveProjectFile(named(marker), file));
        QFile f(file);
        REQUIRE(f.open(QIODevice::ReadWrite));
        REQUIRE(f.setFileTime(when, QFileDevice::FileModificationTime));
    };
    const QDateTime day(QDate(2026, 12, 1), QTime(10, 0));
    saveAt("uno", day);
    saveAt("dos", day.addSecs(60));
    auto list = versions.list(file);
    REQUIRE(list.size() == 1);
    CHECK(markerOf(list[0].file) == "uno");
    CHECK(list[0].when == day);
    CHECK(versions.keep(file));
    CHECK_FALSE(versions.keep(file)); // sin cambios no se repite
    CHECK(versions.list(file).size() == 2);
    CHECK(versions.list(work.filePath("otro.mxproj")).empty());

    // Muchos guardados en dos días: las últimas, todas; del día anterior queda la última.
    for (int i = 0; i < 15; ++i)
        saveAt("d1-" + std::to_string(i), day.addSecs(120 + i));
    for (int i = 0; i < ProjectVersions::kRecent + 1; ++i)
        saveAt("d2-" + std::to_string(i), day.addDays(1).addSecs(i));
    list = versions.list(file);
    REQUIRE(list.size() == size_t(ProjectVersions::kRecent) + 1);
    CHECK(markerOf(list.front().file) == "d2-9");
    CHECK(markerOf(list.back().file) == "d1-14");
}

TEST_CASE("Reconectar un medio: conserva los clips y rechaza lo que no sirve", "[core][relink]")
{
    Project p = Project::createDefault();
    MediaItem m;
    m.path = "C:\\viejo\\v.mp4";
    m.name = "v.mp4";
    m.duration = 10 * kUsPerSecond;
    m.hasVideo = m.hasAudio = true;
    m.width = 1280;
    m.height = 720;
    m.frameRate = 30;
    m.tags = {"playa"};
    const Id id = edit::addMedia(p, m);
    const Id clip = edit::placeClip(p, p.videoTracks[0].id, id, 0, 4 * kUsPerSecond, 150); // del 4 al 9
    REQUIRE(clip != kNoId);
    p.findClip(clip)->matte.path = "C:\\viejo\\mate.mkv";
    p.findClip(clip)->color.value.lutPath = "C:\\viejo\\cine.cube";
    CHECK(projectFiles(p) == std::vector<std::string>{"C:\\viejo\\v.mp4", "C:\\viejo\\cine.cube", "C:\\viejo\\mate.mkv"});

    MediaItem found = m;
    found.path = "D:\\nuevo\\otro.mp4";
    found.name = "otro.mp4";
    found.tags.clear();
    std::string why;

    MediaItem shorter = found;
    shorter.duration = 6 * kUsPerSecond;
    CHECK_FALSE(edit::relinkMedia(p, id, shorter, &why));
    CHECK_FALSE(why.empty());
    CHECK_FALSE(sameMedia(m, shorter));
    MediaItem audioOnly = found;
    audioOnly.hasVideo = false;
    CHECK_FALSE(edit::relinkMedia(p, id, audioOnly, &why));
    CHECK(p.findMedia(id)->path == m.path); // nada cambió

    REQUIRE(sameMedia(m, found));
    REQUIRE(edit::relinkMedia(p, id, found, &why));
    CHECK(p.findMedia(id)->path == found.path);
    CHECK(p.findMedia(id)->name == "otro.mp4");
    CHECK(p.findMedia(id)->tags == std::vector<std::string>{"playa"});
    CHECK(p.findClip(clip)->mediaId == id);
    CHECK(p.validate());

    REQUIRE(edit::relinkFile(p, "C:\\viejo\\cine.cube", "D:\\nuevo\\cine.cube"));
    CHECK(p.findClip(clip)->color.value.lutPath == "D:\\nuevo\\cine.cube");
    CHECK_FALSE(edit::relinkFile(p, "C:\\no\\esta.cube", "D:\\x.cube"));
}

TEST_CASE("Archivos que faltan: se buscan en una carpeta y se deshace", "[app][relink]")
{
    QTemporaryDir dir;
    QDir d(dir.path());
    REQUIRE(d.mkpath("antes"));
    REQUIRE(d.mkpath("despues/sub"));
    REQUIRE(d.mkpath("despues/trampa"));
    const QString before = d.filePath("antes/v.mp4"), after = d.filePath("despues/sub/v.mp4");
    REQUIRE(QFile::copy(QString::fromStdString(test::mediaPath("sync_720p30.mp4")), before));
    const QUrl file = QUrl::fromLocalFile(d.filePath("p.mxproj"));
    {
        Project p = Project::createDefault();
        const Id id = edit::addMedia(p, *engine::probeMediaItem(nativePath(before).toStdString()));
        REQUIRE(edit::placeClip(p, p.videoTracks[0].id, id, 0) != kNoId);
        REQUIRE(saveProjectFile(p, file.toLocalFile()));
    }
    REQUIRE(QFile::rename(before, after));
    // Otro video con el mismo nombre: no se debe usar.
    REQUIRE(QFile::copy(QString::fromStdString(test::mediaPath("count_1080p60.mp4")), d.filePath("despues/trampa/v.mp4")));

    ProjectController c;
    QSignalSpy offered(&c, &ProjectController::missingFilesFound);
    REQUIRE(c.openProject(file));
    CHECK(offered.count() == 1);
    REQUIRE(c.missingFiles().size() == 1);
    CHECK(c.missingFiles()[0].toMap()["name"].toString() == "v.mp4");
    const auto model = [&] { return c.media()->data(c.media()->index(0), MediaListModel::MissingRole).toBool(); };
    CHECK(model());

    QSignalSpy errors(&c, &ProjectController::errorOccurred);
    c.locateMissingIn(QUrl::fromLocalFile(d.filePath("despues/trampa")));
    REQUIRE(waitFor([&] { return !c.locating(); }));
    CHECK(c.missingFiles().size() == 1);
    CHECK(errors.count() == 1);

    c.locateMissingIn(QUrl::fromLocalFile(d.filePath("despues")));
    REQUIRE(waitFor([&] { return !c.locating(); }));
    CHECK(c.missingFiles().isEmpty());
    CHECK_FALSE(model());
    CHECK(QString::fromStdString(c.project().media[0].path) == nativePath(after));
    CHECK(c.isModified());

    c.undo(); // vuelve a la ruta que no existe
    CHECK(c.missingFiles().size() == 1);
    CHECK(model());

    // El archivo vuelve a su sitio (un disco que se conecta): no hay nada que cambiar en el proyecto.
    REQUIRE(QFile::copy(after, before));
    c.locateMissing(nativePath(before), QUrl::fromLocalFile(before));
    REQUIRE(waitFor([&] { return !c.locating(); }));
    CHECK(c.missingFiles().isEmpty());
    CHECK_FALSE(c.isModified());
    c.shutdown();
}

TEST_CASE("Proyectos recientes y abrir una versión anterior", "[app][versions]")
{
    QTemporaryDir dir;
    ProjectController c;
    c.clearRecentProjects();
    const QUrl a = QUrl::fromLocalFile(dir.filePath("a.mxproj")), b = QUrl::fromLocalFile(dir.filePath("b.mxproj"));
    c.newProject();
    REQUIRE(c.saveAs(a));
    CHECK(c.projectVersions().isEmpty());
    c.addTrack("video");
    const int tracks = c.videoTrackCount();
    REQUIRE(c.save());
    REQUIRE(c.projectVersions().size() == 1);
    REQUIRE(c.saveAs(b));
    REQUIRE(c.openProject(a));
    REQUIRE(c.recentProjects().size() == 2); // sin repetir
    CHECK(c.recentProjects()[0].toMap()["url"].toUrl() == a);

    REQUIRE(c.openVersion(c.projectVersions()[0].toMap()["file"].toString()));
    CHECK(c.videoTrackCount() == tracks - 1);
    CHECK(c.isModified());
    CHECK(c.fileUrl() == a);
    REQUIRE(c.save()); // lo que había pasa a ser otra versión
    CHECK(c.projectVersions().size() == 2);

    // Uno que ya no existe desaparece de la lista.
    REQUIRE(QFile::remove(b.toLocalFile()));
    CHECK_FALSE(c.openProject(b));
    CHECK(c.recentProjects().size() == 1);
    c.clearRecentProjects();
    CHECK(c.recentProjects().isEmpty());
    c.shutdown();
}

TEST_CASE("Registro de la aplicación", "[app][log]")
{
    QTemporaryDir dir;
    for (int i = 0; i < app::log::kKeptLogs + 4; ++i) {
        QFile old(dir.filePath(QStringLiteral("nova-20200101-0000%1-1.log").arg(i, 2, 10, QLatin1Char('0'))));
        REQUIRE(old.open(QIODevice::WriteOnly));
    }
    REQUIRE(app::log::start(dir.path(), "0.0.0"));
    qWarning("aviso de prueba ñ");
    app::log::stop();
    const QStringList logs = QDir(dir.path()).entryList({"nova-*.log"}, QDir::Files, QDir::Name);
    CHECK(logs.size() == app::log::kKeptLogs);
    QFile last(dir.filePath(logs.last()));
    REQUIRE(last.open(QIODevice::ReadOnly));
    const QByteArray text = last.readAll();
    CHECK(text.contains("Nova MovixStudio 0.0.0"));
    CHECK(text.contains("AVISO aviso de prueba \xC3\xB1"));
    CHECK(text.contains("Cierre normal"));
}
