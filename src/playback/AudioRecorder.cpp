#include "playback/AudioRecorder.h"

#include <mutex>

// La implementación de miniaudio está en AudioOutput.cpp.
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include <miniaudio.h>
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace movix::playback {

namespace {

bool initContext(ma_context& context, bool nullBackend)
{
    const ma_backend backends[] = {ma_backend_null};
    return ma_context_init(nullBackend ? backends : nullptr, nullBackend ? 1 : 0, nullptr, &context) == MA_SUCCESS;
}

} // namespace

struct AudioRecorder::Impl {
    ma_context context{};
    ma_device device{};
    ma_device_id id{};
    bool contextInit = false;
    bool deviceInit = false;

    mutable std::mutex mutex;
    std::vector<float> pending;
    int64_t captured = 0;
    int channels = 1;
    std::chrono::steady_clock::time_point arrived{};

    static void callback(ma_device* device, void*, const void* input, ma_uint32 frames)
    {
        auto* self = static_cast<Impl*>(device->pUserData);
        const auto* samples = static_cast<const float*>(input);
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard lock(self->mutex);
        self->pending.insert(self->pending.end(), samples, samples + size_t(frames) * size_t(self->channels));
        self->captured += frames;
        self->arrived = now;
    }
};

namespace {

std::vector<AudioRecorder::Device> devicesOf(bool playback, bool nullBackend)
{
    std::vector<AudioRecorder::Device> list;
    ma_context context{};
    if (!initContext(context, nullBackend))
        return list;
    ma_device_info *outputs = nullptr, *inputs = nullptr;
    ma_uint32 outputCount = 0, inputCount = 0;
    if (ma_context_get_devices(&context, &outputs, &outputCount, &inputs, &inputCount) == MA_SUCCESS) {
        const ma_device_info* found = playback ? outputs : inputs;
        for (ma_uint32 i = 0; i < (playback ? outputCount : inputCount); ++i)
            list.push_back({found[i].name, found[i].isDefault != 0});
    }
    ma_context_uninit(&context);
    return list;
}

} // namespace

std::vector<AudioRecorder::Device> AudioRecorder::captureDevices(bool nullBackend)
{
    return devicesOf(false, nullBackend);
}

std::vector<AudioRecorder::Device> AudioRecorder::playbackDevices(bool nullBackend)
{
    return devicesOf(true, nullBackend);
}

AudioRecorder::AudioRecorder() : d(std::make_unique<Impl>()) {}

AudioRecorder::~AudioRecorder()
{
    stop();
}

bool AudioRecorder::start(const std::string& device, bool nullBackend, std::string* error)
{
    Options options;
    options.device = device;
    options.nullBackend = nullBackend;
    return start(options, error);
}

bool AudioRecorder::start(const Options& options, std::string* error)
{
    stop();
    // El dispositivo virtual no tiene salidas en bucle: se usa su captura.
    const bool loopback = options.loopback && !options.nullBackend;
    const std::string& device = options.device;
    {
        std::lock_guard lock(d->mutex);
        d->pending.clear();
        d->captured = 0;
        d->channels = options.channels;
    }
    auto fail = [&](const char* message) {
        if (error)
            *error = message;
        stop();
        return false;
    };
    if (!initContext(d->context, options.nullBackend))
        return fail("No se pudo iniciar el audio de captura.");
    d->contextInit = true;

    bool found = device.empty();
    if (!device.empty()) {
        ma_device_info *outputs = nullptr, *inputs = nullptr;
        ma_uint32 outputCount = 0, inputCount = 0;
        if (ma_context_get_devices(&d->context, &outputs, &outputCount, &inputs, &inputCount) == MA_SUCCESS) {
            const ma_device_info* list = loopback ? outputs : inputs;
            for (ma_uint32 i = 0; i < (loopback ? outputCount : inputCount) && !found; ++i) {
                if (device == list[i].name) {
                    d->id = list[i].id;
                    found = true;
                }
            }
        }
    }
    if (!found)
        return fail(loopback ? "La salida de audio elegida ya no está disponible." : "El micrófono elegido ya no está disponible.");

    ma_device_config config = ma_device_config_init(loopback ? ma_device_type_loopback : ma_device_type_capture);
    config.capture.pDeviceID = device.empty() ? nullptr : &d->id;
    config.capture.format = ma_format_f32;
    config.capture.channels = ma_uint32(options.channels);
    config.sampleRate = kSampleRate;
    config.dataCallback = &Impl::callback;
    config.pUserData = d.get();
    if (ma_device_init(&d->context, &config, &d->device) != MA_SUCCESS)
        return fail(loopback ? "No se pudo grabar el audio del sistema." : "No se pudo abrir el micrófono.");
    d->deviceInit = true;
    if (ma_device_start(&d->device) != MA_SUCCESS)
        return fail("No se pudo iniciar la grabación.");
    return true;
}

void AudioRecorder::stop()
{
    if (d->deviceInit) {
        ma_device_uninit(&d->device);
        d->deviceInit = false;
    }
    if (d->contextInit) {
        ma_context_uninit(&d->context);
        d->contextInit = false;
    }
}

bool AudioRecorder::isRecording() const
{
    return d->deviceInit;
}

std::vector<float> AudioRecorder::take(std::chrono::steady_clock::time_point* arrived)
{
    std::lock_guard lock(d->mutex);
    std::vector<float> out;
    out.swap(d->pending);
    if (arrived && !out.empty())
        *arrived = d->arrived;
    return out;
}

int64_t AudioRecorder::capturedFrames() const
{
    std::lock_guard lock(d->mutex);
    return d->captured;
}

} // namespace movix::playback
