#include "core/Story.h"

#include "core/Edits.h"
#include "core/MediaSearch.h"
#include "core/Subtitles.h"
#include "core/Transcript.h"

#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace movix::core::story {

namespace {

constexpr double kWordsPerSecond = 2.5; // voces en español a velocidad normal
constexpr int kLongSentence = 28;       // palabras: una frase mayor se corta tras una coma
constexpr double kMaxCover = 2.4;       // ampliar más una imagen para llenar el cuadro la estropea
constexpr double kDrift = 0.10;         // acercamiento de las fotos durante la escena
constexpr double kMusicVolume = 0.5;
constexpr double kMusicUnderVoice = 0.3;
constexpr TimeUs kTail = 1'200'000;     // imagen y música después de la última palabra

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

std::vector<std::string> wordsOf(std::string_view text)
{
    std::istringstream in{std::string(text)};
    std::vector<std::string> out;
    for (std::string w; in >> w;)
        out.push_back(w);
    return out;
}

// Letras y cifras de una palabra, sin acentos ni mayúsculas.
std::string bare(const std::string& word)
{
    std::string out;
    for (const QChar c : q(foldForSearch(word)))
        if (c.isLetterOrNumber())
            out += QString(c).toStdString();
    return out;
}

// Sin signos alrededor: «(Cusco),» → «Cusco».
QString stripped(const QString& word)
{
    qsizetype a = 0, b = word.size();
    while (a < b && !word[a].isLetterOrNumber())
        ++a;
    while (b > a && !word[b - 1].isLetterOrNumber())
        --b;
    return word.mid(a, b - a);
}

bool endsSentence(const std::string& word)
{
    QString w = q(word);
    while (!w.isEmpty() && QStringLiteral("\"'»”’)]").contains(w.back()))
        w.chop(1);
    if (w.isEmpty() || !QStringLiteral(".?!…").contains(w.back()))
        return false;
    if (w.back() != u'.')
        return true;
    static const std::set<QString> abbreviations{"sr", "sra", "srta", "dr", "dra", "ing", "lic", "prof", "av", "jr", "núm", "pág", "ee", "aprox", "vs"};
    const QString core = stripped(w).toLower();
    return !(core.size() == 1 && core[0].isLetter()) && !abbreviations.contains(core);
}

std::string join(const std::vector<std::string>& words, size_t from, size_t to)
{
    std::string out;
    for (size_t i = from; i < to; ++i)
        out += (i > from ? " " : "") + words[i];
    return out;
}

// Palabras que no dicen nada solas y piden otra detrás.
const std::set<QString>& linkWords()
{
    static const std::set<QString> words{"de", "del", "la",  "el",  "los",  "las", "un", "una", "y",  "o",   "a",   "al", "en",   "con",   "por",
                                         "para", "que", "se", "su", "sus", "es", "no", "más", "muy", "lo", "como", "entre", "sin"};
    return words;
}

// Palabras con contenido, reducidas a su raíz aproximada (perros → perr, playa → play).
std::set<std::string> rootsOf(const std::string& text)
{
    static const std::set<std::string> empty{"para", "como", "este", "esta", "esto", "desde", "hasta", "sobre", "entre", "cuando", "donde", "porque",
                                             "pero", "cada", "todo", "toda", "todos", "todas", "tiene", "muy", "mas", "con", "por", "que", "del", "los",
                                             "las", "una", "uno", "unos", "unas", "sus", "son", "hay", "fue", "ser", "sin", "mientras", "imagen",
                                             "video", "foto", "clip", "plano", "vista", "toma", "whatsapp", "image", "screenshot", "captura"};
    std::set<std::string> out;
    QString separated = q(foldForSearch(text));
    for (QChar& c : separated)
        if (!c.isLetter())
            c = u' ';
    for (QString w : separated.split(u' ', Qt::SkipEmptyParts)) {
        if (w.size() < 3 || empty.contains(w.toStdString()))
            continue;
        if (w.size() > 4 && w.endsWith(u's'))
            w.chop(1);
        if (w.size() > 3 && QStringLiteral("aeo").contains(w.back()))
            w.chop(1);
        out.insert(w.toStdString());
    }
    return out;
}

int common(const std::set<std::string>& a, const std::set<std::string>& b)
{
    return int(std::count_if(a.begin(), a.end(), [&](const std::string& w) { return b.contains(w); }));
}

// Parecido de dos palabras (0..1) por su distancia de edición.
double similarity(const std::string& a, const std::string& b)
{
    if (a == b)
        return a.empty() ? 0.0 : 1.0;
    if (a.empty() || b.empty())
        return 0.0;
    std::vector<int> row(b.size() + 1);
    for (size_t j = 0; j <= b.size(); ++j)
        row[j] = int(j);
    for (size_t i = 1; i <= a.size(); ++i) {
        int diagonal = row[0];
        row[0] = int(i);
        for (size_t j = 1; j <= b.size(); ++j) {
            const int up = row[j];
            row[j] = std::min({up + 1, row[j - 1] + 1, diagonal + (a[i - 1] != b[j - 1])});
            diagonal = up;
        }
    }
    return 1.0 - double(row.back()) / double(std::max(a.size(), b.size()));
}

// Ampliación con la que la imagen llena el cuadro (1 si haría falta demasiada: quedan franjas).
double coverScale(const Project& p, const MediaItem& m)
{
    if (m.width <= 0 || m.height <= 0)
        return 1.0;
    const double canvas = double(p.settings.width) / p.settings.height, own = double(m.width) / m.height;
    const double scale = std::max(canvas / own, own / canvas);
    return scale <= kMaxCover ? scale : 1.0;
}

struct Tracks {
    Id picture, text, voice, music;
};

// Coloca el medio de una escena en [start, end). Un video más corto se repite; si sale en varias escenas,
// sigue donde se quedó.
bool placePicture(Project& p, Id track, const MediaItem& media, FramePos start, FramePos end, bool closer, std::map<Id, TimeUs>& used)
{
    const double cover = coverScale(p, media);
    for (FramePos at = start; at < end;) {
        TimeUs& from = used[media.id];
        const FramePos need = end - at;
        FramePos available = edit::availableFrames(p, media, from);
        if (available < std::min(need, edit::availableFrames(p, media, 0))) {
            from = 0;
            available = edit::availableFrames(p, media, 0);
        }
        const FramePos length = media.isStill ? need : std::min(need, available);
        if (length <= 0)
            return false;
        Clip* c = p.findClip(edit::placeClip(p, track, media.id, at, media.isStill ? 0 : from, length));
        if (!c)
            return false;
        c->volume = Animated(0.0); // la voz manda
        c->transform.scale = Animated(cover);
        if (media.isStill) {
            c->transform.scale.setKey(0, closer ? cover : cover * (1 + kDrift));
            c->transform.scale.setKey(length - 1, closer ? cover * (1 + kDrift) : cover);
        } else {
            from += p.settings.frameToTime(length);
        }
        at += length;
    }
    return true;
}

bool placeHeading(Project& p, const Tracks& tracks, const Scene& scene, size_t index, FramePos start, FramePos length)
{
    static constexpr std::pair<std::uint32_t, std::uint32_t> kBackgrounds[] = {
        {0xFF1E2A4A, 0xFF4B3F8F}, {0xFF12403F, 0xFF1F7A6B}, {0xFF4A1E33, 0xFF9A4A5B}, {0xFF2B2B33, 0xFF56607A}};
    const double aspect = double(p.settings.width) / p.settings.height;
    ShapeStyle back;
    back.width = aspect;
    back.height = 1.0;
    std::tie(back.fill, back.fill2) = kBackgrounds[index % std::size(kBackgrounds)];
    back.gradientAngle = 45;
    TitleStyle title;
    const std::string heading = scene.heading.empty() ? headingFor(scene.narration) : scene.heading;
    if (aspect >= 1.2) {
        title.text = balanceLines(heading, int(17 * aspect), 3);
    } else { // estrecho: líneas llenas, que repartidas por igual quedarían de una palabra
        title.text.clear();
        qsizetype used = 0;
        for (const std::string& w : wordsOf(heading)) {
            const qsizetype n = q(w).size();
            const bool fits = used > 0 && used + 1 + n <= 14;
            title.text += (used == 0 ? "" : fits ? " " : "\n") + w;
            used = fits ? used + 1 + n : n;
        }
    }
    qsizetype longest = 1;
    for (const QString& line : q(title.text).split(u'\n'))
        longest = std::max(longest, line.size());
    title.size = std::min(0.085, 0.86 * aspect / (0.6 * double(longest))); // la línea más larga cabe a lo ancho
    title.animIn = TextAnimation::Fade;
    title.animSeconds = 0.4;
    return edit::placeShape(p, tracks.picture, start, length, back) != kNoId && edit::placeTitle(p, tracks.text, start, length, title) != kNoId;
}

} // namespace

