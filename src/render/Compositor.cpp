#include "render/Compositor.h"

#include "color/Hdr.h"
#include "core/Homography.h"
#include "media/ColorMatrix.h"
#include "render/EffectPlan.h"

#include <QFile>
#include <QFloat16>
#include <QMatrix4x4>
#include <QVarLengthArray>
#include <rhi/qrhi.h>

#include <cmath>
#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <numbers>

namespace movix::render {

namespace {

QShader loadShader(const QString& name)
{
    QFile f(QStringLiteral(":/movix/shaders/") + name);
    if (!f.open(QIODevice::ReadOnly))
        qFatal("No se encontró el shader %s", qPrintable(name));
    return QShader::fromSerialized(f.readAll());
}

// Rectángulo unidad en NDC con coordenadas de textura (v = 0 arriba).
constexpr float kQuad[] = {
    -1.0f, -1.0f, 0.0f, 1.0f,
     1.0f, -1.0f, 1.0f, 1.0f,
    -1.0f,  1.0f, 0.0f, 0.0f,
     1.0f,  1.0f, 1.0f, 0.0f,
};

// Bloque de uniformes común a todos los shaders (ver layer.frag).
struct Uniforms {
    float mvp[16];
    float yuvToRgb[16];
    float crop[4];
    float params[4];
    float key[4];
    float keyChroma[4];
    float mask0[4];
    float mask1[4];
    float lutCoord[4];
    float canvas[4];
    float signal[4];
    float repair[4];
    float texel[4];
};
static_assert(sizeof(Uniforms) == 304);
constexpr quint32 kUniformSize = sizeof(Uniforms);

// Bloque de los sombreadores de efectos (ver effect.vert).
struct FxUniforms {
    float mvp[16];
    float info[4];
    float size[4];
    float p[4];
    float c0[4];
    float c1[4];
};
static_assert(sizeof(FxUniforms) == 144);

constexpr double kMaxEffectZoom = 4.0; // resolución extra de la imagen de una capa ampliada
// Desenfoque de movimiento: como mucho estas posiciones por capa, separadas unos píxeles.
constexpr int kMaxMotionSamples = 64;
constexpr double kMotionSpacing = 2.0;

// La transformación de la capa a la fracción `t` (0..1) de la apertura del obturador: lo que las
// muestras de `motion` se apartan de la primera se suma a la del fotograma.
core::LayerTransform movedTransform(const core::LayerTransform& base, const std::vector<core::LayerTransform>& motion, double t)
{
    const double at = std::clamp(t, 0.0, 1.0) * double(motion.size() - 1);
    const size_t i = std::min(motion.size() - 2, size_t(at));
    const double f = at - double(i);
    const core::LayerTransform &first = motion.front(), &a = motion[i], &b = motion[i + 1];
    core::LayerTransform out = base;
    for (double core::LayerTransform::*field : {&core::LayerTransform::x, &core::LayerTransform::y, &core::LayerTransform::scale,
                                                &core::LayerTransform::rotation, &core::LayerTransform::anchorX,
                                                &core::LayerTransform::anchorY})
        out.*field = base.*field + (a.*field + (b.*field - a.*field) * f) - first.*field;
    out.scale = std::max(0.0, out.scale);
    return out;
}

// Cuántos píxeles recorre la esquina que más se mueve a lo largo de las muestras.
double motionTravel(const QRectF& canvas, double aspect, const core::LayerTransform& base,
                    const std::vector<core::LayerTransform>& motion)
{
    std::array<double, 4> travel{};
    std::array<QPointF, 4> previous{};
    for (size_t i = 0; i < motion.size(); ++i) {
        const auto g = Compositor::layerGeometry(canvas, aspect,
                                                 movedTransform(base, motion, double(i) / double(motion.size() - 1)));
        const double r = g.rotation * std::numbers::pi / 180.0, c = std::cos(r), s = std::sin(r);
        for (int k = 0; k < 4; ++k) {
            const double x = (k & 1 ? 1.0 : -1.0) * g.halfSize.width(), y = (k & 2 ? 1.0 : -1.0) * g.halfSize.height();
            const QPointF corner = g.center + QPointF(c * x - s * y, s * x + c * y);
            if (i > 0)
                travel[size_t(k)] += std::hypot(corner.x() - previous[size_t(k)].x(), corner.y() - previous[size_t(k)].y());
            previous[size_t(k)] = corner;
        }
    }
    return *std::max_element(travel.begin(), travel.end());
}

// Lleva el rectángulo unidad a un rectángulo rotado de centro `c` y semiejes `half` en píxeles
// del destino (origen arriba a la izquierda), y de ahí a coordenadas de recorte.
QMatrix4x4 placement(QRhi* rhi, QPointF c, QSizeF half, double rotationDeg, QSize target)
{
    QMatrix4x4 m = rhi->clipSpaceCorrMatrix();
    // Píxeles → NDC (y hacia arriba).
    QMatrix4x4 toNdc;
    toNdc.setToIdentity();
    toNdc(0, 0) = float(2.0 / target.width());
    toNdc(0, 3) = -1.0f;
    toNdc(1, 1) = float(-2.0 / target.height());
    toNdc(1, 3) = 1.0f;
    m *= toNdc;
    m.translate(float(c.x()), float(c.y()));
    m.rotate(float(rotationDeg), 0.0f, 0.0f, 1.0f); // con y hacia abajo, positivo = horario
    m.scale(float(half.width()), float(-half.height())); // la parte superior del rectángulo (v = 0) arriba
    return m;
}

// Colocación de una capa clavada a un plano: lleva el rectángulo de la capa a las cuatro esquinas dadas
// (fracciones del lienzo `canvas`, en píxeles del destino), con perspectiva. La coordenada w que sale
// de la homografía hace que la textura se interpole bien en el cuadrilátero.
QMatrix4x4 pinPlacement(QRhi* rhi, const QRectF& canvas, const std::array<double, 8>& c, QSize target)
{
    std::array<double, 4> x, y;
    for (size_t i = 0; i < 4; ++i) {
        x[i] = canvas.left() + c[2 * i] * canvas.width();
        y[i] = canvas.top() + c[2 * i + 1] * canvas.height();
    }
    const core::Mat3 h = core::squareToQuad(x, y);
    // (px, py, 1) del rectángulo de -1 a 1 (y hacia arriba) → (s, t, 1) del cuadrado unidad (t hacia abajo).
    const core::Mat3 a = {0.5, 0.0, 0.5, 0.0, -0.5, 0.5, 0.0, 0.0, 1.0};
    const core::Mat3 g = core::multiply(h, a);
    const double tw = target.width(), th = target.height();
    double rows[4][3];
    for (int k = 0; k < 3; ++k) {
        rows[0][k] = 2.0 / tw * g[size_t(k)] - g[size_t(6 + k)];
        rows[1][k] = -2.0 / th * g[size_t(3 + k)] + g[size_t(6 + k)];
        rows[2][k] = 0.0;
        rows[3][k] = g[size_t(6 + k)];
    }
    QMatrix4x4 m(float(rows[0][0]), float(rows[0][1]), 0.0f, float(rows[0][2]),
                 float(rows[1][0]), float(rows[1][1]), 0.0f, float(rows[1][2]),
                 0.0f, 0.0f, 1.0f, 0.0f,
                 float(rows[3][0]), float(rows[3][1]), 0.0f, float(rows[3][2]));
    return rhi->clipSpaceCorrMatrix() * m;
}

void setVec(float* dst, float a, float b = 0, float c = 0, float d = 0)
{
    dst[0] = a;
    dst[1] = b;
    dst[2] = c;
    dst[3] = d;
}

} // namespace

// Textura intermedia de una pasada, con lo necesario para dibujar en ella.
struct Compositor::FxImage {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiBuffer> ubuf;
    std::unique_ptr<QRhiShaderResourceBindings> srb;
    QRhiTexture* bound[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    int program = 0;
};

struct Compositor::Slot {
    std::unique_ptr<QRhiTexture> tex0; // Y o RGBA
    std::unique_ptr<QRhiTexture> tex1; // UV (solo NV12)
    // Copia cero: vistas (luma y croma) sobre las texturas del decodificador, por textura nativa.
    struct GpuViews {
        std::unique_ptr<QRhiTexture> luma, chroma;
    };
    std::map<void*, GpuViews> gpuViews;
    QRhiTexture* gpu0 = nullptr; // las del fotograma actual (nullptr si está en memoria)
    QRhiTexture* gpu1 = nullptr;
    media::PixelFormat format = media::PixelFormat::NV12;
    std::unique_ptr<QRhiBuffer> ubuf;
    std::unique_ptr<QRhiShaderResourceBindings> srb;
    std::shared_ptr<const media::VideoFrame> uploaded; // mantiene vivos los datos hasta la subida
    std::unique_ptr<QRhiTexture> lutTex;
    std::shared_ptr<const color::Lut3D> lutUploaded;
    bool useLut = false;
    bool blends = false; // modo de fusión distinto de normal
    bool adjustment = false; // capa de ajuste: su fuente es la copia del lienzo bajo ella
    std::unique_ptr<QRhiTexture> maskTex;
    std::shared_ptr<const engine::MaskImage> maskUploaded;
    bool useMaskTex = false;
    // Clip compuesto: un compositor propio dibuja su secuencia en una textura (transparente). Una
    // transición usa dos, una por lado, y las mezcla en `mix`.
    struct Side {
        std::unique_ptr<QRhiTexture> texture;
        std::unique_ptr<QRhiTextureRenderTarget> target;
        std::unique_ptr<QRhiRenderPassDescriptor> pass;
        std::unique_ptr<Compositor> child;
        QRhiResourceUpdateBatch* updates = nullptr;
    };
    bool nested = false;
    Side sides[2];
    bool mixing = false;
    QRhiGraphicsPipeline* mixPipeline = nullptr; // el de la transición en curso
    // Texturas con las que se creó `srb` (para rehacerlo solo si cambian).
    QRhiTexture* bound[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    // Efectos propios: la capa se dibuja sola en la imagen `base` (color premultiplicado), cada
    // pasada lee la anterior y la composición usa la última (`fxOutput`) en lugar de la fuente.
    FxImage base;
    FxImage mix; // resultado de la transición
    // Desenfoque de movimiento: `blur.texture` acumula la capa en cada posición (un tramo del búfer de
    // uniformes por posición) y la composición usa esa imagen.
    FxImage blur;
    QRhiTexture* blurBound[5] = {nullptr, nullptr, nullptr, nullptr, nullptr};
    size_t blurSamples = 0; // 0 = sin desenfoque
    std::vector<std::unique_ptr<FxImage>> passes;
    size_t activePasses = 0;
    QRhiTexture* fxOutput = nullptr; // nullptr = sin efectos
};

Compositor::Compositor(QRhi* rhi) : m_rhi(rhi) {}

Compositor::~Compositor() = default;

QRectF Compositor::fitRect(QSizeF target, double aspect)
{
    if (target.isEmpty() || aspect <= 0.0)
        return {};
    const double targetAspect = target.width() / target.height();
    QSizeF size = targetAspect > aspect ? QSizeF(target.height() * aspect, target.height())
                                        : QSizeF(target.width(), target.width() / aspect);
    return QRectF(QPointF((target.width() - size.width()) / 2, (target.height() - size.height()) / 2), size);
}

Compositor::LayerGeometry Compositor::layerGeometry(const QRectF& canvas, double frameAspect, const core::LayerTransform& t)
{
    const QRectF fit = fitRect(canvas.size(), frameAspect);
    const core::LayerPlacement p = core::placeLayer(t, canvas.width(), canvas.height(), fit.width(), fit.height());
    LayerGeometry g;
    g.center = canvas.topLeft() + QPointF(p.centerX, p.centerY);
    // Un medio tamaño negativo dibuja el rectángulo reflejado (con su recorte y sus máscaras).
    g.halfSize = QSizeF(t.flipX ? -p.halfWidth : p.halfWidth, t.flipY ? -p.halfHeight : p.halfHeight);
    g.rotation = p.rotation;
    return g;
}

QRhiTexture* Compositor::canvasTexture() const
{
    return m_canvasRect.isEmpty() || !m_canvasValid ? nullptr : m_canvas.get();
}

void Compositor::ensureCommon()
{
    if (m_vbuf)
        return;
    m_vbuf.reset(m_rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(kQuad)));
    m_vbuf->create();
    m_sampler.reset(m_rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge,
                                      QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
    m_sampler->create();
    m_solidUbuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformSize));
    m_solidUbuf->create();
    m_blitUbuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformSize));
    m_blitUbuf->create();
    m_dummy2D.reset(m_rhi->newTexture(QRhiTexture::RGBA8, QSize(2, 2)));
    m_dummy2D->create();
    m_dummy3D.reset(m_rhi->newTexture(QRhiTexture::RGBA8, 2, 2, 2, 1, QRhiTexture::ThreeDimensional));
    m_dummy3D->create();
    // Lienzo en coma flotante (sin bandas al fusionar) si la GPU puede renderizar en ese formato.
    m_canvasFormat = m_rhi->isTextureFormatSupported(QRhiTexture::RGBA16F) ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8;
    m_solidSrb.reset(m_rhi->newShaderResourceBindings());
    m_solidSrb->setBindings({QRhiShaderResourceBinding::uniformBuffer(
        0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, m_solidUbuf.get())});
    m_solidSrb->create();
}

