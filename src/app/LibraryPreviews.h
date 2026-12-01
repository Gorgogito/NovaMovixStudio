#pragma once

#include "core/Project.h"
#include "engine/Sources.h"

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QWaitCondition>

#include <deque>
#include <memory>

class QThread;

namespace movix::render {
class OffscreenRenderer;
}

// Miniaturas de la biblioteca, calculadas con el mismo compositor que el video. El identificador es
// «<tipo>/<clave>/<modo>»: tipo "fx" (efecto, por su nombre), "tr" (transición, como en
// transitionCatalog), "anim" (animación de clip: «in:», «out:» o «combo:» y su nombre), "title"
// (datos de titlePreviewData), "shape" (forma incluida), "sticker" (su origen, ver
// stickerPreviewKey) o "layout" (pantalla dividida); modo "still" (una imagen) o "strip"
// (kPreviewFrames imágenes en fila, para animarla).
namespace movix::app {

inline constexpr int kPreviewWidth = 192;
inline constexpr int kPreviewHeight = 108;
inline constexpr int kPreviewFrames = 20; // las que anima PreviewCard.qml

// Datos de un proyecto con un título, para su miniatura (texto seguro dentro de una dirección).
QString titlePreviewData(const core::Project& project);
// El origen de un sticker (puede ser una ruta) como texto seguro dentro de una dirección.
QString stickerPreviewKey(const QString& source);

// Calcula las miniaturas. Se usa siempre desde el mismo hilo.
class PreviewRenderer {
public:
    PreviewRenderer();
    ~PreviewRenderer();
    // Imagen nula si el identificador no tiene miniatura o la GPU no está disponible.
    QImage render(const QString& id);

private:
    // Fotograma `index` de la miniatura (−1: el de la imagen fija).
    bool build(const QString& kind, const QString& key, int index, engine::FrameBundle& bundle);

    std::unique_ptr<render::OffscreenRenderer> m_renderer;
    bool m_failed = false;
    std::shared_ptr<const media::VideoFrame> m_samples[2]; // las dos imágenes de muestra
    std::unique_ptr<engine::VideoSources> m_sources;        // dibuja títulos, formas y stickers
    QString m_titleKey;
    core::Project m_title;
};

// Proveedor «image://library/…»: calcula en un hilo propio y guarda lo calculado.
class LibraryPreviewProvider : public QQuickAsyncImageProvider {
public:
    LibraryPreviewProvider();
    ~LibraryPreviewProvider() override;
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

private:
    class Response;
    void run();

    std::unique_ptr<QThread> m_thread;
    QMutex m_mutex;
    QWaitCondition m_wake;
    std::deque<Response*> m_queue;
    bool m_stop = false;
    QCache<QString, QImage> m_cache; // solo la usa el hilo propio
};

} // namespace movix::app