int countWords(std::string_view text)
{
    return int(wordsOf(text).size());
}

double secondsOf(std::string_view text)
{
    return countWords(text) / kWordsPerSecond;
}

std::vector<Scene> splitText(const std::string& text, double secondsPerScene)
{
    const int target = std::max(5, int(std::lround(secondsPerScene * kWordsPerSecond)));
    std::vector<Scene> scenes;
    QString normal = q(text);
    normal.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    // Párrafos: separados por una línea en blanco.
    QStringList paragraphs{QString()};
    for (const QString& line : normal.split(u'\n')) {
        if (line.trimmed().isEmpty())
            paragraphs.append(QString());
        else
            paragraphs.last() += line + u' ';
    }
    for (const QString& paragraph : paragraphs) {
        const auto words = wordsOf(paragraph.toStdString());
        // Trozos que no se separan: frases, o partes de una muy larga.
        std::vector<std::pair<size_t, size_t>> pieces;
        for (size_t from = 0, i = 0; i < words.size(); ++i) {
            const bool last = i + 1 == words.size();
            if (!last && !endsSentence(words[i]))
                continue;
            while (int(i + 1 - from) > kLongSentence) {
                size_t cut = 0; // la coma más cercana a la mitad de una escena llena
                for (size_t k = from + 4; k + 5 <= i; ++k)
                    if (QStringLiteral(",;:").contains(q(words[k]).back())
                        && (!cut || std::abs(int(k - from) - target) < std::abs(int(cut - from) - target)))
                        cut = k;
                if (!cut)
                    break;
                pieces.push_back({from, cut + 1});
                from = cut + 1;
            }
            pieces.push_back({from, i + 1});
            from = i + 1;
        }
        for (size_t i = 0; i < pieces.size();) {
            const size_t from = pieces[i].first;
            size_t to = pieces[i++].second;
            // Se suma la frase siguiente mientras acerque a la duración pedida.
            while (i < pieces.size()) {
                const int now = int(to - from), more = int(pieces[i].second - from);
                if (std::abs(more - target) >= std::abs(now - target))
                    break;
                to = pieces[i++].second;
            }
            Scene s;
            s.narration = join(words, from, to);
            s.heading = headingFor(s.narration);
            scenes.push_back(std::move(s));
        }
    }
    return scenes;
}

