// Crear imágenes con Stable Diffusion WebUI: un servidor de mentira en este equipo hace de API.
#include "AiController.h"
#include "FakeStableDiffusion.h"
#include "ProjectController.h"
#include "ai/GpuMemory.h"
#include "ai/ImageServer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QBuffer>
#include <QDir>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace movix;
using movix::core::Project;
using movix::test::AddressGuard;
using movix::test::FakeServer;
using movix::test::pngBase64;

TEST_CASE("Imágenes: medidas, dirección y respuesta", "[ai-images]")
{
    CHECK(ai::imageSizeFor(1.0, 1.0) == QSize(1024, 1024));
    for (const double aspect : {16.0 / 9, 9.0 / 16, 4.0 / 5, 2.39})
        for (const double mp : {0.55, 1.0}) {
            const QSize s = ai::imageSizeFor(aspect, mp);
            INFO(aspect << " " << mp << " → " << s.width() << "×" << s.height());
            CHECK(s.width() % 8 == 0);
            CHECK(s.height() % 8 == 0);
            CHECK(double(s.width()) / s.height() == Catch::Approx(aspect).epsilon(0.01));
            CHECK(s.width() * s.height() <= mp * 1024 * 1024 * 1.13);
        }

    CHECK(ai::imageServerUrl(" 127.0.0.1:7860/ ") == QUrl("http://127.0.0.1:7860"));
    CHECK(ai::imageServerUrl("https://equipo/sd/?x=1") == QUrl("https://equipo/sd"));
    CHECK(ai::imageServerUrl("ftp://equipo").isEmpty());
    CHECK(ai::imageServerUrl("").isEmpty());

    // La cuadrícula del principio no es una imagen, y se admite el prefijo «data:».
    const QString info = R"({"all_seeds": [7, 8], "index_of_first_image": 1})";
    const auto list = ai::parseImages({{"images", QJsonArray{pngBase64(Qt::black), "data:image/png;base64," + pngBase64(Qt::red), pngBase64(Qt::blue)}},
                                       {"info", info}});
    REQUIRE(list.size() == 2);
    CHECK(list[0].seed == 7);
    CHECK(QImage::fromData(list[0].png).pixelColor(1, 1) == QColor(Qt::red));
    CHECK(list[1].seed == 8);

    if (const auto gpu = ai::gpuMemory()) {
        CHECK(gpu->total >= (int64_t(1) << 30));
        CHECK(gpu->used > 0);
        CHECK(gpu->available() < gpu->total);
    }
}

TEST_CASE("Imágenes: el servidor cerrado, sin API o con errores se explica", "[app][ai-images]")
{
    AddressGuard guard;
    FakeServer fake;
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    const auto state = [&] { return ai.imageServer().value("state").toString(); };

    ai.setImageServerAddress("esto no vale");
    CHECK(state() == "off");
    CHECK(fake.paths.isEmpty());

    fake.api = false;
    ai.setImageServerAddress(fake.url().toString());
    REQUIRE(QTest::qWaitFor([&] { return state() == "off"; }, 5000));
    CHECK(ai.imageServer().value("message").toString().contains("--api"));

    fake.api = true;
    ai.checkImageServer();
    REQUIRE(QTest::qWaitFor([&] { return state() == "ready"; }, 5000));
    CHECK(ai.imageServer().value("models").toStringList() == QStringList{"uno [1]", "dos [2]"});
    CHECK(ai.imageServer().value("current").toString() == "dos [2]");

    fake.errorCode = 500;
    fake.error = {{"error", "OutOfMemoryError"}, {"errors", "CUDA out of memory"}};
    ai.createImages({{"prompt", "a"}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 5000));
    REQUIRE(errors.size() == 1);
    CHECK(errors[0][0].toString().contains("memoria"));
    CHECK(ai.generatedImages().isEmpty());

    fake.server.close();
    ai.checkImageServer();
    REQUIRE(QTest::qWaitFor([&] { return state() == "off"; }, 8000));
    CHECK(ai.imageServer().value("message").toString().contains("no responde"));
}

