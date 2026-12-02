#include "core/MediaSearch.h"

#include <algorithm>
#include <cstdint>
#include <optional>

namespace movix::core {

namespace {

constexpr size_t kMaxTags = 30;
constexpr size_t kMaxTagChars = 40;

// Letras sin acento de U+00C0 a U+00FF.
constexpr std::string_view kLatin1Plain = "aaaaaaaceeeeiiiidnooooo*ouuuuytsaaaaaaaceeeeiiiidnooooo*ouuuuyty";

bool isSpace(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::string trimmed(std::string_view s)
{
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.front())))
        s.remove_prefix(1);
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.back())))
        s.remove_suffix(1);
    return std::string(s);
}

// Siguiente carácter UTF-8 (tolerante con los errores).
char32_t nextCodepoint(std::string_view s, size_t& i)
{
    const auto b = [&](size_t k) { return static_cast<unsigned char>(s[k]); };
    const unsigned char c = b(i);
    const size_t extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (extra == 0 || i + extra >= s.size()) {
        ++i;
        return c;
    }
    char32_t cp = c & (0x3F >> extra);
    for (size_t k = 1; k <= extra; ++k) {
        if ((b(i + k) & 0xC0) != 0x80) {
            ++i;
            return c;
        }
        cp = (cp << 6) | (b(i + k) & 0x3F);
    }
    i += extra + 1;
    return cp;
}

void appendUtf8(std::string& out, char32_t cp)
{
    if (cp < 0x80) {
        out += char(cp);
    } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    }
}

struct Term {
    std::string text; // ya sin acentos ni mayúsculas
    bool tagOnly = false;
};

std::vector<Term> parseQuery(std::string_view query)
{
    std::vector<Term> terms;
    size_t i = 0;
    while (i < query.size()) {
        while (i < query.size() && isSpace(static_cast<unsigned char>(query[i])))
            ++i;
        if (i >= query.size())
            break;
        Term t;
        if (query[i] == '#') {
            t.tagOnly = true;
            ++i;
        }
        std::string raw;
        if (i < query.size() && query[i] == '"') {
            ++i;
            while (i < query.size() && query[i] != '"')
                raw += query[i++];
            if (i < query.size())
                ++i;
        } else {
            while (i < query.size() && !isSpace(static_cast<unsigned char>(query[i])))
                raw += query[i++];
        }
        t.text = foldForSearch(trimmed(raw));
        if (!t.text.empty())
            terms.push_back(std::move(t));
    }
    return terms;
}

bool contains(const std::string& haystack, const std::string& needle)
{
    return haystack.find(needle) != std::string::npos;
}

struct Transcribed {
    std::string text;            // palabras sin acentos, separadas por un espacio
    std::vector<size_t> starts;  // dónde empieza cada palabra en `text`
};

Transcribed transcribed(const MediaItem& m)
{
    Transcribed t;
    if (!m.transcript)
        return t;
    for (const TranscriptWord& w : m.transcript->words) {
        t.starts.push_back(t.text.size());
        t.text += foldForSearch(w.text);
        t.text += ' ';
    }
    return t;
}

} // namespace

std::string foldForSearch(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const char32_t cp = nextCodepoint(s, i);
        if (cp >= 0x300 && cp <= 0x36F) // acento suelto (texto descompuesto)
            continue;
        if (cp >= 0xC0 && cp <= 0xFF) {
            const char plain = kLatin1Plain[cp - 0xC0];
            if (plain != '*')
                out += plain;
            else
                appendUtf8(out, cp);
        } else if (cp < 0x80) {
            out += char(cp >= 'A' && cp <= 'Z' ? cp + 32 : cp);
        } else if (cp >= 0x391 && cp <= 0x3A9) { // griego y cirílico en mayúscula
            appendUtf8(out, cp + 32);
        } else if (cp >= 0x410 && cp <= 0x42F) {
            appendUtf8(out, cp + 32);
        } else {
            appendUtf8(out, cp);
        }
    }
    return out;
}