namespace {

QRhiVertexInputLayout quadLayout()
{
    QRhiVertexInputLayout layout;
    layout.setBindings({{4 * sizeof(float)}});
    layout.setAttributes({
        {0, 0, QRhiVertexInputAttribute::Float2, 0},
        {0, 1, QRhiVertexInputAttribute::Float2, 2 * sizeof(float)},
    });
    return layout;
}

std::unique_ptr<QRhiGraphicsPipeline> makePipeline(QRhi* rhi, const char* frag, QRhiShaderResourceBindings* srb,
                                                   QRhiRenderPassDescriptor* pass, int sampleCount, bool blend,
                                                   const char* vert = "layer.vert.qsb")
{
    std::unique_ptr<QRhiGraphicsPipeline> p(rhi->newGraphicsPipeline());
    p->setShaderStages({
        {QRhiShaderStage::Vertex, loadShader(QString::fromLatin1(vert))},
        {QRhiShaderStage::Fragment, loadShader(QString::fromLatin1(frag))},
    });
    p->setVertexInputLayout(quadLayout());
    p->setTopology(QRhiGraphicsPipeline::TriangleStrip);
    if (blend) { // "sobre" con alfa no premultiplicado (el lienzo es opaco)
        QRhiGraphicsPipeline::TargetBlend b;
        b.enable = true;
        b.srcColor = QRhiGraphicsPipeline::SrcAlpha;
        b.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        b.srcAlpha = QRhiGraphicsPipeline::One;
        b.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        p->setTargetBlends({b});
    }
    p->setSampleCount(sampleCount);
    p->setShaderResourceBindings(srb);
    p->setRenderPassDescriptor(pass);
    p->create();
    return p;
}

} // namespace