std::vector<std::string> claims(const std::string& text)
{
    static const std::set<QString> amounts{"cien",      "cientos", "doscientos", "trescientos", "cuatrocientos", "quinientos", "ciento", "mil",    "miles", "millón", "millones",
                                           "década",  "décadas", "mitad", "doble", "triple", "tercio",   "por ciento"};
    std::vector<std::string> out;
    const auto add = [&](const QString& s) {
        if (!s.isEmpty() && std::find(out.begin(), out.end(), s.toStdString()) == out.end())
            out.push_back(s.toStdString());
    };
    QStringList name;   // nombre propio en curso
    bool first = true;  // principio de frase: su mayúscula no dice nada
    bool nameFirst = false;
    const auto closeName = [&] {
        while (nameFirst && !name.isEmpty() && linkWords().contains(name.first().toLower())) // «El Dr. Ramírez»
            name.removeFirst();
        const QString whole = name.join(u' ');
        if (whole.size() > 1 && !(nameFirst && !whole.contains(u' ')))
            add(whole);
        name.clear();
    };
    for (const std::string& raw : wordsOf(text)) {
        const QString w = q(raw), core = stripped(w);
        if (core.isEmpty())
            continue;
        if (!w[0].isLetterOrNumber())
            closeName(); // un paréntesis o unas comillas separan
        const bool number = std::any_of(core.begin(), core.end(), [](QChar c) { return c.isDigit(); });
        if (number || amounts.contains(core.toLower())) {
            closeName();
            const qsizetype at = w.indexOf(core);
            const bool unit = at + core.size() < w.size() && QStringLiteral("%°").contains(w[at + core.size()]);
            add(unit ? w.mid(at, core.size() + 1) : core);
        } else if (core[0].isUpper() || core == QLatin1String("siglo")) { // «siglo XV», junto
            if (core == QLatin1String("siglo"))
                closeName();
            if (name.isEmpty())
                nameFirst = first;
            name << (w.endsWith(u'.') && !endsSentence(raw) ? core + u'.' : core);
        } else {
            closeName();
        }
        first = endsSentence(raw) || w.endsWith(u':');
        const bool abbreviated = w.endsWith(u'.') && !first;
        if (first || (!w.back().isLetterOrNumber() && !abbreviated))
            closeName();
    }
    closeName();
    return out;
}