TEST_CASE("Imágenes: se crean, se eligen y pasan a la biblioteca", "[app][ai-images]")
{
    AddressGuard guard;
    FakeServer fake;
    QTemporaryDir dir;
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    project.newProject();
    REQUIRE(project.saveAs(QUrl::fromLocalFile(dir.filePath("corto.mxproj"))));
    ai.setImageServerAddress(fake.url().toString());
    REQUIRE(QTest::qWaitFor([&] { return ai.imageServer().value("state") == "ready"; }, 5000));

    ai.createImages({{"prompt", "  "}});
    CHECK_FALSE(ai.busy());

    QSignalSpy created(&ai, &AiController::imagesCreated);
    ai.createImages({{"prompt", "montañas"}, {"negative", "texto"}, {"model", "uno [1]"}, {"count", 2}, {"steps", 12}, {"seed", 100}});
    CHECK(ai.busy());
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 5000));
    REQUIRE(created.size() == 1);

    // Lo que se pidió: la proporción del proyecto, sin guardar en el servidor ni cambiar sus ajustes.
    const QJsonObject& r = fake.lastRequest;
    CHECK(r["prompt"].toString() == "montañas");
    CHECK(r["n_iter"].toInt() == 2);
    CHECK(r["steps"].toInt() == 12);
    CHECK(r["seed"].toInt() == 100);
    CHECK(QSize(r["width"].toInt(), r["height"].toInt()) == ai.imageSize(1.0));
    CHECK_FALSE(r["save_images"].toBool(true));
    CHECK(r["override_settings"].toObject()["sd_model_checkpoint"].toString() == "uno [1]");
    CHECK(r["override_settings_restore_afterwards"].toBool());

    REQUIRE(ai.generatedImages().size() == 2);
    CHECK(project.project().media.empty()); // nada pasa a la biblioteca sin elegirlo
    CHECK(ai.addGeneratedImages({1, 9, -1}) == 1);
    CHECK(ai.addGeneratedImages({1}) == 0); // ya está
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.project().media.size() == 1);
    CHECK(project.project().media[0].isStill);
    const QDir out(dir.filePath("corto - IA"));
    REQUIRE(out.entryList({"imagen *.png"}).size() == 1);
    CHECK(QImage(out.filePath(out.entryList({"imagen *.png"})[0])).pixelColor(1, 1) == QColor(Qt::blue));
    CHECK(ai.generatedImages()[1].toMap()["added"].toBool());
}