std::unique_ptr<QRhiShaderResourceBindings> Compositor::layerLayout()
{
    // Plantilla de bindings de una capa (los SRB reales de cada capa son compatibles con esta).
    std::unique_ptr<QRhiShaderResourceBindings> layout(m_rhi->newShaderResourceBindings());
    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    const auto frag = QRhiShaderResourceBinding::FragmentStage;
    layout->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, stages, m_solidUbuf.get()),
        QRhiShaderResourceBinding::sampledTexture(1, frag, m_dummy2D.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(2, frag, m_dummy2D.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(3, frag, m_dummy3D.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(4, frag, m_dummy2D.get(), m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(5, frag, m_dummy2D.get(), m_sampler.get()),
    });
    layout->create();
    return layout;
}

bool Compositor::ensureCanvas(QSize size)
{
    if (m_canvas && m_canvas->pixelSize() == size)
        return true;
    const auto format = QRhiTexture::Format(m_canvasFormat);
    m_canvasTarget.reset();
    m_canvas.reset(m_rhi->newTexture(format, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    m_backdrop.reset(m_rhi->newTexture(format, size, 1, QRhiTexture::UsedAsTransferSource));
    if (!m_canvas->create() || !m_backdrop->create()) {
        m_canvas.reset();
        m_backdrop.reset();
        return false;
    }
    // Las pasadas sucesivas sobre el lienzo conservan lo ya dibujado.
    m_canvasTarget.reset(m_rhi->newTextureRenderTarget({m_canvas.get()}, QRhiTextureRenderTarget::PreserveColorContents));
    if (!m_canvasPass)
        m_canvasPass.reset(m_canvasTarget->newCompatibleRenderPassDescriptor());
    m_canvasTarget->setRenderPassDescriptor(m_canvasPass.get());
    m_canvasTarget->create();

    if (!m_layerPipeline) {
        const auto layout = layerLayout();
        m_layerPipeline = makePipeline(m_rhi, "layer.frag.qsb", layout.get(), m_canvasPass.get(), 1, true);
        m_solidPipeline = makePipeline(m_rhi, "solid.frag.qsb", m_solidSrb.get(), m_canvasPass.get(), 1, false);
    }
    // La copia final y la de los scopes leen el lienzo nuevo.
    m_copySource = nullptr;
    if (m_blitSrb) {
        m_blitSrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                                                     m_blitUbuf.get()),
            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, m_canvas.get(), m_sampler.get()),
        });
        m_blitSrb->create();
    }
    for (auto& slot : m_slots) {
        // El fondo es una textura nueva que puede reutilizar la dirección de la anterior.
        std::fill(std::begin(slot->bound), std::end(slot->bound), nullptr);
        std::fill(std::begin(slot->base.bound), std::end(slot->base.bound), nullptr);
        std::fill(std::begin(slot->blurBound), std::end(slot->blurBound), nullptr);
        updateSlotBindings(*slot);
    }
    return true;
}

void Compositor::setRenderTarget(QRhiRenderPassDescriptor* renderPass, int sampleCount)
{
    ensureCommon();
    if (m_blitPipeline && m_targetPass && m_targetPass->isCompatible(renderPass) && m_sampleCount == sampleCount)
        return;
    m_targetPass = renderPass;
    m_sampleCount = sampleCount;
    if (!m_blitSrb)
        m_blitSrb.reset(m_rhi->newShaderResourceBindings());
    m_blitSrb->setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                                                 m_blitUbuf.get()),
        QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, m_canvas ? m_canvas.get() : m_dummy2D.get(),
                                                  m_sampler.get()),
    });
    m_blitSrb->create();
    m_blitPipeline = makePipeline(m_rhi, "canvas.frag.qsb", m_blitSrb.get(), renderPass, sampleCount, false);
    // Dibujo directo en el destino (sin lienzo intermedio) cuando ninguna capa lee su fondo.
    const auto layout = layerLayout();
    m_layerPipelineDirect = makePipeline(m_rhi, "layer.frag.qsb", layout.get(), renderPass, sampleCount, true);
    m_solidPipelineDirect = makePipeline(m_rhi, "solid.frag.qsb", m_solidSrb.get(), renderPass, sampleCount, false);
}

void Compositor::ensureSlotTextures(Slot& slot, const media::VideoFrame& f)
{
    const QSize size(f.width, f.height);
    slot.gpu0 = slot.gpu1 = nullptr;
    if (f.onGpu()) {
        // Vistas R8/RG8 (o R16/RG16) de los planos de la textura NV12 (o P010) del decodificador.
        auto it = slot.gpuViews.find(f.gpuTexture);
        if (it == slot.gpuViews.end() || it->second.luma->pixelSize() != size) {
            if (slot.gpuViews.size() > 64)
                slot.gpuViews.clear();
            const bool deep = f.format == media::PixelFormat::P016;
            Slot::GpuViews views;
            views.luma.reset(m_rhi->newTexture(deep ? QRhiTexture::R16 : QRhiTexture::R8, size));
            views.chroma.reset(m_rhi->newTexture(deep ? QRhiTexture::RG16 : QRhiTexture::RG8, QSize(f.width / 2, f.height / 2)));
            const QRhiTexture::NativeTexture native{quint64(reinterpret_cast<quintptr>(f.gpuTexture)), 0};
            if (!views.luma->createFrom(native) || !views.chroma->createFrom(native))
                return; // sin vistas: la capa no se dibuja (no debería ocurrir)
            it = slot.gpuViews.insert_or_assign(f.gpuTexture, std::move(views)).first;
        }
        slot.gpu0 = it->second.luma.get();
        slot.gpu1 = it->second.chroma.get();
        slot.format = f.format;
        return;
    }
    if (slot.tex0 && slot.format == f.format && slot.tex0->pixelSize() == size)
        return;
    slot.format = f.format;
    if (f.isRgb()) {
        slot.tex0.reset(m_rhi->newTexture(f.format == media::PixelFormat::RGBA16F ? QRhiTexture::RGBA16F : QRhiTexture::RGBA8, size));
        slot.tex0->create();
        slot.tex1.reset();
    } else if (f.format == media::PixelFormat::P016) { // 10 bits o más: planos de 16 bits
        slot.tex0.reset(m_rhi->newTexture(QRhiTexture::R16, size));
        slot.tex0->create();
        slot.tex1.reset(m_rhi->newTexture(QRhiTexture::RG16, QSize((f.width + 1) / 2, (f.height + 1) / 2)));
        slot.tex1->create();
    } else {
        slot.tex0.reset(m_rhi->newTexture(QRhiTexture::R8, size));
        slot.tex0->create();
        slot.tex1.reset(m_rhi->newTexture(QRhiTexture::RG8, QSize((f.width + 1) / 2, (f.height + 1) / 2)));
        slot.tex1->create();
    }
    slot.uploaded.reset();
}

void Compositor::ensureSlotLut(Slot& slot, const std::shared_ptr<const color::Lut3D>& lut, QRhiResourceUpdateBatch* updates)
{
    slot.useLut = lut && lut->size >= 2;
    if (!slot.useLut || slot.lutUploaded == lut)
        return;
    const int n = lut->size;
    if (!slot.lutTex || slot.lutTex->pixelSize() != QSize(n, n) || slot.lutTex->depth() != n) {
        slot.lutTex.reset(m_rhi->newTexture(QRhiTexture::RGBA16F, n, n, n, 1, QRhiTexture::ThreeDimensional));
        slot.lutTex->create();
    }
    // Una subida por corte de profundidad (en texturas 3D, `layer` es el corte).
    const size_t sliceValues = size_t(n) * size_t(n) * 4;
    QVarLengthArray<QRhiTextureUploadEntry, 64> entries;
    for (int z = 0; z < n; ++z) {
        QByteArray bytes(qsizetype(sliceValues * sizeof(qfloat16)), Qt::Uninitialized);
        qFloatToFloat16(reinterpret_cast<qfloat16*>(bytes.data()), lut->rgba.data() + size_t(z) * sliceValues, qsizetype(sliceValues));
        entries.append(QRhiTextureUploadEntry(z, 0, QRhiTextureSubresourceUploadDescription(bytes)));
    }
    QRhiTextureUploadDescription desc;
    desc.setEntries(entries.cbegin(), entries.cend());
    updates->uploadTexture(slot.lutTex.get(), desc);
    slot.lutUploaded = lut;
}

