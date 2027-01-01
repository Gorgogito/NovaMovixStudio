#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace movix::ai {

struct ImageRequest {
    QString prompt;
    QString negative;
    QString model;  // título en el servidor; "" = el que tenga cargado
    QSize size{1024, 1024};
    int count = 1;
    int steps = 25;
    double guidance = 6.0;
    qint64 seed = -1; // -1 = al azar
    // Variar una imagen en vez de empezar de cero: PNG (o JPEG) con las medidas de `size`, y cuánto
    // cambia (0 = nada, 1 = todo). La descripción puede ir vacía.
    QByteArray base;
    double strength = 0.5;
};

struct GeneratedImage {
    QByteArray png;
    qint64 seed = -1;
};

// Medidas (múltiplos de 8) con la proporción pedida lo más exacta posible y unos `megapixels`.
QSize imageSizeFor(double aspect, double megapixels);
QJsonObject imageRequestJson(const ImageRequest& request, const QString& taskId);
// Imágenes de la respuesta, sin la cuadrícula que algunos servidores ponen delante.
QList<GeneratedImage> parseImages(const QJsonObject& response);
// "127.0.0.1:7860/" → "http://127.0.0.1:7860"; vacío si no es una dirección http(s) válida.
QUrl imageServerUrl(const QString& text);

// Cliente de Stable Diffusion WebUI (API de AUTOMATIC1111). Solo habla con el servidor indicado y no
// cambia sus ajustes. Una petición cada vez.
class ImageServer : public QObject {
    Q_OBJECT
public:
    explicit ImageServer(QObject* parent = nullptr);
    ~ImageServer() override;

    void setAddress(const QUrl& url) { m_address = url; }
    QUrl address() const { return m_address; }
    // Pregunta si está en marcha y qué modelos tiene → ready() o unavailable().
    void probe();
    void generate(const ImageRequest& request);
    bool busy() const { return m_reply != nullptr; }
    // Deja de esperar. En el servidor solo se interrumpe este encargo, nunca otro que esté en curso.
    void cancel();
    void setPollInterval(int ms) { m_poll.setInterval(ms); }

signals:
    void ready(const QStringList& models, const QString& current);
    void unavailable(const QString& reason);
    // `queued`: espera a que el servidor termine otra cosa. value: 0..1. secondsLeft: -1 si no se sabe.
    void progress(double value, bool queued, double secondsLeft);
    void finished(const QList<movix::ai::GeneratedImage>& images);
    void failed(const QString& message);

private:
    QNetworkReply* get(const QString& path, int timeoutMs);
    QNetworkReply* post(const QString& path, const QJsonObject& body, int timeoutMs);
    void send(const ImageRequest& request);
    void askProgress();
    void onGenerated();

    QNetworkAccessManager* m_network;
    QUrl m_address;
    QPointer<QNetworkReply> m_reply;
    QPointer<QNetworkReply> m_progressReply;
    QPointer<QNetworkReply> m_probe;
    QTimer m_poll;
    QString m_taskId;
    ImageRequest m_request;
    // Variar con el servidor recién abierto puede fallar (ver onGenerated): se prepara y se repite una vez.
    enum class Try { First, Preparing, Second } m_try = Try::First;
    bool m_active = false; // el servidor está ya con el encargo (no en cola)
};

} // namespace movix::ai