std::vector<std::string> splitTags(std::string_view text)
{
    std::vector<std::string> out;
    std::string current;
    for (char c : text) {
        if (c == ',' || c == ';' || c == '\n') {
            out.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    out.push_back(current);
    return cleanTags(out);
}

std::vector<std::string> cleanTags(const std::vector<std::string>& tags)
{
    std::vector<std::string> out;
    std::vector<std::string> seen;
    for (const std::string& raw : tags) {
        std::string t;
        bool space = false;
        for (char c : raw) {
            if (c == '#' || c == '"')
                continue;
            if (isSpace(static_cast<unsigned char>(c))) {
                space = !t.empty();
                continue;
            }
            if (space)
                t += ' ';
            space = false;
            t += c;
        }
        // Como mucho 40 caracteres, sin cortar uno por la mitad.
        size_t chars = 0, bytes = 0;
        while (bytes < t.size() && chars < kMaxTagChars) {
            size_t next = bytes;
            nextCodepoint(t, next);
            bytes = next;
            ++chars;
        }
        t.resize(bytes);
        if (t.empty())
            continue;
        const std::string key = foldForSearch(t);
        if (std::find(seen.begin(), seen.end(), key) != seen.end())
            continue;
        seen.push_back(key);
        out.push_back(std::move(t));
        if (out.size() >= kMaxTags)
            break;
    }
    return out;
}

std::vector<std::string> automaticTags(const MediaItem& m, int usage)
{
    std::vector<std::string> tags;
    if (m.isStill)
        tags.push_back("imagen");
    else if (m.hasVideo)
        tags.push_back("video");
    else if (m.hasAudio)
        tags.push_back("audio");
    if (m.hasVideo) {
        tags.push_back(m.width < m.height ? "vertical" : m.width > m.height ? "horizontal" : "cuadrado");
        const int longest = std::max(m.width, m.height);
        if (longest >= 3840)
            tags.push_back("4K");
        else if (longest >= 1920)
            tags.push_back("Full HD");
        else if (longest >= 1280)
            tags.push_back("HD");
    }
    if (!m.isStill) {
        if (m.duration > 0 && m.duration < 10'000'000)
            tags.push_back("corto");
        else if (m.duration > 300'000'000)
            tags.push_back("largo");
        if (m.hasVideo)
            tags.push_back(m.hasAudio ? "con audio" : "sin audio");
    }
    if (m.transcript && !m.transcript->words.empty())
        tags.push_back("transcrito");
    tags.push_back(usage > 0 ? "en uso" : "sin usar");
    tags.insert(tags.end(), m.contentTags.begin(), m.contentTags.end());
    return tags;
}

bool matchesSearch(const MediaItem& m, int usage, std::string_view query)
{
    const std::vector<Term> terms = parseQuery(query);
    if (terms.empty())
        return true;
    std::string tagText;
    for (const std::string& t : m.tags)
        tagText += foldForSearch(t) + '\n';
    for (const std::string& t : automaticTags(m, usage))
        tagText += foldForSearch(t) + '\n';
    const std::string name = foldForSearch(m.name);
    std::optional<Transcribed> speech;
    for (const Term& t : terms) {
        bool found = contains(tagText, t.text);
        if (!found && !t.tagOnly) {
            found = contains(name, t.text);
            if (!found) {
                if (!speech)
                    speech = transcribed(m);
                found = contains(speech->text, t.text);
            }
        }
        if (!found)
            return false;
    }
    return true;
}

std::optional<SearchHit> searchHit(const MediaItem& m, std::string_view query)
{
    if (!m.transcript || m.transcript->words.empty())
        return std::nullopt;
    const auto terms = parseQuery(query);
    const auto first = std::find_if(terms.begin(), terms.end(), [](const Term& t) { return !t.tagOnly; });
    if (first == terms.end())
        return std::nullopt;
    const Transcribed t = transcribed(m);
    const size_t at = t.text.find(first->text);
    if (at == std::string::npos)
        return std::nullopt;
    const size_t word = size_t(std::upper_bound(t.starts.begin(), t.starts.end(), at) - t.starts.begin()) - 1;
    const auto& words = m.transcript->words;
    const size_t from = word >= 4 ? word - 4 : 0, to = std::min(words.size(), word + 9);
    SearchHit hit;
    hit.time = words[word].start;
    if (from > 0)
        hit.snippet = "…";
    for (size_t i = from; i < to; ++i)
        hit.snippet += (i > from ? " " : "") + words[i].text;
    if (to < words.size())
        hit.snippet += "…";
    return hit;
}

} // namespace movix::core
