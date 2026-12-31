#pragma once

#include <catch2/catch_test_macros.hpp>

#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace movix::test {

// Hace de Ollama: contesta por orden lo que se le prepara.
struct FakeOllama {
    QTcpServer server;
    QStringList answers;
    QList<QJsonObject> requests;
    bool silent = false; // no contesta
    int dropped = 0;     // conexiones que cerró el cliente

    FakeOllama()
    {
        REQUIRE(server.listen(QHostAddress::LocalHost));
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket* s = server.nextPendingConnection();
            auto data = std::make_shared<QByteArray>();
            QObject::connect(s, &QTcpSocket::readyRead, &server, [this, s, data] {
                *data += s->readAll();
                const qsizetype end = data->indexOf("\r\n\r\n");
                const qsizetype at = data->left(std::max<qsizetype>(0, end)).toLower().indexOf("content-length:");
                const qsizetype length = at < 0 ? 0 : data->mid(at + 15, data->indexOf('\r', at) - at - 15).trimmed().toLongLong();
                if (end < 0 || data->size() < end + 4 + length)
                    return;
                QByteArray body = R"({"models": [{"name": "modelo:8b", "size": 5}]})";
                if (data->startsWith("POST")) {
                    requests.append(QJsonDocument::fromJson(data->mid(end + 4)).object());
                    if (silent)
                        return;
                    body = QJsonDocument(QJsonObject{{"message", QJsonObject{{"content", answers.isEmpty() ? QString("say('nada')") : answers.takeFirst()}}}}).toJson();
                }
                s->write("HTTP/1.1 200 OK\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                s->disconnectFromHost();
            });
            QObject::connect(s, &QTcpSocket::disconnected, &server, [this] { dropped += silent; });
        });
    }
    ~FakeOllama() { server.disconnect(); }
    QUrl url() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort())); }
};

} // namespace movix::test