int itemsAsked(const std::string& topic)
{
    static const QStringList names{"dos", "tres", "cuatro", "cinco", "seis", "siete", "ocho", "nueve", "diez", "once", "doce"};
    static const QStringList things{"idea",  "consejo", "truco",   "paso",  "razon", "motivo", "forma",  "manera", "error",  "dato",     "curiosidad",
                                    "lugar", "habito",  "ejercicio", "receta", "clave", "regla", "ventaja", "cosa", "tip", "beneficio", "ejemplo", "libro", "pelicula"};
    const auto words = wordsOf(topic);
    for (size_t i = 0; i + 1 < words.size(); ++i) {
        const QString w = q(bare(words[i]));
        bool number = false;
        int n = w.toInt(&number);
        if (!number)
            n = int(names.indexOf(w)) + 2; // −1 → 1: no es un número
        if (n < 2 || n > 12)
            continue;
        // Lo que se cuenta va detrás, a veces tras un adjetivo («tres buenos consejos»).
        for (size_t k = i + 1; k < std::min(words.size(), i + 3); ++k) {
            const QString thing = q(bare(words[k]));
            if (std::any_of(things.begin(), things.end(), [&](const QString& t) { return thing == t + u's' || thing == t + QStringLiteral("es"); }))
                return n;
        }
    }
    return 0;
}

std::string headingFor(const std::string& narration)
{
    QStringList words;
    for (const std::string& raw : wordsOf(narration)) {
        const QString w = q(raw);
        if (words.size() >= 3 && QStringLiteral("—–(").contains(w[0]))
            break; // un inciso
        words << w;
        if (endsSentence(raw) || words.size() == 8 || (words.size() >= 3 && QStringLiteral(",;:").contains(w.back())))
            break;
    }
    // No se termina en una palabra que pide otra detrás.
    if (!words.isEmpty() && words.last().back().isLetterOrNumber())
        while (words.size() > 2 && linkWords().contains(words.last().toLower()))
            words.removeLast();
    QString s = words.join(u' ');
    while (!s.isEmpty() && QStringLiteral(".,;:").contains(s.back()))
        s.chop(1);
    return s.toStdString();
}

