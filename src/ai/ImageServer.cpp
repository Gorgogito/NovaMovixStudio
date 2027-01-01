#include "ImageServer.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <memory>

namespace movix::ai {

QSize imageSizeFor(double aspect, double megapixels)
{
    aspect = std::clamp(aspect, 0.25, 4.0);
    const double area = megapixels * 1024 * 1024;
    QSize best;
    double bestCost = 1e9;
    for (int h = 256; h <= 2048; h += 8) {
        const int w = int(std::lround(h * aspect / 8)) * 8;
        const double size = double(w) * h / area;
        if (w < 256 || size < 0.82 || size > 1.12)
            continue;
        // La proporción manda (evita franjas en los bordes); el tamaño desempata.
        const double cost = std::abs(double(w) / h / aspect - 1) * 100 + std::abs(size - 1);
        if (cost < bestCost) {
            bestCost = cost;
            best = QSize(w, h);
        }
    }
    return best.isValid() ? best : QSize(1024, 1024);
}

QJsonObject imageRequestJson(const ImageRequest& r, const QString& taskId)
{
    QJsonObject o{
        {"prompt", r.prompt},
        {"negative_prompt", r.negative},
        {"width", r.size.width()},
        {"height", r.size.height()},
        {"steps", r.steps},
        {"cfg_scale", r.guidance},
        {"seed", r.seed},
        {"batch_size", 1}, // de una en una: varias a la vez no caben en 8 GB
        {"n_iter", std::max(1, r.count)},
        {"send_images", true},
        {"save_images", false},
        {"do_not_save_grid", true},
        {"do_not_save_samples", true},
        {"force_task_id", taskId},
    };
    if (!r.base.isEmpty()) {
        o["init_images"] = QJsonArray{QString::fromLatin1(r.base.toBase64())};
        o["denoising_strength"] = std::clamp(r.strength, 0.0, 1.0);
    }
    if (!r.model.isEmpty()) {
        // Solo para este encargo: al terminar, el servidor vuelve a su modelo.
        o["override_settings"] = QJsonObject{{"sd_model_checkpoint", r.model}};
        o["override_settings_restore_afterwards"] = true;
    }
    return o;
}

QList<GeneratedImage> parseImages(const QJsonObject& response)
{
    const QJsonArray images = response["images"].toArray();
    // "info" es JSON dentro de una cadena.
    const QJsonObject info = QJsonDocument::fromJson(response["info"].toString().toUtf8()).object();
    const QJsonArray seeds = info["all_seeds"].toArray();
    QList<GeneratedImage> list;
    for (qsizetype i = std::max(0, info["index_of_first_image"].toInt()); i < images.size(); ++i) {
        QString text = images[i].toString();
        if (text.startsWith(QLatin1String("data:")))
            text = text.mid(text.indexOf(QLatin1Char(',')) + 1);
        const QByteArray png = QByteArray::fromBase64(text.toLatin1());
        if (png.isEmpty())
            continue;
        list.append({png, list.size() < seeds.size() ? qint64(seeds[list.size()].toDouble()) : qint64(-1)});
    }
    return list;
}

QUrl imageServerUrl(const QString& text)
{
    QString t = text.trimmed();
    if (t.isEmpty())
        return {};
    if (!t.contains(QLatin1String("://")))
        t.prepend(QLatin1String("http://"));
    QUrl url(t, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")))
        return {};
    url.setQuery(QString());
    url.setFragment(QString());
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    url.setPath(path);
    return url;
}

ImageServer::ImageServer(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_address(QStringLiteral("http://127.0.0.1:7860"))
{
    m_network->setProxy(QNetworkProxy::NoProxy); // está en este equipo o en la red de casa
    m_poll.setInterval(700);
    connect(&m_poll, &QTimer::timeout, this, &ImageServer::askProgress);
}

ImageServer::~ImageServer()
{
    if (!m_reply)
        return;
    m_reply->disconnect(this);
    if (!m_active)
        return;
    // Al cerrar el programa a medias, que la tarjeta no siga ocupada por un encargo que nadie espera.
    QNetworkReply* stop = post(QStringLiteral("/sdapi/v1/interrupt"), {}, 1000);
    QEventLoop loop;
    connect(stop, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec(QEventLoop::ExcludeUserInputEvents);
}

QNetworkReply* ImageServer::get(const QString& path, int timeoutMs)
{
    QUrl url = m_address;
    url.setPath(url.path() + path);
    QNetworkRequest request(url);
    request.setTransferTimeout(timeoutMs);
    return m_network->get(request);
}

QNetworkReply* ImageServer::post(const QString& path, const QJsonObject& body, int timeoutMs)
{
    QUrl url = m_address;
    url.setPath(url.path() + path);
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(timeoutMs);
    return m_network->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
}

void ImageServer::probe()
{
    if (m_probe) {
        m_probe->disconnect(this);
        m_probe->abort();
        m_probe->deleteLater();
    }
    m_probe = get(QStringLiteral("/sdapi/v1/sd-models"), 5000);
    connect(m_probe, &QNetworkReply::finished, this, [this, reply = m_probe.data()] {
        reply->deleteLater();
        const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        if (code == 0) {
            emit unavailable(tr("Stable Diffusion no responde en %1. Ábrelo y vuelve a comprobar.").arg(m_address.toString()));
            return;
        }
        if (code != 200 || !doc.isArray()) {
            emit unavailable(tr("Hay un programa en %1, pero sin la API de Stable Diffusion. Actívala con la opción «--api» al abrirlo.").arg(m_address.toString()));
            return;
        }
        QStringList models;
        for (const QJsonValue& m : doc.array())
            models.append(m[QLatin1String("title")].toString());
        // El modelo cargado es solo informativo: si no se puede saber, se sigue sin él.
        m_probe = get(QStringLiteral("/sdapi/v1/options"), 5000);
        connect(m_probe, &QNetworkReply::finished, this, [this, models, options = m_probe.data()] {
            options->deleteLater();
            emit ready(models, QJsonDocument::fromJson(options->readAll()).object()["sd_model_checkpoint"].toString());
        });
    });
}

void ImageServer::generate(const ImageRequest& request)
{
    if (busy())
        return;
    m_request = request;
    m_try = Try::First;
    send(request);
}

void ImageServer::send(const ImageRequest& request)
{
    m_taskId = QStringLiteral("task(nova-%1)").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_active = false;
    const QString path = request.base.isEmpty() ? QStringLiteral("/sdapi/v1/txt2img") : QStringLiteral("/sdapi/v1/img2img");
    m_reply = post(path, imageRequestJson(request, m_taskId), 0); // sin límite: puede haber cola
    connect(m_reply, &QNetworkReply::finished, this, &ImageServer::onGenerated);
    m_poll.start();
}

void ImageServer::askProgress()
{
    if (m_progressReply || !busy())
        return;
    m_progressReply = post(QStringLiteral("/internal/progress"), {{"id_task", m_taskId}, {"live_preview", false}}, 5000);
    connect(m_progressReply, &QNetworkReply::finished, this, [this, reply = m_progressReply.data(), task = m_taskId] {
        reply->deleteLater();
        m_progressReply = nullptr;
        const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
        if (!busy() || task != m_taskId)
            return;
        m_active = o["active"].toBool();
        if (m_active || o["queued"].toBool())
            emit progress(o["progress"].toDouble(), !m_active, o["eta"].toDouble(-1.0));
    });
}

void ImageServer::onGenerated()
{
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    m_poll.stop();
    reply->deleteLater();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonObject o = QJsonDocument::fromJson(reply->readAll()).object();
    if (code != 200) {
        const QString error = o["error"].toString(), detail = o["errors"].toString(o["detail"].toString());
        const bool nans = error.contains(QLatin1String("NansException"));
        // Muchos modelos SDXL no pueden leer ni escribir imágenes en media precisión. El servidor lo nota y pasa a
        // precisión completa solo al escribir, no al leer la imagen de partida: recién abierto, variar falla
        // siempre. Crear una imagen cualquiera lo deja listo.
        if (nans && m_try == Try::First && !m_request.base.isEmpty()) {
            m_try = Try::Preparing;
            ImageRequest small = m_request;
            small.base.clear();
            small.count = 1;
            small.steps = 8;
            if (small.prompt.isEmpty())
                small.prompt = QStringLiteral("scenery");
            send(small);
            return;
        }
        if (code == 0)
            emit failed(tr("Se perdió la conexión con Stable Diffusion."));
        else if (error.contains(QLatin1String("OutOfMemory")) || detail.contains(QLatin1String("out of memory")))
            emit failed(tr("A Stable Diffusion no le alcanzó la memoria de la tarjeta gráfica. Prueba con el tamaño pequeño o cierra otros programas."));
        else if (nans)
            emit failed(tr("Stable Diffusion no pudo calcular la imagen con este modelo. Prueba con otro, o ábrelo con la opción «--no-half-vae»."));
        else
            emit failed(tr("Stable Diffusion devolvió un error (%1): %2").arg(code).arg((error + QLatin1Char(' ') + detail).trimmed().left(300)));
        return;
    }
    if (m_try == Try::Preparing) {
        m_try = Try::Second;
        send(m_request);
        return;
    }
    const QList<GeneratedImage> images = parseImages(o);
    if (images.isEmpty())
        emit failed(tr("Stable Diffusion no devolvió ninguna imagen."));
    else
        emit finished(images);
}

void ImageServer::cancel()
{
    if (!busy())
        return;
    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    m_poll.stop();
    reply->disconnect(this);
    reply->abort();
    reply->deleteLater();
    // El servidor sigue aunque se cierre la conexión, y «interrupt» corta lo que tenga en curso, sea de
    // quien sea: se manda solo cuando lo que está en curso es este encargo.
    auto* watch = new QTimer(this);
    watch->setInterval(m_poll.interval());
    auto left = std::make_shared<int>(7200); // tras otro trabajo muy largo se deja estar
    auto waiting = std::make_shared<bool>(false);
    auto missing = std::make_shared<int>(0); // recién enviado, puede no constar todavía
    auto check = [this, watch, left, waiting, missing, task = m_taskId] {
        if (*waiting)
            return;
        if (--*left <= 0) {
            watch->deleteLater();
            return;
        }
        *waiting = true;
        QNetworkReply* status = post(QStringLiteral("/internal/progress"), {{"id_task", task}, {"live_preview", false}}, 5000);
        connect(status, &QNetworkReply::finished, watch, [this, watch, waiting, missing, status] {
            status->deleteLater();
            *waiting = false;
            const QJsonObject o = QJsonDocument::fromJson(status->readAll()).object();
            if (o["active"].toBool()) {
                QNetworkReply* stop = post(QStringLiteral("/sdapi/v1/interrupt"), {}, 5000);
                connect(stop, &QNetworkReply::finished, stop, &QObject::deleteLater);
                watch->deleteLater();
            } else if (o["completed"].toBool() || (!o["queued"].toBool() && ++*missing >= 4)) {
                watch->deleteLater();
            }
        });
    };
    connect(watch, &QTimer::timeout, this, check);
    watch->start();
    check();
}

} // namespace movix::ai
