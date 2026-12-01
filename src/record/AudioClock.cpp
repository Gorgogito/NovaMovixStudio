#include "record/AudioClock.h"

#include <algorithm>
#include <cmath>

namespace movix::record {

namespace {

constexpr double kSmoothing = 2.0; // segundos en que se promedia el temblor de la llegada
constexpr double kCatchUp = 4.0;   // segundos en que se pretende corregir la diferencia

} // namespace

AudioClock::AudioClock(int sampleRate, int channels) : m_rate(sampleRate), m_channels(channels) {}

void AudioClock::pad(std::int64_t frames, std::vector<float>& out)
{
    if (frames <= 0)
        return;
    out.insert(out.end(), std::size_t(frames) * std::size_t(m_channels), 0.0f);
    m_written += frames;
    m_silence += frames;
}

void AudioClock::push(const float* samples, std::size_t frames, double time, std::vector<float>& out)
{
    if (frames == 0)
        return;
    const double expected = time * m_rate; // dónde debería terminar este bloque
    double error = expected - double(m_written + std::int64_t(frames));
    if (!m_started || error > kGap * m_rate) {
        // Al empezar, o tras un hueco, el bloque se coloca donde corresponde.
        pad(std::int64_t(std::llround(error)), out);
        error = expected - double(m_written + std::int64_t(frames));
        m_started = true;
        m_error = 0.0;
        m_fraction = 0.0;
    }
    if (error < -kGap * m_rate) {
        // Mucho más audio que tiempo (el reloj se adelantó el silencio): se descarta lo que sobra.
        const auto drop = std::min<std::int64_t>(std::int64_t(std::llround(-error)), std::int64_t(frames));
        samples += std::size_t(drop) * std::size_t(m_channels);
        frames -= std::size_t(drop);
        m_error = 0.0;
        if (frames == 0)
            return;
        error = expected - double(m_written + std::int64_t(frames));
    }
    const double seconds = double(frames) / m_rate;
    m_error += std::min(1.0, seconds / kSmoothing) * (error - m_error);
    m_fraction += std::clamp(m_error * seconds / kCatchUp, -kMaxStretch * double(frames), kMaxStretch * double(frames));
    const auto correction = std::int64_t(std::trunc(m_fraction));
    m_fraction -= double(correction);
    const auto result = std::int64_t(frames) + correction;
    m_error -= double(correction);
    if (result <= 0)
        return;
    if (correction == 0) {
        out.insert(out.end(), samples, samples + frames * std::size_t(m_channels));
    } else { // interpolación lineal al número de muestras pedido
        const double step = double(frames - 1) / double(std::max<std::int64_t>(1, result - 1));
        for (std::int64_t i = 0; i < result; ++i) {
            const double at = double(i) * step;
            const auto a = std::size_t(at);
            const auto b = std::min(a + 1, frames - 1);
            const float t = float(at - double(a));
            for (int c = 0; c < m_channels; ++c)
                out.push_back(samples[a * std::size_t(m_channels) + std::size_t(c)] * (1.0f - t)
                              + samples[b * std::size_t(m_channels) + std::size_t(c)] * t);
        }
    }
    m_written += result;
}

void AudioClock::idle(double time, std::vector<float>& out)
{
    // El margen deja sitio a un bloque que esté por llegar.
    const double behind = (time - kGap) * m_rate - double(m_written);
    if (behind > kGap * m_rate) {
        pad(std::int64_t(behind), out);
        m_started = true;
        m_error = 0.0;
    }
}

void AudioClock::finish(double time, std::vector<float>& out)
{
    pad(std::int64_t(std::llround(time * m_rate)) - m_written, out);
}

} // namespace movix::record