void Compositor::ensureSlotMask(Slot& slot, const std::shared_ptr<const engine::MaskImage>& mask, QRhiResourceUpdateBatch* updates)
{
    slot.useMaskTex = mask && mask->width > 0 && mask->height > 0;
    if (!slot.useMaskTex || slot.maskUploaded == mask)
        return;
    const QSize size(mask->width, mask->height);
    if (!slot.maskTex || slot.maskTex->pixelSize() != size) {
        slot.maskTex.reset(m_rhi->newTexture(QRhiTexture::R8, size));
        slot.maskTex->create();
    }
    updates->uploadTexture(slot.maskTex.get(),
                           QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(
                                                            QByteArray::fromRawData(reinterpret_cast<const char*>(mask->alpha.data()),
                                                                                    qsizetype(mask->alpha.size())))));
    slot.maskUploaded = mask; // mantiene vivos los datos hasta la subida
}

void Compositor::prepareNested(Slot& slot, int index, const engine::FrameBundle& nested, QSize size)
{
    Slot::Side& side = slot.sides[index];
    if (!side.texture || side.texture->pixelSize() != size) {
        side.target.reset();
        side.texture.reset(m_rhi->newTexture(QRhiTexture::Format(m_canvasFormat), size, 1, QRhiTexture::RenderTarget));
        side.texture->create();
        side.target.reset(m_rhi->newTextureRenderTarget({side.texture.get()}));
        if (!side.pass)
            side.pass.reset(side.target->newCompatibleRenderPassDescriptor());
        side.target->setRenderPassDescriptor(side.pass.get());
        side.target->create();
        // La textura nueva puede reutilizar la dirección de la anterior: los enlaces se rehacen.
        std::fill(std::begin(slot.bound), std::end(slot.bound), nullptr);
        std::fill(std::begin(slot.base.bound), std::end(slot.base.bound), nullptr);
        std::fill(std::begin(slot.mix.bound), std::end(slot.mix.bound), nullptr);
        std::fill(std::begin(slot.blurBound), std::end(slot.blurBound), nullptr);
    }
    if (!side.child) {
        side.child = std::make_unique<Compositor>(m_rhi);
        side.child->m_transparent = true;
        side.child->setRenderTarget(side.pass.get(), 1);
    }
    side.updates = m_rhi->nextResourceUpdateBatch();
    side.child->prepare(nested, side.updates, size, QRectF(QPointF(0, 0), QSizeF(size)));
}

QMatrix4x4 Compositor::fullQuad(QSize target) const
{
    // La fila 0 de cada imagen es la de arriba, como en las texturas subidas desde memoria.
    const double half = target.height() / 2.0;
    return placement(m_rhi, QPointF(target.width() / 2.0, half),
                     QSizeF(target.width() / 2.0, m_rhi->isYUpInFramebuffer() ? -half : half), 0.0, target);
}

bool Compositor::ensureImage(Slot& slot, FxImage& image, QSize size, quint32 uniformSize)
{
    if (!image.ubuf) {
        image.ubuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, uniformSize));
        image.ubuf->create();
    }
    if (image.texture && image.texture->pixelSize() == size)
        return true;
    image.target.reset();
    image.texture.reset(m_rhi->newTexture(QRhiTexture::Format(m_canvasFormat), size, 1, QRhiTexture::RenderTarget));
    if (!image.texture->create()) {
        image.texture.reset();
        return false;
    }
    image.target.reset(m_rhi->newTextureRenderTarget({image.texture.get()}));
    if (!m_fxPass)
        m_fxPass.reset(image.target->newCompatibleRenderPassDescriptor());
    image.target->setRenderPassDescriptor(m_fxPass.get());
    // La textura nueva puede reutilizar la dirección de la anterior: los enlaces se rehacen.
    std::fill(std::begin(image.bound), std::end(image.bound), nullptr);
    for (auto& pass : slot.passes)
        std::fill(std::begin(pass->bound), std::end(pass->bound), nullptr);
    std::fill(std::begin(slot.bound), std::end(slot.bound), nullptr);
    std::fill(std::begin(slot.blurBound), std::end(slot.blurBound), nullptr);
    return image.target->create();
}

// Pasada que mezcla los dos lados de una transición (o lo recortado y su mate) en `mix`.
void Compositor::prepareTransition(Slot& slot, const std::string& name, double progress, QSize size,
                                   QRhiResourceUpdateBatch* updates)
{
    if (!ensureImage(slot, slot.mix, size, sizeof(FxUniforms)))
        return;
    FxUniforms u{};
    const QMatrix4x4 mvp = fullQuad(size);
    std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
    setVec(u.info, float(progress), float(double(size.width()) / size.height()));
    updates->updateDynamicBuffer(slot.mix.ubuf.get(), 0, sizeof(FxUniforms), &u);
    QRhiTexture* want[5] = {slot.sides[0].texture.get(), slot.sides[1].texture.get(), nullptr, nullptr, nullptr};
    if (!slot.mix.srb || !std::equal(std::begin(want), std::end(want), std::begin(slot.mix.bound))) {
        if (!slot.mix.srb)
            slot.mix.srb.reset(m_rhi->newShaderResourceBindings());
        setEffectBindings(*slot.mix.srb, slot.mix.ubuf.get(), want[0], want[1]);
        std::copy(std::begin(want), std::end(want), std::begin(slot.mix.bound));
    }
    auto& pipeline = m_transitionPipelines[name];
    if (!pipeline) {
        const std::string shader = name + ".frag.qsb";
        pipeline = makePipeline(m_rhi, shader.c_str(), slot.mix.srb.get(), m_fxPass.get(), 1, false, "effect.vert.qsb");
    }
    slot.mixPipeline = pipeline.get();
}
void Compositor::updateSlotBindings(Slot& slot)
{
    QRhiTexture* source0 = slot.adjustment ? m_backdrop.get()
                           : slot.mixing ? slot.mix.texture.get()
                           : slot.nested ? slot.sides[0].texture.get()
                           : slot.gpu0 ? slot.gpu0 : slot.tex0.get();
    const bool ownImage = slot.nested || slot.adjustment; // imagen RGBA hecha aquí
    QRhiTexture* source1 = slot.gpu1 && !ownImage ? slot.gpu1 : slot.tex1 && !ownImage ? slot.tex1.get() : m_dummy2D.get();
    QRhiTexture* lut = slot.useLut ? slot.lutTex.get() : m_dummy3D.get();
    // Con efectos, la composición lee su resultado (color ya corregido).
    QRhiTexture* want[5] = {
        slot.fxOutput ? slot.fxOutput : source0,
        slot.fxOutput ? m_dummy2D.get() : source1,
        slot.fxOutput ? m_dummy3D.get() : lut,
        slot.blends && m_backdrop ? m_backdrop.get() : m_dummy2D.get(),
        slot.useMaskTex ? slot.maskTex.get() : m_dummy2D.get(),
    };
    if (slot.blurSamples > 0) {
        // Las posiciones leen lo que leería la capa (sin fondo: se funde al componer la suma).
        QRhiTexture* sample[5] = {want[0], want[1], want[2], m_dummy2D.get(), want[4]};
        if (sample[0]
            && (!slot.blur.srb || !std::equal(std::begin(sample), std::end(sample), std::begin(slot.blurBound)))) {
            if (!slot.blur.srb)
                slot.blur.srb.reset(m_rhi->newShaderResourceBindings());
            setLayerBindings(*slot.blur.srb,
                             QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                                 0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                                 slot.blur.ubuf.get(), kUniformSize),
                             sample);
            std::copy(std::begin(sample), std::end(sample), std::begin(slot.blurBound));
        }
        QRhiTexture* sum[5] = {slot.blur.texture.get(), m_dummy2D.get(), m_dummy3D.get(), want[3], m_dummy2D.get()};
        bindLayer(slot.srb, slot.bound, slot.ubuf.get(), sum);
    } else {
        bindLayer(slot.srb, slot.bound, slot.ubuf.get(), want);
    }
    if (slot.fxOutput) {
        QRhiTexture* base[5] = {source0, source1, lut, m_dummy2D.get(), m_dummy2D.get()};
        bindLayer(slot.base.srb, slot.base.bound, slot.base.ubuf.get(), base);
    }
}