int suggestMedia(const Project& p, std::vector<Scene>& scenes)
{
    std::map<Id, std::set<std::string>> known;
    for (const MediaItem& m : p.media) {
        if (!m.hasVideo)
            continue;
        std::string text = m.name.substr(0, m.name.find_last_of('.'));
        for (const auto* tags : {&m.tags, &m.contentTags})
            for (const std::string& t : *tags)
                text += " " + t;
        known[m.id] = rootsOf(text);
    }
    std::map<Id, int> uses;
    for (const Scene& s : scenes)
        ++uses[s.mediaId];
    int changed = 0;
    for (size_t i = 0; i < scenes.size(); ++i) {
        Scene& s = scenes[i];
        if (s.mediaId != kNoId || s.usePicture)
            continue;
        const Id before = i > 0 ? scenes[i - 1].mediaId : kNoId, after = i + 1 < scenes.size() ? scenes[i + 1].mediaId : kNoId;
        const auto seen = rootsOf(s.visual), said = rootsOf(s.narration);
        double best = 0;
        for (const MediaItem& m : p.media) {
            const auto it = known.find(m.id);
            // Nunca dos escenas seguidas con lo mismo, ni más de dos en todo el video.
            if (it == known.end() || m.id == before || m.id == after || uses[m.id] >= 2)
                continue;
            const double match = 2.0 * common(seen, it->second) + common(said, it->second);
            // Mejor uno que todavía no salga; repetir solo compensa si coincide mucho más.
            const double score = match - (match > 0 ? 0.9 * uses[m.id] : 0.0);
            if (score > best) {
                best = score;
                s.mediaId = m.id;
            }
        }
        if (s.mediaId != kNoId) {
            ++uses[s.mediaId];
            ++changed;
        }
    }
    return changed;
}