TEST_CASE("Imágenes: variar el fotograma del cabezal", "[app][ai-images]")
{
    AddressGuard guard;
    FakeServer fake;
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    project.newProject();
    ai.setImageServerAddress(fake.url().toString());
    REQUIRE(QTest::qWaitFor([&] { return ai.imageServer().value("state") == "ready"; }, 5000));
    const auto state = [&] { return ai.imageBase().value("state").toString(); };

    // Sin nada en la línea de tiempo no hay qué variar.
    ai.prepareImageBase(true);
    CHECK(state() == "off");
    ai.createImages({{"vary", true}, {"prompt", "a"}});
    CHECK_FALSE(ai.busy());

    QTemporaryDir dir;
    const QString picture = dir.filePath("mitad.png");
    QImage halves(1920, 1080, QImage::Format_RGB32);
    halves.fill(Qt::blue);
    for (int y = 0; y < halves.height(); ++y)
        for (int x = 0; x < halves.width() / 2; ++x)
            halves.setPixelColor(x, y, Qt::red);
    REQUIRE(halves.save(picture));
    project.importFiles({QUrl::fromLocalFile(picture)});
    REQUIRE(QTest::qWaitFor([&] { return project.project().media.size() == 1; }, 20000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    const Project before = project.project();

    // Dos pedidos seguidos: vale el último.
    ai.prepareImageBase(false);
    ai.prepareImageBase(true);
    CHECK(state() == "loading");
    REQUIRE(QTest::qWaitFor([&] { return state() != "loading"; }, 30000));
    REQUIRE(state() == "ready");
    CHECK(QFileInfo::exists(ai.imageBase().value("url").toUrl().toLocalFile()));

    // La descripción es opcional; la imagen va a las medidas pedidas y sin deformarse.
    QSignalSpy created(&ai, &AiController::imagesCreated);
    fake.paths.clear();
    ai.createImages({{"vary", true}, {"strength", 0.35}, {"megapixels", 0.55}, {"count", 2}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 10000));
    REQUIRE(created.size() == 1);
    CHECK(fake.paths.contains("/sdapi/v1/img2img"));
    CHECK_FALSE(fake.paths.contains("/sdapi/v1/txt2img"));
    CHECK(fake.lastRequest["denoising_strength"].toDouble() == Catch::Approx(0.35));
    const QJsonArray bases = fake.lastRequest["init_images"].toArray();
    REQUIRE(bases.size() == 1);
    const QImage sent = QImage::fromData(QByteArray::fromBase64(bases[0].toString().toLatin1()));
    CHECK(sent.size() == ai.imageSize(0.55));
    CHECK(sent.size() == QSize(fake.lastRequest["width"].toInt(), fake.lastRequest["height"].toInt()));
    const QColor left = sent.pixelColor(sent.width() / 4, 20), right = sent.pixelColor(sent.width() * 3 / 4, 20);
    CHECK((left.red() > 200 && left.blue() < 60));
    CHECK((right.blue() > 200 && right.red() < 60));
    CHECK(ai.generatedImages().size() == 2);
    CHECK(project.project() == before); // nada cambia hasta que se eligen

    // Sin variar, la petición es la de siempre aunque haya un fotograma preparado.
    ai.createImages({{"prompt", "montañas"}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 10000));
    CHECK(fake.paths.contains("/sdapi/v1/txt2img"));
    CHECK_FALSE(fake.lastRequest.contains("init_images"));

    // Cerrar mientras se compone no se cuelga ni falla.
    auto other = std::make_unique<AiController>();
    other->setProject(&project);
    other->prepareImageBase(true);
    other.reset();
}

TEST_CASE("Imágenes: variar con Stable Diffusion recién abierto se prepara y se repite", "[ai-images]")
{
    FakeServer fake;
    fake.halfPrecision = true;
    fake.stuck = GENERATE(false, true);
    ai::ImageServer client;
    client.setAddress(fake.url());
    QSignalSpy finished(&client, &ai::ImageServer::finished);
    QSignalSpy failed(&client, &ai::ImageServer::failed);
    ai::ImageRequest request;
    request.base = QByteArray::fromBase64(pngBase64(Qt::green).toLatin1());
    request.count = 2;
    for (int round = 1; round <= 2; ++round) {
        fake.paths.clear();
        client.generate(request);
        REQUIRE(QTest::qWaitFor([&] { return finished.size() + failed.size() == round; }, 10000));
        CHECK_FALSE(client.busy());
        fake.paths.removeAll("/internal/progress");
        const QString create = "/sdapi/v1/txt2img", vary = "/sdapi/v1/img2img";
        // La segunda vez el servidor ya está listo. Si no tiene arreglo, no se insiste sin fin.
        CHECK(fake.paths == (fake.stuck || round == 1 ? QStringList{vary, create, vary} : QStringList{vary}));
    }
    CHECK(finished.size() == (fake.stuck ? 0 : 2));
    if (fake.stuck)
        CHECK(failed[0][0].toString().contains("--no-half-vae"));
    else
        CHECK(finished[0][0].value<QList<ai::GeneratedImage>>().size() == 2); // las del encargo, no la de preparación
}

// Con el Stable Diffusion de verdad, abierto en este equipo. MOVIX_SD_IMAGE: lo que se varía;
// MOVIX_SD_OUT: dónde guardar la variante.
TEST_CASE("Imágenes: variar con el Stable Diffusion de verdad", "[.sd]")
{
    const QString picture = qEnvironmentVariable("MOVIX_SD_IMAGE");
    REQUIRE(QFile::exists(picture));
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    project.newProject();
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    ai.checkImageServer();
    REQUIRE(QTest::qWaitFor([&] { return ai.imageServer().value("state") == "ready"; }, 15000));
    project.importFiles({QUrl::fromLocalFile(picture)});
    REQUIRE(QTest::qWaitFor([&] { return project.project().media.size() == 1; }, 20000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    ai.prepareImageBase(true);
    REQUIRE(QTest::qWaitFor([&] { return ai.imageBase().value("state") == "ready"; }, 30000));
    ai.createImages({{"vary", true}, {"strength", 0.7}, {"megapixels", 0.55}, {"steps", 25}, {"seed", 77},
                     {"prompt", "winged fantasy creature, glowing butterfly wings, antlers, stone path, heavy snow, winter, scenery"},
                     {"negative", "nsfw, nude, lowres, blurry, watermark, text, signature"}});
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 600000));
    INFO((errors.isEmpty() ? QString() : errors[0][0].toString()).toStdString());
    REQUIRE(ai.generatedImages().size() == 1);
    const QString made = ai.generatedImages()[0].toMap()["url"].toUrl().toLocalFile();
    CHECK(QImage(made).size() == ai.imageSize(0.55));
    if (const QString out = qEnvironmentVariable("MOVIX_SD_OUT"); !out.isEmpty()) {
        QFile::remove(out);
        CHECK(QFile::copy(made, out));
    }
}

TEST_CASE("Imágenes: cancelar solo interrumpe el encargo propio", "[ai-images]")
{
    FakeServer fake;
    fake.hold = true;
    ai::ImageServer client;
    client.setAddress(fake.url());
    client.setPollInterval(20);
    QSignalSpy progress(&client, &ai::ImageServer::progress);
    QSignalSpy finished(&client, &ai::ImageServer::finished);
    QSignalSpy failed(&client, &ai::ImageServer::failed);
    ai::ImageRequest request;
    request.prompt = "a";

    // En cola detrás de otro trabajo: no se interrumpe hasta que empieza el nuestro.
    fake.queued = true;
    client.generate(request);
    REQUIRE(QTest::qWaitFor([&] { return !progress.isEmpty(); }, 5000));
    CHECK(progress.last()[1].toBool());
    client.cancel();
    CHECK_FALSE(client.busy());
    int calls = fake.statusCalls;
    REQUIRE(QTest::qWaitFor([&] { return fake.statusCalls >= calls + 4; }, 5000));
    CHECK(fake.interrupts == 0);
    CHECK(progress.last()[2].toDouble() < 0);
    fake.queued = false;
    fake.active = true;
    REQUIRE(QTest::qWaitFor([&] { return fake.interrupts == 1; }, 5000));

    // Si el encargo ya no está en el servidor, no se interrumpe nada y se deja de preguntar.
    client.generate(request);
    REQUIRE(QTest::qWaitFor([&] { return fake.pending != nullptr; }, 5000));
    client.cancel();
    QTest::qWait(400);
    calls = fake.statusCalls;
    QTest::qWait(200);
    CHECK(fake.statusCalls == calls);
    CHECK(fake.interrupts == 1);
    CHECK(finished.isEmpty());
    CHECK(failed.isEmpty());
}

TEST_CASE("Imágenes: al cerrar a medias se detiene el encargo propio", "[ai-images]")
{
    FakeServer fake;
    fake.hold = true;
    const bool active = GENERATE(true, false);
    fake.active = active;
    fake.queued = !active;
    auto client = std::make_unique<ai::ImageServer>();
    client->setAddress(fake.url());
    client->setPollInterval(20);
    QSignalSpy progress(client.get(), &ai::ImageServer::progress);
    ai::ImageRequest request;
    request.prompt = "a";
    client->generate(request);
    REQUIRE(QTest::qWaitFor([&] { return !progress.isEmpty(); }, 5000));
    client.reset();
    CHECK(fake.interrupts == (active ? 1 : 0)); // en cola, lo que está en curso es de otro
}
