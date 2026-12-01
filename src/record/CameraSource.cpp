// Cámaras (DirectShow) y fuentes sintéticas, con libavdevice.
#include "record/VideoSource.h"

#include "media/FFmpegUtils.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
}

#include <atomic>
#include <mutex>
#include <thread>

namespace movix::record {

namespace {

void registerDevices()
{
    static const bool done = (avdevice_register_all(), true);
    (void)done;
}

// Lee la cámara en su propio hilo (cada lectura espera al siguiente fotograma) y guarda el último.
class CameraSource : public VideoSource {
public:
    ~CameraSource() override
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
        avcodec_free_context(&m_decoder);
        avformat_close_input(&m_input);
    }

    bool open(const CameraOptions& options, std::string& error)
    {
        registerDevices();
        const AVInputFormat* format = av_find_input_format(options.format.c_str());
        if (!format) {
            error = "FFmpeg no puede capturar con «" + options.format + "».";
            return false;
        }
        const std::string url = options.format == "dshow" ? "video=" + options.device : options.device;
        auto tryOpen = [&](bool sized) {
            m_input = avformat_alloc_context();
            m_input->interrupt_callback = {[](void* self) { return int(static_cast<CameraSource*>(self)->m_stop.load()); }, this};
            AVDictionary* dict = nullptr;
            if (options.format == "dshow")
                av_dict_set(&dict, "rtbufsize", "256M", 0);
            if (sized && options.width > 0 && options.height > 0)
                av_dict_set(&dict, "video_size", (std::to_string(options.width) + "x" + std::to_string(options.height)).c_str(), 0);
            const int ret = avformat_open_input(&m_input, url.c_str(), format, &dict); // si falla, libera el contexto
            av_dict_free(&dict);
            return ret;
        };
        int ret = tryOpen(true);
        if (ret < 0 && options.width > 0) // la cámara no ofrece ese tamaño: el que tenga
            ret = tryOpen(false);
        if (ret < 0) {
            error = "No se pudo abrir la cámara: " + media::ffmpegError(ret);
            return false;
        }
        if (avformat_find_stream_info(m_input, nullptr) < 0) {
            error = "La cámara no informa de su imagen.";
            return false;
        }
        const AVCodec* codec = nullptr;
        m_stream = av_find_best_stream(m_input, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        if (m_stream < 0 || !codec) {
            error = "La cámara no entrega video que se pueda leer.";
            return false;
        }
        m_decoder = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(m_decoder, m_input->streams[m_stream]->codecpar);
        if (avcodec_open2(m_decoder, codec, nullptr) < 0) {
            error = "No se pudo decodificar la imagen de la cámara.";
            return false;
        }
        m_thread = std::thread([this] { run(); });
        return true;
    }

    std::shared_ptr<AVFrame> latest() override
    {
        std::lock_guard lock(m_mutex);
        return m_latest;
    }
    std::string error() const override
    {
        std::lock_guard lock(m_mutex);
        return m_error;
    }

private:
    void run()
    {
        AVPacket* packet = av_packet_alloc();
        while (!m_stop) {
            const int ret = av_read_frame(m_input, packet);
            if (ret == AVERROR(EAGAIN)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
                continue;
            }
            if (ret < 0) {
                if (!m_stop) {
                    std::lock_guard lock(m_mutex);
                    m_error = "La cámara dejó de entregar imagen.";
                }
                break;
            }
            if (packet->stream_index == m_stream && avcodec_send_packet(m_decoder, packet) >= 0) {
                for (;;) {
                    std::shared_ptr<AVFrame> frame(av_frame_alloc(), [](AVFrame* f) { av_frame_free(&f); });
                    if (avcodec_receive_frame(m_decoder, frame.get()) < 0)
                        break;
                    // Copia propia: el búfer del dispositivo se reutiliza.
                    if (av_frame_make_writable(frame.get()) < 0)
                        break;
                    std::lock_guard lock(m_mutex);
                    m_latest = std::move(frame);
                }
            }
            av_packet_unref(packet);
        }
        av_packet_free(&packet);
    }

    AVFormatContext* m_input = nullptr;
    AVCodecContext* m_decoder = nullptr;
    int m_stream = -1;
    std::thread m_thread;
    std::atomic<bool> m_stop = false;
    mutable std::mutex m_mutex;
    std::shared_ptr<AVFrame> m_latest;
    std::string m_error;
};

} // namespace

std::unique_ptr<VideoSource> openCamera(const CameraOptions& options, std::string* error)
{
    auto source = std::make_unique<CameraSource>();
    std::string why;
    if (!source->open(options, why)) {
        if (error)
            *error = why;
        return nullptr;
    }
    return source;
}

std::vector<Camera> cameras()
{
    registerDevices();
    std::vector<Camera> list;
    const AVInputFormat* dshow = av_find_input_format("dshow");
    AVDeviceInfoList* found = nullptr;
    if (!dshow || avdevice_list_input_sources(dshow, nullptr, nullptr, &found) < 0 || !found) {
        avdevice_free_list_devices(&found);
        return list;
    }
    for (int i = 0; i < found->nb_devices; ++i) {
        const AVDeviceInfo* d = found->devices[i];
        for (int k = 0; k < d->nb_media_types; ++k)
            if (d->media_types[k] == AVMEDIA_TYPE_VIDEO) {
                list.push_back({d->device_name, d->device_description});
                break;
            }
    }
    avdevice_free_list_devices(&found);
    return list;
}

} // namespace movix::record
