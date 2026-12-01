#include "media/ImageDecoder.h"

#include "media/FFmpegUtils.h"
#include "media/Orientation.h"

extern "C" {
#include <libavutil/frame.h>
#include <libswscale/swscale.h>
}

namespace movix::media {

namespace {

// La orientación EXIF de las fotos llega como matriz de presentación, en el fotograma o en el flujo.
// La etiqueta Orientation (0x0112) del primer bloque de un EXIF (TIFF: «II» o «MM»).
Orientation orientationFromExif(const uint8_t* data, size_t size)
{
    if (size < 14 || !((data[0] == 'I' && data[1] == 'I') || (data[0] == 'M' && data[1] == 'M')))
        return {};
    const bool little = data[0] == 'I';
    auto u16 = [&](size_t at) { return little ? data[at] | data[at + 1] << 8 : data[at] << 8 | data[at + 1]; };
    auto u32 = [&](size_t at) {
        return little ? uint32_t(u16(at)) | uint32_t(u16(at + 2)) << 16 : uint32_t(u16(at)) << 16 | uint32_t(u16(at + 2));
    };
    const size_t ifd = u32(4);
    if (ifd + 2 > size)
        return {};
    const size_t count = size_t(u16(ifd));
    for (size_t i = 0; i < count && ifd + 2 + (i + 1) * 12 <= size; ++i) {
        const size_t entry = ifd + 2 + i * 12;
        if (u16(entry) != 0x0112)
            continue;
        switch (u16(entry + 8)) {
        case 2: return {-1, 0, 0, 1};
        case 3: return {-1, 0, 0, -1};
        case 4: return {1, 0, 0, -1};
        case 5: return {0, 1, 1, 0};
        case 6: return {0, 1, -1, 0};
        case 7: return {0, -1, -1, 0};
        case 8: return {0, -1, 1, 0};
        default: return {};
        }
    }
    return {};
}

Orientation orientationOfImage(const AVFrame* frame, const AVStream* stream)
{
    // Los decodificadores entregan la orientación como bloque EXIF (a veces con el prefijo «Exif»).
    if (const AVFrameSideData* d = av_frame_get_side_data(frame, AV_FRAME_DATA_EXIF); d && d->size > 6) {
        const bool prefixed = d->data[0] == 'E' && d->data[1] == 'x' && d->data[2] == 'i' && d->data[3] == 'f';
        if (const Orientation o = orientationFromExif(d->data + (prefixed ? 6 : 0), d->size - (prefixed ? 6 : 0)); !o.identity())
            return o;
    }
    if (const AVFrameSideData* d = av_frame_get_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX);
        d && d->size >= 9 * sizeof(std::int32_t))
        return orientationFromMatrix(reinterpret_cast<const std::int32_t*>(d->data));
    return orientationOf(stream);
}

std::shared_ptr<VideoFrame> decodeImage(const std::string& path, std::string* error, bool pixels, Orientation* orientation)
{
    auto fail = [&](const std::string& msg) -> std::shared_ptr<VideoFrame> {
        if (error)
            *error = msg;
        return nullptr;
    };
    FormatContextPtr fmt = openInput(path, error);
    if (!fmt)
        return nullptr;
    const int index = findVideoStream(fmt.get());
    if (index < 0)
        return fail("El archivo no contiene una imagen.");
    const AVCodecParameters* par = fmt->streams[index]->codecpar;
    const AVCodec* codec = avcodec_find_decoder(par->codec_id);
    if (!codec)
        return fail("Formato de imagen no compatible.");
    CodecContextPtr ctx(avcodec_alloc_context3(codec));
    avcodec_parameters_to_context(ctx.get(), par);
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return fail("No se pudo abrir el decodificador de imagen.");

    PacketPtr packet(av_packet_alloc());
    FramePtr frame(av_frame_alloc());
    bool got = false;
    while (!got && av_read_frame(fmt.get(), packet.get()) >= 0) {
        if (packet->stream_index == index && avcodec_send_packet(ctx.get(), packet.get()) >= 0)
            got = avcodec_receive_frame(ctx.get(), frame.get()) == 0;
        av_packet_unref(packet.get());
    }
    if (!got) {
        avcodec_send_packet(ctx.get(), nullptr);
        got = avcodec_receive_frame(ctx.get(), frame.get()) == 0;
    }
    if (!got)
        return fail("No se pudo decodificar la imagen.");

    const Orientation turn = orientationOfImage(frame.get(), fmt->streams[index]);
    if (orientation)
        *orientation = turn;
    auto out = std::make_shared<VideoFrame>();
    if (!pixels)
        return out;
    out->format = PixelFormat::RGBA;
    out->width = frame->width;
    out->height = frame->height;
    const AVRational sar = frame->sample_aspect_ratio;
    out->sampleAspect = sar.num && sar.den ? av_q2d(sar) : 1.0;
    const size_t bytes = size_t(out->width) * size_t(out->height) * 4;
    // swscale puede escribir unos bytes más allá de la última fila: se deja margen.
    out->rgba.resize(bytes + 64);
    out->rgba.resize(bytes);
    SwsContext* sws = sws_getContext(frame->width, frame->height, AVPixelFormat(frame->format), frame->width, frame->height,
                                     AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!sws)
        return fail("No se pudo convertir la imagen.");
    uint8_t* dst[4] = {out->rgba.data(), nullptr, nullptr, nullptr};
    const int dstStride[4] = {out->width * 4, 0, 0, 0};
    sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, dstStride);
    sws_freeContext(sws);
    applyOrientation(*out, turn);
    return out;
}

} // namespace

std::shared_ptr<VideoFrame> decodeImageRgba(const std::string& path, std::string* error)
{
    return decodeImage(path, error, true, nullptr);
}

Orientation imageOrientation(const std::string& path)
{
    Orientation o;
    decodeImage(path, nullptr, false, &o);
    return o;
}

} // namespace movix::media
