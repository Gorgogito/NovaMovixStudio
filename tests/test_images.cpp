// Crear imágenes con Stable Diffusion WebUI: un servidor de mentira en este equipo hace de API.
#include "AiController.h"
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

namespace {

QString pngBase64(QColor color)
{
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QString::fromLatin1(bytes.toBase64());
}

struct FakeServer {
    QTcpServer server;
    bool api = true;
    bool hold = false;     // no contesta a txt2img hasta release()
    bool active = false, queued = false;
    int errorCode = 0;     // txt2img falla con este código
    QJsonObject error;
    QJsonObject lastRequest;
    int interrupts = 0;
    int statusCalls = 0;
    QStringList paths;
    QPointer<QTcpSocket> pending;

    FakeServer()
    {
        REQUIRE(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket* s = server.nextPendingConnection()) {
                auto data = std::make_shared<QByteArray>();
                QObject::connect(s, &QTcpSocket::readyRead, &server, [this, s, data] {
                    *data += s->readAll();
                    const qsizetype end = data->indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const QByteArray head = data->left(end).toLower();
                    const qsizetype at = head.indexOf("content-length:");
                    const qsizetype length = at < 0 ? 0 : head.mid(at + 15, head.indexOf('\r', at) < 0 ? -1 : head.indexOf('\r', at) - at - 15).trimmed().toLongLong();
                    if (data->size() < end + 4 + length)
                        return;
                    const QString path = QString::fromLatin1(data->split(' ').at(1));
                    const QJsonObject body = QJsonDocument::fromJson(data->mid(end + 4, length)).object();
                    data->clear();
                    answer(s, path, body);
                });
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
    }
    ~FakeServer() { server.disconnect(); }

    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())); }

    static void send(QTcpSocket* s, int code, const QJsonDocument& doc)
    {
        const QByteArray body = doc.toJson(QJsonDocument::Compact);
        s->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                 + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        s->disconnectFromHost();
    }
    void answer(QTcpSocket* s, const QString& path, const QJsonObject& body)
    {
        paths.append(path);
        if (!api)
            return send(s, 404, QJsonDocument(QJsonObject{{"detail", "Not Found"}}));
        if (path == QLatin1String("/sdapi/v1/sd-models"))
            return send(s, 200, QJsonDocument(QJsonArray{QJsonObject{{"title", "uno [1]"}}, QJsonObject{{"title", "dos [2]"}}}));
        if (path == QLatin1String("/sdapi/v1/options"))
            return send(s, 200, QJsonDocument(QJsonObject{{"sd_model_checkpoint", "dos [2]"}}));
        if (path == QLatin1String("/internal/progress")) {
            ++statusCalls;
            return send(s, 200, QJsonDocument(QJsonObject{{"active", active}, {"queued", queued}, {"completed", false}, {"eta", active ? QJsonValue(42.0) : QJsonValue()}, {"progress", active ? QJsonValue(0.5) : QJsonValue()}}));
        }
        if (path == QLatin1String("/sdapi/v1/interrupt")) {
            ++interrupts;
            active = false;
            return send(s, 200, QJsonDocument(QJsonObject()));
        }
        lastRequest = body;
        if (errorCode)
            return send(s, errorCode, QJsonDocument(error));
        pending = s;
        if (!hold)
            release();
    }
    void release()
    {
        QJsonArray images, seeds;
        for (int i = 0; i < lastRequest["n_iter"].toInt(); ++i) {
            images.append(pngBase64(i == 0 ? Qt::red : Qt::blue));
            seeds.append(100 + i);
        }
        const QString info = QString::fromUtf8(QJsonDocument(QJsonObject{{"all_seeds", seeds}, {"index_of_first_image", 0}}).toJson());
        if (pending)
            send(pending, 200, QJsonDocument(QJsonObject{{"images", images}, {"info", info}}));
    }
};

// Deja la dirección guardada como estaba.
struct AddressGuard {
    QVariant before = QSettings().value("imagenes/direccion");
    ~AddressGuard()
    {
        if (before.isValid())
            QSettings().setValue("imagenes/direccion", before);
        else
            QSettings().remove("imagenes/direccion");
    }
};

} // namespace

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
