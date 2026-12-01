#include "ai/Highlights.h"

#include "media/AudioDecoder.h"

#include <algorithm>
#include <cmath>

namespace movix::ai {

namespace {

constexpr double kHop = 0.1;         // segundos por paso de la envolvente
constexpr int kMinPauseSteps = 4;    // una pausa dura al menos 0,4 s
constexpr double kMinBoundaryGap = 0.3;
constexpr int kDecodeRate = 16000;

double percentile(std::vector<double> v, double q)
{
    if (v.empty())
        return 0.0;
    const size_t k = std::min(v.size() - 1, size_t(q * double(v.size())));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

bool endsSentence(const std::string& word)
{
    if (word.empty())
        return false;
    const char c = word.back();
    return c == '.' || c == '?' || c == '!' || word.ends_with("…");
}

} // namespace

std::vector<Highlight> findHighlights(const std::vector<float>& pcm, int sampleRate, TimeUs offset,
                                      const std::vector<core::TranscriptWord>& words, const HighlightOptions& options)
{
    std::vector<Highlight> result;
    const size_t hopSamples = size_t(std::max(1.0, kHop * sampleRate));
    const size_t steps = pcm.size() / hopSamples;
    const double target = toSeconds(options.target);
    if (steps < 10 || target <= 0.0 || options.count <= 0)
        return result;
    const double total = double(steps) * kHop;

    // Envolvente en dB.
    std::vector<double> env(steps);
    for (size_t i = 0; i < steps; ++i) {
        double sum = 0.0;
        for (size_t k = 0; k < hopSamples; ++k) {
            const double s = pcm[i * hopSamples + k];
            sum += s * s;
        }
        env[i] = 20.0 * std::log10(std::sqrt(sum / double(hopSamples)) + 1e-6);
    }
    const double floorDb = percentile(env, 0.10), peakDb = percentile(env, 0.95);
    const double range = std::max(peakDb - floorDb, 1.0);
    const double gate = std::max(floorDb + 8.0, peakDb - 25.0);
    std::vector<char> active(steps);
    for (size_t i = 0; i < steps; ++i)
        active[i] = env[i] > gate;

    // Prefijos para evaluar cualquier tramo en O(1).
    std::vector<double> activeSum(steps + 1, 0.0), envSum(steps + 1, 0.0), envSq(steps + 1, 0.0), activeEnv(steps + 1, 0.0),
        wordCount(steps + 1, 0.0);
    for (size_t i = 0; i < steps; ++i) {
        activeSum[i + 1] = activeSum[i] + (active[i] ? 1.0 : 0.0);
        envSum[i + 1] = envSum[i] + env[i];
        envSq[i + 1] = envSq[i] + env[i] * env[i];
        activeEnv[i + 1] = activeEnv[i] + (active[i] ? env[i] : 0.0);
    }
    const bool transcribed = !words.empty();
    std::vector<double> starts;
    for (const core::TranscriptWord& w : words) {
        const double t = toSeconds(w.start - offset);
        if (t < 0 || t >= total)
            continue;
        wordCount[size_t(t / kHop) + 1] += 1.0;
    }
    for (size_t i = 0; i < steps; ++i)
        wordCount[i + 1] += wordCount[i];

    // Dónde se puede cortar: mitad de cada pausa y finales de frase.
    std::vector<double> bounds{0.0, total};
    for (size_t i = 0; i < steps;) {
        if (active[i]) {
            ++i;
            continue;
        }
        size_t j = i;
        while (j < steps && !active[j])
            ++j;
        if (j - i >= size_t(kMinPauseSteps) && i > 0 && j < steps)
            bounds.push_back((double(i) + double(j)) * 0.5 * kHop);
        i = j;
    }
    for (size_t i = 0; i < words.size(); ++i) {
        if (!endsSentence(words[i].text))
            continue;
        const double end = toSeconds(words[i].end - offset);
        const double next = i + 1 < words.size() ? toSeconds(words[i + 1].start - offset) : end + 0.2;
        const double at = std::min(end + 0.15, 0.5 * (end + std::max(next, end)));
        if (at > 0 && at < total)
            bounds.push_back(at);
    }
    std::sort(bounds.begin(), bounds.end());
    std::vector<double> natural;
    for (double t : bounds)
        if (natural.empty() || t - natural.back() >= kMinBoundaryGap)
            natural.push_back(t);
    // Donde no hay pausas en mucho rato (música, ruido continuo, un discurso seguido) se pueden
    // cortar cada 2 s: no son cortes naturales y puntúan un poco menos.
    struct Cut {
        double t;
        bool natural;
    };
    std::vector<Cut> cuts;
    for (size_t i = 0; i < natural.size(); ++i) {
        cuts.push_back({natural[i], true});
        if (i + 1 < natural.size() && natural[i + 1] - natural[i] > 1.4 * target)
            for (double t = natural[i] + 2.0; t < natural[i + 1] - 1.0; t += 2.0)
                cuts.push_back({t, false});
    }

    // Candidatos: de cada corte al que deja una duración dentro de [0,6; 1,4] veces la buscada.
    struct Candidate {
        double from, to, score;
    };
    std::vector<Candidate> candidates;
    auto stepOf = [&](double t) { return std::min(steps, size_t(std::max(0.0, t / kHop + 0.5))); };
    for (size_t i = 0; i < cuts.size(); ++i) {
        for (size_t j = i + 1; j < cuts.size(); ++j) {
            const double dur = cuts[j].t - cuts[i].t;
            if (dur < 0.6 * target)
                continue;
            if (dur > 1.4 * target)
                break;
            const size_t a = stepOf(cuts[i].t), b = stepOf(cuts[j].t);
            if (b <= a + 1)
                continue;
            const double n = double(b - a);
            const double activity = (activeSum[b] - activeSum[a]) / n;
            const double activeCount = activeSum[b] - activeSum[a];
            const double meanActive = activeCount > 0 ? (activeEnv[b] - activeEnv[a]) / activeCount : floorDb;
            const double loudness = std::clamp((meanActive - floorDb) / range, 0.0, 1.0);
            const double mean = (envSum[b] - envSum[a]) / n;
            const double variance = std::max(0.0, (envSq[b] - envSq[a]) / n - mean * mean);
            const double dynamics = std::clamp(std::sqrt(variance) / 10.0, 0.0, 1.0);
            const double speech = transcribed ? std::clamp((wordCount[b] - wordCount[a]) / dur / 2.5, 0.0, 1.0) : activity;
            double score = 0.3 * activity + 0.3 * speech + 0.2 * loudness + 0.2 * dynamics;
            score *= std::max(0.5, 1.0 - 0.5 * std::abs(dur - target) / target);
            score *= 1.0 + 0.05 * (int(cuts[i].natural) + int(cuts[j].natural));
            candidates.push_back({cuts[i].t, cuts[j].t, score});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& x, const Candidate& y) { return x.score > y.score; });

    // Los mejores que no se pisen.
    const double separation = toSeconds(options.minSeparation);
    std::vector<Candidate> chosen;
    for (const Candidate& c : candidates) {
        if (int(chosen.size()) >= options.count)
            break;
        const bool clash = std::any_of(chosen.begin(), chosen.end(), [&](const Candidate& o) {
            return c.from < o.to + separation && o.from < c.to + separation;
        });
        if (!clash)
            chosen.push_back(c);
    }
    for (const Candidate& c : chosen) {
        Highlight h;
        h.from = offset + fromSeconds(c.from);
        h.to = offset + fromSeconds(c.to);
        h.score = std::clamp(c.score, 0.0, 1.0);
        int count = 0;
        for (const core::TranscriptWord& w : words) {
            if (w.start < h.from || w.start >= h.to)
                continue;
            if (count++ >= 14)
                break;
            h.text += (h.text.empty() ? "" : " ") + w.text;
        }
        if (count >= 14)
            h.text += "…";
        result.push_back(std::move(h));
    }
    return result;
}

bool findHighlights(const std::string& path, TimeUs from, TimeUs to, const std::vector<core::TranscriptWord>& words,
                    const HighlightOptions& options, std::vector<Highlight>& out, std::string* error, const ProgressFn& progress,
                    const CancelFn& cancel)
{
    media::AudioDecoder decoder;
    if (!decoder.open(path, kDecodeRate, 1, error))
        return false;
    if (to <= from)
        to = decoder.duration();
    if (from > 0)
        decoder.seek(from);
    const size_t wanted = size_t(std::max(0.0, toSeconds(to - from)) * kDecodeRate);
    std::vector<float> pcm;
    pcm.reserve(wanted);
    media::AudioChunk chunk;
    int blocks = 0;
    while (pcm.size() < wanted && decoder.read(chunk)) {
        pcm.insert(pcm.end(), chunk.samples.begin(), chunk.samples.begin() + chunk.frames);
        if (++blocks % 64 == 0) {
            if (cancel && cancel()) {
                if (error)
                    *error = "cancelado";
                return false;
            }
            if (progress)
                progress(0.9 * double(pcm.size()) / double(std::max<size_t>(1, wanted)));
        }
    }
    pcm.resize(std::min(pcm.size(), wanted));
    out = findHighlights(pcm, kDecodeRate, from, words, options);
    if (progress)
        progress(1.0);
    return true;
}

} // namespace movix::ai