std::vector<TranscriptWord> alignWords(const std::string& text, const std::vector<TranscriptWord>& heard, TimeUs duration)
{
    std::vector<TranscriptWord> out;
    std::vector<std::string> a;
    for (const std::string& w : wordsOf(text)) {
        out.push_back({0, 0, w, 1.0f});
        a.push_back(bare(w));
    }
    // Lo reconocido, palabra a palabra.
    std::vector<std::string> b;
    std::vector<std::pair<TimeUs, TimeUs>> times;
    for (const TranscriptWord& h : heard)
        if (std::string w = bare(h.text); !w.empty()) {
            b.push_back(std::move(w));
            times.push_back({std::clamp<TimeUs>(h.start, 0, duration), std::clamp<TimeUs>(h.end, 0, duration)});
        }
    // Alineación de las dos listas que más parecido suma.
    const size_t n = a.size(), m = b.size();
    std::vector<float> score((n + 1) * (m + 1), 0.0f), same(n * m, 0.0f);
    const auto at = [&](size_t i, size_t j) -> float& { return score[i * (m + 1) + j]; };
    for (size_t i = 1; i <= n; ++i)
        for (size_t j = 1; j <= m; ++j) {
            const double s = similarity(a[i - 1], b[j - 1]);
            same[(i - 1) * m + j - 1] = s >= 0.5 ? float(s) : 0.0f;
            at(i, j) = std::max({at(i - 1, j), at(i, j - 1), at(i - 1, j - 1) + same[(i - 1) * m + j - 1]});
        }
    std::vector<int> match(n, -1);
    for (size_t i = n, j = m; i > 0 && j > 0;) {
        const float s = same[(i - 1) * m + j - 1];
        if (s > 0 && at(i, j) == at(i - 1, j - 1) + s) {
            match[i - 1] = int(j - 1);
            --i, --j;
        } else if (at(i, j) == at(i - 1, j)) {
            --i;
        } else {
            --j;
        }
    }
    // Los tramos sin reconocer se reparten, según el largo de cada palabra, el hueco entre sus vecinas.
    TimeUs last = 0;
    for (size_t i = 0; i < n;) {
        if (match[i] >= 0) {
            out[i].start = std::max(last, times[size_t(match[i])].first);
            out[i].end = std::max(out[i].start, times[size_t(match[i])].second);
            last = out[i++].end;
            continue;
        }
        size_t to = i;
        double letters = 0;
        while (to < n && match[to] < 0)
            letters += double(a[to++].size()) + 1;
        const TimeUs next = to < n ? std::max(last, times[size_t(match[to])].first) : std::max(last, duration);
        // Al final no se estira más de lo que se tarda en decirlo.
        const TimeUs span = std::min<TimeUs>(next - last, TimeUs(letters * 110'000));
        double done = 0;
        const TimeUs from = to < n ? next - span : last;
        for (; i < to; ++i) {
            out[i].start = from + TimeUs(double(span) * done / letters);
            done += double(a[i].size()) + 1;
            out[i].end = from + TimeUs(double(span) * done / letters);
        }
        last = out[to - 1].end;
    }
    return out;
}

bool build(Project& p, const Build& b)
{
    size_t total = 0;
    for (const Scene& s : b.scenes)
        total += size_t(countWords(s.narration));
    if (b.scenes.empty() || total == 0 || total != b.words.size() || b.voice.path.empty())
        return false;

    // Dónde: la línea de tiempo si está vacía; si no, un compuesto después del final.
    bool compound = false;
    for (const auto* list : {&p.videoTracks, &p.audioTracks})
        for (const Track& t : *list)
            compound = compound || !t.clips.empty() || t.locked;
    const FramePos length = p.settings.framesIn(b.voice.duration + kTail);
    Id compoundClip = kNoId;
    if (compound) {
        Sequence seq;
        seq.id = p.newId();
        seq.name = b.title;
        seq.videoTracks.push_back({});
        seq.videoTracks.back().id = p.newId();
        seq.videoTracks.back().name = "V1";
        seq.audioTracks.push_back({});
        seq.audioTracks.back().id = p.newId();
        seq.audioTracks.back().kind = TrackKind::Audio;
        seq.audioTracks.back().name = "A1";
        Clip c;
        c.id = compoundClip = p.newId();
        c.sequenceId = seq.id;
        c.start = p.duration();
        c.duration = length;
        auto track = std::find_if(p.videoTracks.begin(), p.videoTracks.end(), [](const Track& t) { return !t.locked && !t.hidden; });
        const Id trackId = track != p.videoTracks.end() ? track->id : edit::addTrack(p, TrackKind::Video);
        const Id sequence = seq.id;
        p.sequences.push_back(std::move(seq));
        p.findTrack(trackId)->clips.push_back(std::move(c)); // va detrás de todo
        if (!edit::openSequence(p, sequence))
            return false;
    }

    const auto mediaFor = [&](const MediaItem& item) {
        const auto same = std::find_if(p.media.begin(), p.media.end(), [&](const MediaItem& m) { return m.path == item.path; });
        return same != p.media.end() ? same->id : edit::addMedia(p, item);
    };
    const Id voice = mediaFor(b.voice);
    const Id music = b.music.path.empty() ? kNoId : mediaFor(b.music);
    edit::setTranscript(p, voice, std::make_shared<const Transcript>(Transcript{"es", "guion", b.words}));

    Tracks tracks{};
    while (p.videoTracks.size() < 2)
        edit::addTrack(p, TrackKind::Video);
    while (p.audioTracks.size() < (music != kNoId ? 2u : 1u))
        edit::addTrack(p, TrackKind::Audio);
    tracks.picture = p.videoTracks[0].id;
    tracks.text = p.videoTracks[1].id;
    tracks.voice = p.audioTracks[0].id;
    edit::renameTrack(p, tracks.voice, b.voiceTrack);

    // Cada escena empieza en mitad de la pausa anterior; la primera, al principio.
    std::vector<FramePos> cuts{0};
    for (size_t i = 0, word = 0; i + 1 < b.scenes.size(); ++i) {
        word += size_t(countWords(b.scenes[i].narration));
        if (word == 0 || word >= b.words.size())
            return false;
        cuts.push_back(std::max(cuts.back() + 1, p.settings.timeToFrame((b.words[word - 1].end + b.words[word].start) / 2)));
    }
    cuts.push_back(std::max(cuts.back() + 1, length));

    const FramePos spoken = edit::availableFrames(p, *p.findMedia(voice), 0);
    std::map<Id, TimeUs> used;
    int stills = 0;
    for (size_t i = 0; i < b.scenes.size(); ++i) {
        const Scene& s = b.scenes[i];
        const FramePos start = cuts[i], end = cuts[i + 1];
        const FramePos voiceEnd = std::min(end, spoken);
        if (voiceEnd > start) {
            Clip* c = p.findClip(edit::placeClip(p, tracks.voice, voice, start, p.settings.frameToTime(start), voiceEnd - start));
            if (!c)
                return false;
            c->audioFx.gainDb = b.voiceGainDb;
        }
        const MediaItem* found = p.findMedia(s.mediaId);
        const MediaItem media = found ? *found : MediaItem{};
        const bool ok = media.hasVideo ? placePicture(p, tracks.picture, media, start, end, stills++ % 2 == 0, used)
                                       : placeHeading(p, tracks, s, i, start, end - start);
        if (!ok)
            return false;
    }

    if (music != kNoId) {
        tracks.music = p.audioTracks[1].id;
        edit::renameTrack(p, tracks.music, b.musicTrack);
        std::vector<Id> clips;
        for (FramePos at = 0; at < length;) { // una pista más corta se repite
            const FramePos n = std::min(length - at, edit::availableFrames(p, *p.findMedia(music), 0));
            const Id id = n > 0 ? edit::placeClip(p, tracks.music, music, at, 0, n) : kNoId;
            if (id == kNoId)
                return false;
            p.findClip(id)->volume = Animated(kMusicVolume);
            p.findClip(id)->audioFx.gainDb = b.musicGainDb;
            clips.push_back(id);
            at += n;
        }
        const FramePos fade = p.settings.framesIn(kTail);
        edit::setAudioFades(p, clips.back(), 0, std::min(fade, p.findClip(clips.back())->duration / 2));
        std::vector<std::pair<FramePos, FramePos>> speech;
        for (const TranscriptWord& w : b.words)
            speech.push_back({p.settings.timeToFrame(w.start), p.settings.timeToFrame(w.end) + 1});
        edit::setDucking(p, clips, speech, kMusicUnderVoice, p.settings.framesIn(400'000));
    }

    if (b.subtitles) {
        const SubtitleStylePreset* preset = findSubtitleStyle(b.subtitleStyle);
        CueOptions options;
        if (preset) {
            options.maxCharsPerLine = preset->maxCharsPerLine;
            options.maxLines = preset->maxLines;
        }
        if (p.settings.height > p.settings.width)
            options.maxCharsPerLine = std::min(options.maxCharsPerLine, 20);
        // De las palabras del guion, no de la línea de tiempo: un corte de escena puede caer dentro de una.
        std::vector<TimedWord> words;
        for (const TranscriptWord& w : b.words)
            words.push_back({w.start, w.end, w.text, kNoId});
        auto cues = makeCues(words, options);
        if (preset && preset->uppercase)
            for (Cue& cue : cues)
                cue.text = q(cue.text).toUpper().toStdString();
        edit::addSubtitleTrack(p, cues, preset ? preset->style : subtitleStyle(), b.subtitleTrack, preset ? preset->y : kSubtitleOffsetY);
    }
    if (compound) {
        if (!edit::closeSequence(p))
            return false;
        // Mientras la secuencia estaba vacía, el clip se quedó en nada. Es el último de su pista.
        Clip* c = p.findClip(compoundClip);
        if (!c)
            return false;
        c->duration = p.sequenceDuration(c->sequenceId);
    }
    edit::normalize(p);
    return true;
}

} // namespace movix::core::story
