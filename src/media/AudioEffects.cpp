#include "media/AudioEffects.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace movix::media {

namespace {

// Coeficientes del «Audio EQ Cookbook» de R. Bristow-Johnson.
Biquad peaking(double sampleRate, double frequency, double gainDb, double q)
{
    const double a = std::pow(10.0, gainDb / 40.0), w = 2 * std::numbers::pi * frequency / sampleRate;
    const double alpha = std::sin(w) / (2 * q), c = std::cos(w), a0 = 1 + alpha / a;
    return {(1 + alpha * a) / a0, -2 * c / a0, (1 - alpha * a) / a0, -2 * c / a0, (1 - alpha / a) / a0, {}, {}};
}

Biquad shelf(double sampleRate, double frequency, double gainDb, bool high)
{
    const double a = std::pow(10.0, gainDb / 40.0), w = 2 * std::numbers::pi * frequency / sampleRate;
    const double c = std::cos(w), alpha = std::sin(w) / 2 * std::numbers::sqrt2, k = 2 * std::sqrt(a) * alpha;
    const double s = high ? -1.0 : 1.0; // el estante agudo cambia el signo de los términos en coseno
    const double a0 = (a + 1) + s * (a - 1) * c + k;
    return {a * ((a + 1) - s * (a - 1) * c + k) / a0,
            s * 2 * a * ((a - 1) - s * (a + 1) * c) / a0,
            a * ((a + 1) - s * (a - 1) * c - k) / a0,
            s * -2 * ((a - 1) + s * (a + 1) * c) / a0,
            ((a + 1) + s * (a - 1) * c - k) / a0,
            {},
            {}};
}

constexpr int kStep = 4800; // 100 ms a 48 kHz
constexpr double kAbsoluteGate = -70.0;

double toLufs(double energy)
{
    return -0.691 + 10 * std::log10(energy);
}

} // namespace

void Biquad::reset(int channels)
{
    z1.assign(size_t(channels), 0.0);
    z2.assign(size_t(channels), 0.0);
}

void AudioEffects::configure(int sampleRate, int channels, const AudioEffectParams& params)
{
    m_params = params;
    m_channels = channels;
    m_bands.clear();
    for (int i = 0; i < kEqBands; ++i) {
        const double gain = params.eq[size_t(i)], f = std::min(kEqFrequencies[size_t(i)], sampleRate * 0.45);
        if (gain == 0.0)
            continue;
        m_bands.push_back(i == 0 || i == kEqBands - 1 ? shelf(sampleRate, f, gain, i != 0) : peaking(sampleRate, f, gain, 1.0));
    }
    m_attack = std::exp(-1.0 / (0.010 * sampleRate));
    m_release = std::exp(-1.0 / (0.150 * sampleRate));
    // Se recupera la mitad de lo que se reduce a plena escala.
    m_makeup = params.hasCompressor() ? std::pow(10.0, -params.threshold * (1.0 - 1.0 / params.ratio) / 40.0) : 1.0;
    reset();
}

void AudioEffects::reset()
{
    for (Biquad& b : m_bands)
        b.reset(m_channels);
    m_envelope = 0.0;
}

void AudioEffects::process(float* samples, int frames)
{
    const bool compress = m_params.hasCompressor();
    if (m_bands.empty() && !compress)
        return;
    const double threshold = std::pow(10.0, m_params.threshold / 20.0);
    const double slope = 1.0 / m_params.ratio - 1.0; // ≤ 0
    for (int i = 0; i < frames; ++i) {
        float* frame = samples + size_t(i) * size_t(m_channels);
        for (Biquad& band : m_bands)
            for (int c = 0; c < m_channels; ++c)
                frame[c] = float(band.process(frame[c], c));
        if (!compress)
            continue;
        double level = 0.0;
        for (int c = 0; c < m_channels; ++c)
            level = std::max(level, std::abs(double(frame[c])));
        const double coefficient = level > m_envelope ? m_attack : m_release;
        m_envelope = level + coefficient * (m_envelope - level);
        // Por encima del umbral, cada `ratio` dB de entrada dan 1 dB de salida.
        const double gain = m_makeup * (m_envelope > threshold ? std::pow(m_envelope / threshold, slope) : 1.0);
        for (int c = 0; c < m_channels; ++c)
            frame[c] = float(frame[c] * gain);
    }
}

LoudnessMeter::LoudnessMeter(int channels) : m_channels(channels)
{
    // Los dos filtros de la ponderación K a 48 kHz, tal como los da la recomendación.
    m_shelf = {1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585, {}, {}};
    m_highPass = {1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621, {}, {}};
    m_shelf.reset(channels);
    m_highPass.reset(channels);
}

void LoudnessMeter::add(const float* samples, int frames)
{
    for (int i = 0; i < frames; ++i) {
        for (int c = 0; c < m_channels; ++c) {
            const double x = samples[size_t(i) * size_t(m_channels) + size_t(c)];
            m_peak = std::max(m_peak, std::abs(x));
            const double y = m_highPass.process(m_shelf.process(x, c), c);
            m_energy += y * y;
        }
        if (++m_count == kStep) {
            m_steps.push_back(m_energy / kStep);
            m_energy = 0.0;
            m_count = 0;
        }
    }
}

std::optional<double> LoudnessMeter::integrated() const
{
    // Bloques de 400 ms cada 100 ms; con menos audio, un solo bloque con lo que haya.
    std::vector<double> blocks;
    for (size_t i = 0; i + 4 <= m_steps.size(); ++i)
        blocks.push_back((m_steps[i] + m_steps[i + 1] + m_steps[i + 2] + m_steps[i + 3]) / 4);
    if (blocks.empty()) {
        double energy = m_energy;
        for (double step : m_steps)
            energy += step * kStep;
        const double total = double(m_steps.size()) * kStep + m_count;
        if (total > 0)
            blocks.push_back(energy / total);
    }
    auto meanAbove = [&](double gate) -> std::optional<double> {
        double sum = 0.0;
        int n = 0;
        for (double e : blocks) {
            if (e > 0 && toLufs(e) > gate) {
                sum += e;
                ++n;
            }
        }
        return n ? std::optional(sum / n) : std::nullopt;
    };
    const auto gated = meanAbove(kAbsoluteGate);
    if (!gated)
        return std::nullopt;
    const auto result = meanAbove(std::max(kAbsoluteGate, toLufs(*gated) - 10.0));
    return result ? std::optional(toLufs(*result)) : std::nullopt;
}

} // namespace movix::media
