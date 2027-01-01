#pragma once

#include <catch2/catch_test_macros.hpp>

#include <QBuffer>
#include <QColor>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <memory>

namespace movix::test {

inline QString pngBase64(QColor color)
{
    QImage image(64, 36, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QString::fromLatin1(bytes.toBase64());
}

// Hace de Stable Diffusion WebUI.
struct FakeServer {
    QTcpServer server;
    bool api = true;
    bool hold = false;     // no contesta a txt2img hasta release()
    bool active = false, queued = false;
    int errorCode = 0;     // txt2img falla con este código
    QJsonObject error;
    QJsonObject lastRequest;
    bool halfPrecision = false; // recién abierto: img2img falla hasta que se crea una imagen
    int interrupts = 0;
    bool stuck = false; // y ni así
    int statusCalls = 0;
    QStringList paths, prompts;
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
        prompts << body["prompt"].toString();
        if (halfPrecision && path == QLatin1String("/sdapi/v1/img2img"))
            return send(s, 500, QJsonDocument(QJsonObject{{"error", "NansException"}, {"errors", "A tensor with NaNs was produced in Unet."}}));
        if (errorCode)
            return send(s, errorCode, QJsonDocument(error));
        if (!stuck)
            halfPrecision = false;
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

} // namespace movix::test
