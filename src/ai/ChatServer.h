#pragma once

#include <QJsonArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace movix::ai {

struct ChatMessage {
    QString role; // "system", "user" o "assistant"
    QString text;
};

// Modelos de texto de este equipo en la respuesta de /api/tags, de mayor a menor. Sin los que Ollama
// ejecuta en la nube ni los que solo calculan vectores.
QStringList parseChatModels(const QJsonObject& tags);
// El programa que hay en la respuesta: el del primer bloque de código o, si no hay, todo el texto.
QString extractCode(const QString& answer);

// Cliente de Ollama. Una petición cada vez.
class ChatServer : public QObject {
    Q_OBJECT
public:
    explicit ChatServer(QObject* parent = nullptr);
    ~ChatServer() override;

    void setAddress(const QUrl& url) { m_address = url; }
    QUrl address() const { return m_address; }
    void probe(); // → ready() o unavailable()
    void ask(const QString& model, const QList<ChatMessage>& messages); // → answered() o failed()
    bool busy() const;
    void cancel(); // Ollama deja de generar al cerrarse la conexión

signals:
    void ready(const QStringList& models);
    void unavailable(const QString& reason);
    void answered(const QString& text);
    void failed(const QString& message);

private:
    QUrl endpoint(const char* path) const;

    QNetworkAccessManager* m_network;
    QUrl m_address;
    QPointer<QNetworkReply> m_probe;
    QPointer<QNetworkReply> m_reply;
};

} // namespace movix::ai
