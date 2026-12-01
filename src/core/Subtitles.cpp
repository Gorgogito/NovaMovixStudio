#include "core/Subtitles.h"

#include "core/Transcript.h"

#include <algorithm>

namespace movix::core {

namespace {

bool isSeparator(char c)
{
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

// Letras de cada palabra (puntos de código UTF-8).
std::vector<int> wordLengths(const std::string& text)
{
    std::vector<int> lengths;
    bool inside = false;
    for (const char c : text) {
        if (isSeparator(c)) {
            inside = false;
            continue;
        }
        if (!inside) {
            lengths.push_back(0);
            inside = true;
        }
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
            ++lengths.back();
    }
    return lengths;
}

std::vector<SubtitleStylePreset> build()
{
    std::vector<SubtitleStylePreset> list;
    auto add = [&](const char* id, const char* name) -> SubtitleStylePreset& {
        SubtitleStylePreset p;
        p.id = id;
        p.name = name;
        p.style = subtitleStyle();
        list.push_back(std::move(p));
        return list.back();
    };
    add("clasico", "Clásico (sin resaltado)");

    SubtitleStylePreset& color = add("resaltado", "Palabra resaltada");
    color.style.bold = true;
    color.style.size = 0.065;
    color.style.outline = 0.12;
    color.style.wordEffect = WordEffect::Color;
    color.style.highlightColor = 0xFFFFD23F;
    color.maxCharsPerLine = 28;

    SubtitleStylePreset& box = add("recuadro", "Recuadro en la palabra");
    box.style.font = "Segoe UI";
    box.style.bold = true;
    box.style.size = 0.065;
    box.style.outline = 0.08;
    box.style.background = 0;
    box.style.wordEffect = WordEffect::Box;
    box.style.highlightColor = 0xFF7C6CFF;
    box.maxCharsPerLine = 28;

    SubtitleStylePreset& karaoke = add("karaoke", "Karaoke");
    karaoke.style.font = "Verdana";
    karaoke.style.bold = true;
    karaoke.style.size = 0.06;
    karaoke.style.outline = 0.12;
    karaoke.style.wordEffect = WordEffect::Karaoke;
    karaoke.style.highlightColor = 0xFF35D6EE;
    karaoke.maxCharsPerLine = 34;

    SubtitleStylePreset& reveal = add("aparecen", "Palabras que aparecen");
    reveal.style.font = "Bahnschrift";
    reveal.style.bold = true;
    reveal.style.size = 0.075;
    reveal.style.outline = 0.1;
    reveal.style.background = 0; // un recuadro se vería medio vacío mientras aparecen
    reveal.style.wordEffect = WordEffect::Reveal;
    reveal.maxCharsPerLine = 24;
    reveal.maxLines = 2;
    reveal.y = 0.3;

    SubtitleStylePreset& impact = add("impacto", "Impacto (redes)");
    impact.style.font = "Impact";
    impact.style.bold = false;
    impact.style.size = 0.11;
    impact.style.outline = 0.1;
    impact.style.spacing = 0.02;
    impact.style.background = 0;
    impact.style.wordEffect = WordEffect::Pop;
    impact.style.highlightColor = 0xFF39FF88;
    impact.maxCharsPerLine = 14;
    impact.maxLines = 1;
    impact.y = 0.2;
    impact.uppercase = true;
    return list;
}

} // namespace

int countWords(const std::string& text)
{
    return int(wordLengths(text).size());
}

std::vector<double> wordStarts(const TitleStyle& style, double duration)
{
    const std::vector<int> lengths = wordLengths(style.text);
    if (style.wordTimes.size() == lengths.size())
        return style.wordTimes;
    // Cada palabra ocupa un tiempo proporcional a sus letras (más una por la pausa).
    double total = 0;
    for (int n : lengths)
        total += n + 1;
    std::vector<double> starts;
    double before = 0;
    for (int n : lengths) {
        starts.push_back(total > 0 ? std::max(0.0, duration) * before / total : 0.0);
        before += n + 1;
    }
    return starts;
}

int activeWord(const TitleStyle& style, double time, double duration)
{
    const std::vector<double> starts = wordStarts(style, duration);
    int active = -1;
    for (size_t i = 0; i < starts.size(); ++i)
        if (starts[i] <= time + 1e-6)
            active = int(i);
    return active;
}

const std::vector<SubtitleStylePreset>& subtitleStyles()
{
    static const std::vector<SubtitleStylePreset> list = build();
    return list;
}

const SubtitleStylePreset* findSubtitleStyle(const std::string& id)
{
    const auto& list = subtitleStyles();
    const auto it = std::find_if(list.begin(), list.end(), [&](const SubtitleStylePreset& p) { return p.id == id; });
    return it == list.end() ? nullptr : &*it;
}

} // namespace movix::core