void Compositor::bindLayer(std::unique_ptr<QRhiShaderResourceBindings>& srb, QRhiTexture* (&bound)[5], QRhiBuffer* ubuf,
                           QRhiTexture* const (&want)[5])
{
    if (!want[0] || (srb && std::equal(std::begin(want), std::end(want), std::begin(bound))))
        return;
    if (!srb)
        srb.reset(m_rhi->newShaderResourceBindings());
    setLayerBindings(*srb,
                     QRhiShaderResourceBinding::uniformBuffer(
                         0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage, ubuf),
                     want);
    std::copy(std::begin(want), std::end(want), std::begin(bound));
}

void Compositor::setLayerBindings(QRhiShaderResourceBindings& srb, const QRhiShaderResourceBinding& uniforms,
                                  QRhiTexture* const (&textures)[5])
{
    const auto frag = QRhiShaderResourceBinding::FragmentStage;
    srb.setBindings({
        uniforms,
        QRhiShaderResourceBinding::sampledTexture(1, frag, textures[0], m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(2, frag, textures[1], m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(3, frag, textures[2], m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(4, frag, textures[3], m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(5, frag, textures[4], m_sampler.get()),
    });
    srb.create();
}

bool Compositor::prepareMotionBlur(Slot& slot, const std::vector<QMatrix4x4>& places, const void* layerUniforms,
                                   QRhiResourceUpdateBatch* updates)
{
    // Un tramo de uniformes por posición.
    const quint32 stride = m_rhi->ubufAligned(kUniformSize);
    if (!ensureImage(slot, slot.blur, m_canvasRect.size(), stride * kMaxMotionSamples))
        return false;
    Uniforms u = *static_cast<const Uniforms*>(layerUniforms);
    u.params[0] /= float(places.size()); // cada posición aporta su parte
    u.params[1] = 0.0f;                  // la fusión actúa al componer la suma
    // La imagen acumulada se guarda como las demás intermedias: la fila 0 es la de arriba.
    QMatrix4x4 flip;
    if (m_rhi->isYUpInFramebuffer())
        flip.scale(1.0f, -1.0f, 1.0f);
    for (size_t i = 0; i < places.size(); ++i) {
        const QMatrix4x4 mvp = flip * places[i];
        std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
        updates->updateDynamicBuffer(slot.blur.ubuf.get(), quint32(i) * stride, kUniformSize, &u);
    }
    slot.blurSamples = places.size();
    return true;
}

void Compositor::renderMotionBlur(QRhiCommandBuffer* cb, Slot& slot)
{
    if (!slot.blur.srb) // sin imagen de la capa que sumar
        return;
    if (!m_motionPipeline) {
        // Suma de color premultiplicado: la media de las posiciones, sin que el orden importe.
        QRhiGraphicsPipeline::TargetBlend add;
        add.enable = true;
        add.srcColor = QRhiGraphicsPipeline::SrcAlpha;
        add.dstColor = QRhiGraphicsPipeline::One;
        add.srcAlpha = QRhiGraphicsPipeline::One;
        add.dstAlpha = QRhiGraphicsPipeline::One;
        m_motionPipeline.reset(m_rhi->newGraphicsPipeline());
        m_motionPipeline->setShaderStages({
            {QRhiShaderStage::Vertex, loadShader(QStringLiteral("layer.vert.qsb"))},
            {QRhiShaderStage::Fragment, loadShader(QStringLiteral("layer.frag.qsb"))},
        });
        m_motionPipeline->setVertexInputLayout(quadLayout());
        m_motionPipeline->setTopology(QRhiGraphicsPipeline::TriangleStrip);
        m_motionPipeline->setTargetBlends({add});
        m_motionPipeline->setShaderResourceBindings(slot.blur.srb.get());
        m_motionPipeline->setRenderPassDescriptor(m_fxPass.get());
        m_motionPipeline->create();
    }
    const QSize size = slot.blur.texture->pixelSize();
    const quint32 stride = m_rhi->ubufAligned(kUniformSize);
    const QRhiCommandBuffer::VertexInput input(m_vbuf.get(), 0);
    cb->beginPass(slot.blur.target.get(), QColor(0, 0, 0, 0), {1.0f, 0});
    cb->setGraphicsPipeline(m_motionPipeline.get());
    cb->setViewport(QRhiViewport(0, 0, float(size.width()), float(size.height())));
    cb->setVertexInput(0, 1, &input);
    for (size_t i = 0; i < slot.blurSamples; ++i) {
        const QRhiCommandBuffer::DynamicOffset offset(0, quint32(i) * stride);
        cb->setShaderResources(slot.blur.srb.get(), 1, &offset);
        cb->draw(4);
    }
    cb->endPass();
    ++m_lastPassCount;
}

// Prepara las imágenes y los uniformes de los efectos de una capa. `layer` son sus uniformes de
// composición: la imagen base se dibuja con ellos pero a pantalla completa y sin recorte, máscara,
// opacidad ni fusión, que se aplican después, al componer el resultado.
void Compositor::prepareEffects(Slot& slot, const std::vector<FxPass>& plan, QSize size, double time, const void* layerUniforms,
                                QRhiResourceUpdateBatch* updates)
{
    if (!ensureImage(slot, slot.base, size, kUniformSize))
        return;
    Uniforms base = *static_cast<const Uniforms*>(layerUniforms);
    const QMatrix4x4 mvp = fullQuad(size);
    std::memcpy(base.mvp, mvp.constData(), sizeof(base.mvp));
    setVec(base.crop, 0.0f, 0.0f, 1.0f, 1.0f);
    base.params[0] = 1.0f; // opacidad
    base.params[1] = 0.0f; // fusión normal
    base.canvas[2] = 0.0f; // los efectos trabajan sobre la señal, no sobre luz lineal
    setVec(base.mask0, 0.0f);
    updates->updateDynamicBuffer(slot.base.ubuf.get(), 0, kUniformSize, &base);

    QRhiTexture* previous = slot.base.texture.get();
    QRhiTexture* start = previous; // entrada del efecto en curso
    while (slot.passes.size() < plan.size())
        slot.passes.push_back(std::make_unique<FxImage>());
    for (size_t i = 0; i < plan.size(); ++i) {
        const FxPass& pass = plan[i];
        FxImage& image = *slot.passes[i];
        const QSize out((size.width() + pass.divide - 1) / pass.divide, (size.height() + pass.divide - 1) / pass.divide);
        if (!ensureImage(slot, image, out, sizeof(FxUniforms)))
            return;
        image.program = int(pass.program);
        FxUniforms u{};
        const QMatrix4x4 m = fullQuad(out);
        std::memcpy(u.mvp, m.constData(), sizeof(u.mvp));
        setVec(u.info, float(pass.kind), float(time), float(double(size.width()) / size.height()));
        const QSize in = previous->pixelSize();
        setVec(u.size, 1.0f / float(in.width()), 1.0f / float(in.height()), 1.0f / float(out.width()), 1.0f / float(out.height()));
        std::copy(pass.p.begin(), pass.p.end(), u.p);
        std::copy(pass.c0.begin(), pass.c0.end(), u.c0);
        std::copy(pass.c1.begin(), pass.c1.end(), u.c1);
        updates->updateDynamicBuffer(image.ubuf.get(), 0, sizeof(FxUniforms), &u);

        QRhiTexture* want[5] = {previous, pass.original ? start : m_dummy2D.get(), nullptr, nullptr, nullptr};
        if (!image.srb || !std::equal(std::begin(want), std::end(want), std::begin(image.bound))) {
            if (!image.srb)
                image.srb.reset(m_rhi->newShaderResourceBindings());
            setEffectBindings(*image.srb, image.ubuf.get(), want[0], want[1]);
            std::copy(std::begin(want), std::end(want), std::begin(image.bound));
        }
        previous = image.texture.get();
        if (pass.endsEffect)
            start = previous;
    }
    slot.activePasses = plan.size();
    slot.fxOutput = previous;

    if (!m_fxBasePipeline) {
        const auto layout = layerLayout();
        m_fxBasePipeline = makePipeline(m_rhi, "layer.frag.qsb", layout.get(), m_fxPass.get(), 1, true);
        std::unique_ptr<QRhiShaderResourceBindings> fx(m_rhi->newShaderResourceBindings());
        setEffectBindings(*fx, slot.passes[0]->ubuf.get(), m_dummy2D.get(), m_dummy2D.get());
        static constexpr const char* kPrograms[kFxProgramCount] = {"effect_filter.frag.qsb", "effect_color.frag.qsb",
                                                                   "effect_style.frag.qsb", "effect_distort.frag.qsb"};
        for (int i = 0; i < kFxProgramCount; ++i)
            m_fxPipelines[i] = makePipeline(m_rhi, kPrograms[i], fx.get(), m_fxPass.get(), 1, false, "effect.vert.qsb");
    }
}

void Compositor::setEffectBindings(QRhiShaderResourceBindings& srb, QRhiBuffer* ubuf, QRhiTexture* input, QRhiTexture* original)
{
    const auto frag = QRhiShaderResourceBinding::FragmentStage;
    srb.setBindings({
        QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | frag, ubuf),
        QRhiShaderResourceBinding::sampledTexture(1, frag, input, m_sampler.get()),
        QRhiShaderResourceBinding::sampledTexture(2, frag, original, m_sampler.get()),
    });
    srb.create();
}

void Compositor::prepare(const engine::FrameBundle& bundle, QRhiResourceUpdateBatch* updates, QSize targetSize, QRectF canvasRect)
{
    ensureCommon();
    if (!m_vbufUploaded) {
        updates->uploadStaticBuffer(m_vbuf.get(), kQuad);
        m_vbufUploaded = true;
    }
    m_targetSize = targetSize;
    // Lienzo en píxeles enteros del destino: la copia final es exacta, píxel a píxel.
    m_canvasRect = QRect(QPoint(qRound(canvasRect.left()), qRound(canvasRect.top())),
                         QPoint(qRound(canvasRect.right()) - 1, qRound(canvasRect.bottom()) - 1));
    m_canvasRect = m_canvasRect.intersected(QRect(QPoint(0, 0), targetSize));
    m_activeLayers = 0;
    if (m_canvasRect.isEmpty() || !ensureCanvas(m_canvasRect.size())) {
        m_canvasRect = {};
        return;
    }
    const QSize canvasSize = m_canvasRect.size();
    const QRectF canvas(QPointF(0, 0), QSizeF(canvasSize));

    Uniforms u{};
    // Fondo negro del lienzo.
    {
        const QMatrix4x4 mvp = placement(m_rhi, canvas.center(), canvas.size() / 2, 0.0, canvasSize);
        std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
        setVec(u.yuvToRgb, 0, 0, 0, m_transparent ? 0.0f : 1.0f); // primera columna = RGBA
        updates->updateDynamicBuffer(m_solidUbuf.get(), 0, kUniformSize, &u);
    }
    // Copia final al rectángulo del lienzo en el destino.
    {
        Uniforms b{};
        const QMatrix4x4 mvp = placement(m_rhi, QRectF(m_canvasRect).center(), QSizeF(canvasSize) / 2, 0.0, targetSize);
        std::memcpy(b.mvp, mvp.constData(), sizeof(b.mvp));
        setVec(b.params, m_rhi->isYUpInFramebuffer() ? 1.0f : 0.0f, m_transparent ? 1.0f : 0.0f);
        m_displayConvert = m_sdrDisplay && !m_hdrDisplay && bundle.colorMode != core::ColorMode::SDR;
        setVec(b.signal, m_displayConvert ? float(int(bundle.colorMode)) : 0.0f, m_hdrDisplay ? 1.0f : 0.0f, m_sdrWhiteNits,
               m_peakNits);
        m_linear = bundle.linearLight;
        m_projectSignal = int(bundle.colorMode);
        setVec(b.canvas, 0.0f, 0.0f, m_linear ? 1.0f : 0.0f, float(m_projectSignal));
        updates->updateDynamicBuffer(m_blitUbuf.get(), 0, kUniformSize, &b);
    }

    for (const engine::LayerFrame& layer : bundle.layers) {
        if ((!layer.frame && !layer.nested && !layer.adjustment) || layer.opacity <= 0.0)
            continue;
        if (m_slots.size() <= m_activeLayers) {
            auto slot = std::make_unique<Slot>();
            slot->ubuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformSize));
            slot->ubuf->create();
            m_slots.push_back(std::move(slot));
        }
        Slot& slot = *m_slots[m_activeLayers++];
        slot.nested = layer.nested != nullptr;
        slot.mixing = slot.nested && layer.nestedTo != nullptr;
        slot.adjustment = layer.adjustment;
        const bool ownImage = slot.nested || slot.adjustment;
        static const media::VideoFrame kNestedFormat = [] {
            media::VideoFrame f;
            f.format = media::PixelFormat::RGBA;
            return f;
        }();
        media::VideoFrame nestedInfo = kNestedFormat; // tamaño y aspecto de la secuencia anidada
        if (slot.adjustment) {
            nestedInfo.width = bundle.canvasWidth;
            nestedInfo.height = bundle.canvasHeight;
        }
        if (slot.nested) {
            nestedInfo.width = layer.nested->canvasWidth;
            nestedInfo.height = layer.nested->canvasHeight;
            prepareNested(slot, 0, *layer.nested, canvasSize);
            if (slot.mixing) {
                prepareNested(slot, 1, *layer.nestedTo, canvasSize);
                if (layer.trackMatte != core::TrackMatte::None)
                    prepareTransition(slot, "track_matte", double(int(layer.trackMatte)), canvasSize, updates);
                else
                    prepareTransition(slot, "transitions/" + layer.transition, layer.progress, canvasSize, updates);
            }
        }
        const media::VideoFrame& f = ownImage ? nestedInfo : *layer.frame;
        if (!ownImage)
            ensureSlotTextures(slot, f);
        else
            slot.gpu0 = slot.gpu1 = nullptr;
        if (!ownImage && !f.onGpu() && slot.uploaded != layer.frame) {
            // fromRawData evita copiar; `uploaded` mantiene vivos los datos hasta que se suben.
            auto raw = [](const std::vector<uint8_t>& v) {
                return QRhiTextureSubresourceUploadDescription(
                    QByteArray::fromRawData(reinterpret_cast<const char*>(v.data()), qsizetype(v.size())));
            };
            if (f.isRgb()) {
                updates->uploadTexture(slot.tex0.get(), QRhiTextureUploadEntry(0, 0, raw(f.rgba)));
            } else {
                updates->uploadTexture(slot.tex0.get(), QRhiTextureUploadEntry(0, 0, raw(f.y)));
                updates->uploadTexture(slot.tex1.get(), QRhiTextureUploadEntry(0, 0, raw(f.uv)));
            }
            slot.uploaded = layer.frame;
        }
        ensureSlotLut(slot, layer.lut, updates);
        ensureSlotMask(slot, layer.maskImage, updates);
        slot.blends = layer.blend != core::BlendMode::Normal;

        // Efectos: la capa se compone sola a su resolución en pantalla (más si está ampliada, sin
        // pasar de la de la fuente) y sobre esa imagen se encadenan las pasadas.
        QSize effectSize;
        std::vector<FxPass> plan;
        if (!layer.effects.empty() && f.width > 0 && f.height > 0) {
            const double aspect = f.displayAspect();
            const double fitHeight = fitRect(canvas.size(), aspect).height();
            const double zoom = std::clamp(layer.transform.scale * layer.transform.stabZoom, 1.0, kMaxEffectZoom);
            const double height = std::min(fitHeight * zoom, std::max(fitHeight, double(f.height)));
            const int limit = m_rhi->resourceLimit(QRhi::TextureSizeMax);
            effectSize = QSize(std::clamp(int(std::lround(height * aspect)), 2, limit), std::clamp(int(std::lround(height)), 2, limit));
            plan = planEffects(layer.effects, effectSize);
        }
        slot.fxOutput = nullptr;
        slot.activePasses = 0;
        slot.blurSamples = 0;

        auto placeAt = [&](const core::LayerTransform& t) {
            if (layer.pinned)
                return pinPlacement(m_rhi, canvas, layer.pin, canvasSize);
            const LayerGeometry g = layerGeometry(canvas, f.displayAspect(), t);
            return placement(m_rhi, g.center, g.halfSize, g.rotation, canvasSize);
        };
        const QMatrix4x4 mvp = placeAt(layer.transform);
        const auto rowMajor = media::yuvToRgbMatrix(f.colorSpace, f.fullRange, f.format == media::PixelFormat::P016);
        const QMatrix4x4 colorMatrix(rowMajor.data());
        std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
        std::memcpy(u.yuvToRgb, colorMatrix.constData(), sizeof(u.yuvToRgb));
        setVec(u.crop, float(layer.crop.left), float(layer.crop.top), float(layer.crop.right), float(layer.crop.bottom));
        setVec(u.params, float(std::clamp(layer.opacity, 0.0, 1.0)), float(int(layer.blend)), slot.useLut ? 1.0f : 0.0f,
               f.isRgb() ? 1.0f : 0.0f);
        const core::ChromaKey& key = layer.chromaKey;
        const auto keyChroma = color::chroma(color::argbToRgb(key.color));
        setVec(u.key, key.enabled ? 1.0f : 0.0f, float(key.tolerance), float(key.softness), float(key.spill));
        // keyChroma.w: la textura trae el color premultiplicado (secuencia anidada o el lienzo).
        setVec(u.keyChroma, keyChroma[0], keyChroma[1], float(f.displayAspect()), ownImage ? 1.0f : 0.0f);
        if (slot.useMaskTex) {
            setVec(u.mask0, 5.0f);
            setVec(u.mask1, 0.0f);
        } else if (layer.masks.size() == 1 && layer.masks[0].shape != core::MaskShape::Path) {
            const core::LayerMask& m = layer.masks[0];
            setVec(u.mask0, float(int(m.shape)), m.invert ? 1.0f : 0.0f, float(m.feather), float(m.rotation * std::numbers::pi / 180.0));
            setVec(u.mask1, float(m.x), float(m.y), float(m.width), float(m.height));
        } else {
            setVec(u.mask0, 0.0f);
            setVec(u.mask1, 0.0f);
        }
        const float n = slot.useLut ? float(layer.lut->size) : 2.0f;
        setVec(u.lutCoord, (n - 1.0f) / n, 0.5f / n);
        setVec(u.canvas, 1.0f / float(canvasSize.width()), 1.0f / float(canvasSize.height()), m_linear ? 1.0f : 0.0f);
        // Señal de la fuente → la del proyecto. Las imágenes y títulos son SDR Rec.709; las secuencias
        // anidadas ya están en la del proyecto; con OCIO, la LUT ya hace la conversión. El video que
        // pasó por efectos OpenFX en coma flotante (RGBA16F) conserva su señal.
        const bool video = !ownImage && f.format != media::PixelFormat::RGBA;
        const auto source = video && f.transfer == media::Transfer::PQ  ? color::Signal::PQ
                            : video && f.transfer == media::Transfer::HLG ? color::Signal::HLG
                                                                          : color::Signal::SDR;
        const bool source2020 = video && f.colorSpace == media::ColorSpace::BT2020;
        const bool convert = !ownImage && !layer.rawSignal && color::needsConversion(source, source2020, bundle.colorMode);
        setVec(u.signal, float(int(source)), source2020 ? 1.0f : 0.0f, float(int(bundle.colorMode)), convert ? 1.0f : 0.0f);
        setVec(u.repair, float(layer.denoise), float(-layer.lens), float(layer.gain));
        // La copia del lienzo puede estar en luz lineal y, según la API gráfica, boca abajo.
        setVec(u.texel, 1.0f / float(std::max(1, f.width)), 1.0f / float(std::max(1, f.height)),
               slot.adjustment && m_linear ? 1.0f : 0.0f, slot.adjustment && m_rhi->isYUpInFramebuffer() ? 1.0f : 0.0f);
        if (!plan.empty())
            prepareEffects(slot, plan, effectSize, layer.effectTime, &u, updates);
        Uniforms composed = u;
        if (slot.fxOutput) {
            // La imagen de los efectos ya trae color, croma y reparación: queda componerla.
            composed.params[2] = 0.0f; // sin LUT
            composed.params[3] = 1.0f; // RGBA
            composed.key[0] = 0.0f;
            composed.keyChroma[3] = 1.0f; // color premultiplicado
            composed.signal[3] = 0.0f;
            composed.texel[2] = composed.texel[3] = 0.0f; // ya en señal y derecha
            setVec(composed.repair, 0.0f, 0.0f, 1.0f);
        }
        // Desenfoque de movimiento: las posiciones que hagan falta según lo que recorre en pantalla.
        const double travel = layer.motion.size() > 1 && !slot.adjustment
                                  ? motionTravel(canvas, f.displayAspect(), layer.transform, layer.motion)
                                  : 0.0;
        if (travel >= 1.0) {
            const int count = std::clamp(int(std::ceil(travel / kMotionSpacing)) + 1, 2, kMaxMotionSamples);
            std::vector<QMatrix4x4> places;
            places.reserve(size_t(count));
            for (int i = 0; i < count; ++i)
                places.push_back(placeAt(movedTransform(layer.transform, layer.motion, (i + 0.5) / count)));
            if (prepareMotionBlur(slot, places, &composed, updates)) {
                // La suma ocupa el lienzo entero, con color premultiplicado y ya recortada,
                // enmascarada y con su opacidad: solo queda fundirla con lo de debajo.
                const QMatrix4x4 full = placement(m_rhi, canvas.center(), canvas.size() / 2, 0.0, canvasSize);
                std::memcpy(composed.mvp, full.constData(), sizeof(composed.mvp));
                setVec(composed.crop, 0.0f, 0.0f, 1.0f, 1.0f);
                composed.params[0] = 1.0f; // opacidad
                composed.params[2] = 0.0f; // sin LUT
                composed.params[3] = 1.0f; // RGBA
                composed.key[0] = 0.0f;
                composed.keyChroma[3] = 1.0f; // color premultiplicado
                composed.signal[3] = 0.0f;
                setVec(composed.mask0, 0.0f);
                setVec(composed.repair, 0.0f, 0.0f, 1.0f);
                // Se sumó como se compone (en luz lineal, si es el caso) y ya queda derecha.
                composed.texel[2] = m_linear ? 1.0f : 0.0f;
                composed.texel[3] = 0.0f;
            }
        }
        updateSlotBindings(slot);
        updates->updateDynamicBuffer(slot.ubuf.get(), 0, kUniformSize, &composed);
    }
}

void Compositor::drawQuad(QRhiCommandBuffer* cb, QRhiGraphicsPipeline* pipeline, QRhiShaderResourceBindings* srb, QSize viewport)
{
    drawQuad(cb, pipeline, srb, QRhiViewport(0, 0, float(viewport.width()), float(viewport.height())));
}

void Compositor::drawQuad(QRhiCommandBuffer* cb, QRhiGraphicsPipeline* pipeline, QRhiShaderResourceBindings* srb,
                          const QRhiViewport& viewport)
{
    const QRhiCommandBuffer::VertexInput input(m_vbuf.get(), 0);
    cb->setGraphicsPipeline(pipeline);
    cb->setViewport(viewport);
    cb->setShaderResources(srb);
    cb->setVertexInput(0, 1, &input);
    cb->draw(4);
}

void Compositor::renderEffects(QRhiCommandBuffer* cb, Slot& slot)
{
    const QColor clear(0, 0, 0, 0);
    cb->beginPass(slot.base.target.get(), clear, {1.0f, 0});
    drawQuad(cb, m_fxBasePipeline.get(), slot.base.srb.get(), slot.base.texture->pixelSize());
    cb->endPass();
    for (size_t i = 0; i < slot.activePasses; ++i) {
        FxImage& image = *slot.passes[i];
        cb->beginPass(image.target.get(), clear, {1.0f, 0});
        drawQuad(cb, m_fxPipelines[image.program].get(), image.srb.get(), image.texture->pixelSize());
        cb->endPass();
    }
    m_lastPassCount += int(slot.activePasses) + 1;
}

void Compositor::render(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const QColor& clearColor, QRhiResourceUpdateBatch* updates,
                        QRhiResourceUpdateBatch* afterFinal)
{
    m_lastPassCount = 0;
    m_canvasValid = false;
    // Las secuencias anidadas se componen antes, cada una en su textura.
    for (size_t j = 0; j < m_activeLayers; ++j) {
        Slot& slot = *m_slots[j];
        for (int i = 0; slot.nested && i < (slot.mixing ? 2 : 1); ++i) {
            Slot::Side& side = slot.sides[i];
            side.child->render(cb, side.target.get(), QColor(0, 0, 0, 0), side.updates);
            m_lastPassCount += side.child->lastPassCount();
            side.updates = nullptr;
        }
    }
    if (m_canvasRect.isEmpty() || !m_canvasTarget || !m_blitPipeline) {
        cb->beginPass(target, clearColor, {1.0f, 0}, updates);
        cb->endPass(afterFinal);
        m_lastPassCount = 1;
        return;
    }
    // Imágenes de las transiciones y de los efectos, cada una antes de que la composición la lea (las
    // de las capas de ajuste necesitan lo de debajo y van entre las pasadas del lienzo).
    for (size_t j = 0; j < m_activeLayers; ++j) {
        Slot& slot = *m_slots[j];
        if (slot.adjustment || (!slot.fxOutput && !slot.mixing && !slot.blurSamples))
            continue;
        if (updates) { // texturas y uniformes tienen que estar subidos antes de la primera pasada
            cb->resourceUpdate(updates);
            updates = nullptr;
        }
        const QColor clear(0, 0, 0, 0);
        if (slot.mixing) {
            cb->beginPass(slot.mix.target.get(), clear, {1.0f, 0});
            drawQuad(cb, slot.mixPipeline, slot.mix.srb.get(), slot.mix.texture->pixelSize());
            cb->endPass();
            ++m_lastPassCount;
        }
        if (slot.fxOutput)
            renderEffects(cb, slot);
        if (slot.blurSamples)
            renderMotionBlur(cb, slot);
    }
    const QSize canvasSize = m_canvasRect.size();
    // Capas que leen el lienzo que tienen debajo.
    auto readsCanvas = [](const Slot& slot) { return slot.blends || slot.adjustment; };
    const bool anyReads = std::any_of(m_slots.begin(), m_slots.begin() + std::ptrdiff_t(m_activeLayers),
                                      [&](const auto& slot) { return readsCanvas(*slot); });
    if (!anyReads && !m_retainCanvas && !m_displayConvert && !m_linear && !m_hdrDisplay) {
        // Una sola pasada sobre el destino; el lienzo es una región de él (QRhi cuenta y desde abajo).
        const QRhiViewport vp(float(m_canvasRect.x()), float(m_targetSize.height() - m_canvasRect.y() - m_canvasRect.height()),
                              float(canvasSize.width()), float(canvasSize.height()));
        cb->beginPass(target, clearColor, {1.0f, 0}, updates);
        drawQuad(cb, m_solidPipelineDirect.get(), m_solidSrb.get(), vp);
        for (size_t j = 0; j < m_activeLayers; ++j)
            drawQuad(cb, m_layerPipelineDirect.get(), m_slots[j]->srb.get(), vp);
        cb->endPass(afterFinal);
        ++m_lastPassCount;
        return;
    }
    m_canvasValid = true;
    // Pasadas sobre el lienzo: una nueva antes de cada capa que necesita leer lo que tiene debajo.
    size_t i = 0;
    bool first = true;
    while (first || i < m_activeLayers) {
        QRhiResourceUpdateBatch* batch = updates;
        if (!first) {
            batch = m_rhi->nextResourceUpdateBatch();
            batch->copyTexture(m_backdrop.get(), m_canvas.get());
            Slot& slot = *m_slots[i];
            if (slot.adjustment && slot.fxOutput) { // sus efectos parten de la copia recién hecha
                cb->resourceUpdate(batch);
                batch = nullptr;
                renderEffects(cb, slot);
            }
        }
        cb->beginPass(m_canvasTarget.get(), Qt::black, {1.0f, 0}, batch);
        ++m_lastPassCount;
        if (first)
            drawQuad(cb, m_solidPipeline.get(), m_solidSrb.get(), canvasSize);
        // Solo la primera capa de una pasada (no la de la inicial) tiene su fondo ya copiado.
        const size_t passStart = i;
        for (size_t j = i; j < m_activeLayers; ++j) {
            const Slot& slot = *m_slots[j];
            if (readsCanvas(slot) && (j > passStart || first)) {
                i = j;
                break;
            }
            drawQuad(cb, m_layerPipeline.get(), slot.srb.get(), canvasSize);
            i = j + 1;
        }
        cb->endPass();
        first = false;
    }
    cb->beginPass(target, clearColor, {1.0f, 0}, nullptr);
    drawQuad(cb, m_blitPipeline.get(), m_blitSrb.get(), m_targetSize);
    cb->endPass(afterFinal);
    ++m_lastPassCount;
}

void Compositor::copyCanvas(QRhiCommandBuffer* cb, QRhiTextureRenderTarget* target, QRhiResourceUpdateBatch* afterPass)
{
    if (!canvasTexture() || !target) {
        if (afterPass)
            afterPass->release();
        return;
    }
    QRhiRenderPassDescriptor* pass = target->renderPassDescriptor();
    if (!m_copyUbuf) {
        m_copyUbuf.reset(m_rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, kUniformSize));
        m_copyUbuf->create();
        m_copySrb.reset(m_rhi->newShaderResourceBindings());
    }
    if (m_copySource != m_canvas.get()) {
        m_copySrb->setBindings({
            QRhiShaderResourceBinding::uniformBuffer(0, QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage,
                                                     m_copyUbuf.get()),
            QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage, m_canvas.get(), m_sampler.get()),
        });
        m_copySrb->create();
        m_copySource = m_canvas.get();
    }
    if (!m_copyPipeline || !m_copyPass || !m_copyPass->isCompatible(pass)) {
        m_copyPipeline = makePipeline(m_rhi, "canvas.frag.qsb", m_copySrb.get(), pass, 1, false);
        m_copyPass = pass;
    }
    const QSize size = target->pixelSize();
    Uniforms u{};
    const QMatrix4x4 mvp = placement(m_rhi, QPointF(size.width() / 2.0, size.height() / 2.0), QSizeF(size) / 2, 0.0, size);
    std::memcpy(u.mvp, mvp.constData(), sizeof(u.mvp));
    setVec(u.params, m_rhi->isYUpInFramebuffer() ? 1.0f : 0.0f);
    setVec(u.canvas, 0.0f, 0.0f, m_linear ? 1.0f : 0.0f, float(m_projectSignal)); // la copia es en señal
    QRhiResourceUpdateBatch* updates = m_rhi->nextResourceUpdateBatch();
    updates->updateDynamicBuffer(m_copyUbuf.get(), 0, kUniformSize, &u);
    cb->beginPass(target, Qt::black, {1.0f, 0}, updates);
    drawQuad(cb, m_copyPipeline.get(), m_copySrb.get(), size);
    cb->endPass(afterPass);
}

} // namespace movix::render
