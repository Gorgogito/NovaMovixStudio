// F10: subtítulos dinámicos (palabra resaltada) y montaje al ritmo.
#include "AiController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "core/Edits.h"
#include "core/Otio.h"
#include "core/ProjectFile.h"
#include "core/Subtitles.h"
#include "core/Timeline.h"
#include "core/Transcript.h"
#include "render/GraphicsRenderer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QFontDatabase>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

using namespace movix;
using namespace movix::core;
using Catch::Approx;

namespace {

constexpr int W = 640, H = 360;

std::string loadedFont() // la plataforma sin pantalla no tiene las fuentes del sistema
{
    static const std::string family = [] {
        const int id = QFontDatabase::addApplicationFont(QStringLiteral("C:/Windows/Fonts/arialbd.ttf"));
        const QStringList families = QFontDatabase::applicationFontFamilies(id);
        return families.isEmpty() ? std::string() : families.front().toStdString();
    }();
    REQUIRE_FALSE(family.empty());
    return family;
}

QImage draw(const TitleStyle& s, int word)
{
    const auto frame = render::QtGraphicsRenderer().render(s, W, H, -1, word);
    return QImage(frame->rgba.data(), frame->width, frame->height, frame->width * 4, QImage::Format_RGBA8888).copy();
}

// Caja de los píxeles de color rojo (el del resaltado de las pruebas).
QRect red(const QImage& image)
{
    QRect box;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QRgb p = image.pixel(x, y);
            if (qAlpha(p) > 200 && qRed(p) > 220 && qGreen(p) < 40 && qBlue(p) < 40)
                box |= QRect(x, y, 1, 1);
        }
    return box;
}

int painted(const QImage& image)
{
    int n = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            n += qAlpha(image.pixel(x, y)) > 128 ? 1 : 0;
    return n;
}

TitleStyle dynamic(WordEffect effect, const std::string& text = "MMMM MMMM\nMMMM")
{
    TitleStyle s;
    s.text = text;
    s.font = loadedFont();
    s.size = 0.14;
    s.shadow = false;
    s.wordEffect = effect;
    s.highlightColor = 0xFFFF0000;
    return s;
}

} // namespace

TEST_CASE("F10: qué palabra se está diciendo", "[core][f10]")
{
    CHECK(countWords("") == 0);
    CHECK(countWords("  \n ") == 0);
    CHECK(countWords("¿Qué tal,\nseñor Núñez?  Bien.") == 5);
    TitleStyle s;
    s.text = "uno dos tres";
    s.wordTimes = {0.2, 0.9, 1.5};
    CHECK(activeWord(s, 0.0, 3.0) == -1);
    CHECK(activeWord(s, 0.2, 3.0) == 0);
    CHECK(activeWord(s, 1.4, 3.0) == 1);
    CHECK(activeWord(s, 2.9, 3.0) == 2);
    // Si el texto cambia y ya no hay un tiempo por palabra, se reparten por su longitud.
    s.text = "a bcdefgh i";
    s.wordTimes = {0.2};
    const auto starts = wordStarts(s, 12.0);
    REQUIRE(starts.size() == 3);
    CHECK(starts[0] == 0.0);
    CHECK(starts[1] == Approx(12.0 * 2 / 12));
    CHECK(starts[2] == Approx(12.0 * 10 / 12));

    // De la transcripción: cada subtítulo guarda cuándo empieza cada palabra.
    std::vector<TimedWord> words{{fromSeconds(1.0), fromSeconds(1.4), "Hola"},
                                 {fromSeconds(1.6), fromSeconds(2.0), "a todos."},
                                 {fromSeconds(4.0), fromSeconds(4.5), "Adiós."}};
    const auto cues = makeCues(words);
    REQUIRE(cues.size() == 2);
    REQUIRE(cues[0].wordTimes.size() == 3); // «a todos.» son dos palabras
    CHECK(cues[0].wordTimes[0] == Approx(0.0));
    CHECK(cues[0].wordTimes[2] == Approx(0.6));
    CHECK(cues[1].wordTimes == std::vector<double>{0.0});
}

TEST_CASE("F10: subtítulos dinámicos en la línea de tiempo", "[core][f10]")
{
    Project p = Project::createDefault(); // 30 fps
    TitleStyle style = findSubtitleStyle("resaltado")->style;
    const std::vector<Cue> cues{{fromSeconds(1.0), fromSeconds(4.0), "uno dos tres", {0.0, 1.0, 2.0}}};
    const Id track = edit::addSubtitleTrack(p, cues, style, "Subtítulos", 0.2);
    const Clip first = p.findTrack(track)->clips[0];
    CHECK(first.transform.y.value == Approx(0.2));
    CHECK(first.title->wordTimes == std::vector<double>{0.0, 1.0, 2.0});
    auto word = [&](FramePos f) {
        for (const VideoLayer& l : videoLayersAt(p, f))
            if (l.title)
                return l.titleWord;
        return -2;
    };
    CHECK(word(30) == 0);
    CHECK(word(59) == 0);
    CHECK(word(60) == 1);
    CHECK(word(119) == 2);
    // Al dividir, cada parte sigue resaltando a su hora.
    const Id right = edit::splitClip(p, first.id, 75);
    REQUIRE(right != kNoId);
    CHECK(word(74) == 1);
    CHECK(word(75) == 1);
    CHECK(word(90) == 2);
    // Y al recortar el comienzo.
    REQUIRE(edit::trimClip(p, first.id, edit::Edge::Start, 45));
    CHECK(word(59) == 0);
    CHECK(word(60) == 1);
    // Sin resaltado no hay palabra activa.
    TitleStyle plain = *p.findClip(first.id)->title;
    plain.wordEffect = WordEffect::None;
    REQUIRE(edit::setTitleStyle(p, first.id, plain));
    CHECK(word(60) == -1);

    // La apariencia para toda la pista conserva texto y tiempos.
    TitleStyle other = findSubtitleStyle("karaoke")->style;
    other.text = "no se copia";
    const auto times = p.findClip(right)->title->wordTimes;
    CHECK(edit::applySubtitleStyle(p, track, other) == 2);
    CHECK(p.findClip(right)->title->wordEffect == WordEffect::Karaoke);
    CHECK(p.findClip(right)->title->text == "uno dos tres");
    CHECK(p.findClip(right)->title->wordTimes == times);
    CHECK(edit::applySubtitleStyle(p, track, other) == 0);

    const auto loaded = deserializeProject(serializeProject(p, "C:/p/a.mxproj"), "C:/p/a.mxproj");
    INFO(loaded.error.toStdString());
    REQUIRE(loaded.project);
    CHECK(*loaded.project == p);
    const auto imported = otio::importTimeline(otio::exportTimeline(p, "a"), {}, {});
    REQUIRE(imported.project);
    CHECK(imported.project->videoTracks.back().clips[1].title == p.findClip(right)->title);
}

TEST_CASE("F10: dibujo de la palabra resaltada", "[render][f10]")
{
    const QImage base = draw(dynamic(WordEffect::None), 1);
    CHECK(red(base).isNull()); // sin efecto no cambia nada
    CHECK(base == draw(dynamic(WordEffect::None), -1));

    const QImage first = draw(dynamic(WordEffect::Color), 0);
    const QImage second = draw(dynamic(WordEffect::Color), 1);
    const QImage third = draw(dynamic(WordEffect::Color), 2);
    CHECK(draw(dynamic(WordEffect::Color), -1) == base);
    CHECK(draw(dynamic(WordEffect::Color), 99) == base);
    REQUIRE_FALSE(red(first).isNull());
    CHECK(red(first).right() < W / 2);  // la primera, a la izquierda
    CHECK(red(second).left() > W / 2);  // la segunda, a la derecha
    CHECK(red(third).top() > red(first).bottom()); // la tercera, en la segunda línea
    // Mismas letras (los bordes suavizados se pintan dos veces y engordan un poco).
    CHECK(painted(first) == Approx(painted(base)).margin(painted(base) * 0.04));

    // Karaoke: lo ya dicho queda coloreado.
    const QRect said = red(draw(dynamic(WordEffect::Karaoke), 1));
    CHECK(said.left() == red(first).left());
    CHECK(said.right() == red(second).right());
    // Aparecen: solo lo dicho.
    CHECK(painted(draw(dynamic(WordEffect::Reveal), -1)) == 0);
    const int one = painted(draw(dynamic(WordEffect::Reveal), 0)), two = painted(draw(dynamic(WordEffect::Reveal), 1));
    CHECK(one == Approx(painted(base) / 3.0).margin(painted(base) * 0.05));
    CHECK(two == Approx(painted(base) * 2 / 3.0).margin(painted(base) * 0.05));
    CHECK(draw(dynamic(WordEffect::Reveal), 2) == base);
    // Recuadro detrás de la palabra, mayor que sus letras.
    const QRect box = red(draw(dynamic(WordEffect::Box), 0));
    CHECK(box.width() > red(first).width());
    CHECK(box.height() > red(first).height());
    CHECK(box.contains(red(first).center()));
    // Agrandada.
    const QRect big = red(draw(dynamic(WordEffect::Pop), 0));
    CHECK(big.width() > red(first).width() * 1.04);
    CHECK(big.height() > red(first).height() * 1.04);
    CHECK(std::abs(big.center().x() - red(first).center().x()) <= 3);

    // En curva también, y con textos raros.
    TitleStyle curved = dynamic(WordEffect::Color, "AAAA BBBB CCCC");
    curved.curve = 120;
    CHECK(red(draw(curved, 0)).right() < red(draw(curved, 2)).left());
    for (int effect = 0; effect < kWordEffectCount; ++effect)
        for (const char* text : {"", "\n\n", "a", "uno\n\n dos \t tres ", "\xF0\x9F\x8E\xAC hola"})
            for (double curve : {0.0, 200.0}) {
                TitleStyle s = dynamic(WordEffect(effect), text);
                s.curve = curve;
                s.glow = 0.3;
                s.outline = 0.1;
                for (int word : {-1, 0, 1, 2, 7})
                    CHECK(draw(s, word).size() == QSize(W, H));
            }
    // Los estilos preparados se guardan tal cual y se distinguen.
    std::set<std::string> ids;
    for (const SubtitleStylePreset& preset : subtitleStyles()) {
        INFO(preset.id);
        CHECK(ids.insert(preset.id).second);
        CHECK(titleFromJson(titleToJson(preset.style)).wordEffect == preset.style.wordEffect);
        CHECK(preset.maxCharsPerLine >= 8);
    }
    CHECK(subtitleStyles().front().style == subtitleStyle()); // el clásico no cambia
}

TEST_CASE("F10: montaje al ritmo", "[core][f10]")
{
    Project p = Project::createDefault();
    MediaItem video;
    video.hasVideo = true;
    video.hasAudio = true;
    video.width = 1920;
    video.height = 1080;
    video.frameRate = 30;
    video.duration = 20 * kUsPerSecond;
    video.path = "C:/v/a.mp4";
    const Id m1 = edit::addMedia(p, video);
    video.path = "C:/v/b.mp4";
    const Id m2 = edit::addMedia(p, video);
    const Id v1 = p.videoTracks[0].id;
    const Id a = edit::placeClip(p, v1, m1, 0, fromSeconds(2.0), 90); // 3 s desde el segundo 2
    const Id b = edit::placeClip(p, v1, m2, 90, 0, 60);               // 2 s
    const std::vector<FramePos> beats{0, 15, 30, 45, 60, 75, 90, 105, 120, 135};
    const Project before = p;

    edit::MontageOptions options; // cada 2 pulsos: tramos de 30 fotogramas, y el último de 15
    REQUIRE(edit::beatMontage(p, {b, a}, beats, options) == 5);
    CHECK(p.validate());
    const auto& clips = p.videoTracks[0].clips;
    REQUIRE(clips.size() == 5);
    const std::vector<FramePos> starts{0, 30, 60, 90, 120}, lengths{30, 30, 30, 30, 15};
    for (size_t i = 0; i < clips.size(); ++i) {
        INFO(i);
        CHECK(clips[i].start == starts[i]);
        CHECK(clips[i].duration == lengths[i]);
        CHECK(clips[i].mediaId == (i % 2 ? m2 : m1)); // por turnos, en el orden de la línea de tiempo
        CHECK(clips[i].volume.value == 0.0);
    }
    // Cada clip sigue por donde iba, dentro de lo recortado, y vuelve a empezar al acabarse.
    CHECK(clips[0].sourceIn == fromSeconds(2.0));
    CHECK(clips[2].sourceIn == fromSeconds(3.0));
    CHECK(clips[4].sourceIn == fromSeconds(4.0));
    CHECK(clips[1].sourceIn == 0);
    CHECK(clips[3].sourceIn == fromSeconds(1.0));

    // Sin repetir, cada clip una vez; con el audio.
    p = before;
    options.repeat = false;
    options.muteClips = false;
    options.beatsPerCut = 4;
    REQUIRE(edit::beatMontage(p, {a, b}, beats, options) == 2);
    CHECK(p.videoTracks[0].clips.size() == 2);
    CHECK(p.videoTracks[0].clips[1].start == 60);
    CHECK(p.videoTracks[0].clips[1].duration == 60);
    CHECK(p.videoTracks[0].clips[0].volume.value == 1.0);

    // Cada tramo lo ocupa un clip que alcance (el primero, de 90, solo «a»); una imagen sirve para
    // cualquiera.
    p = before;
    options.repeat = true;
    options.beatsPerCut = 6; // 90 fotogramas: solo «a» los tiene
    REQUIRE(edit::beatMontage(p, {a, b}, beats, options) == 2);
    CHECK(p.videoTracks[0].clips[0].mediaId == m1);
    CHECK(p.videoTracks[0].clips[0].duration == 90);
    CHECK(p.videoTracks[0].clips[1].mediaId == m2);
    CHECK(p.videoTracks[0].clips[1].duration == 45);
    p = before;
    MediaItem still;
    still.hasVideo = true;
    still.isStill = true;
    still.width = 100;
    still.height = 100;
    still.path = "C:/v/c.png";
    const Id image = edit::placeClip(p, v1, edit::addMedia(p, still), 200, 0, 10);
    options.beatsPerCut = 9;
    REQUIRE(edit::beatMontage(p, {image}, beats, options) == 1);
    // V1 está ocupada por «a» y «b» en ese tramo: va a una pista nueva.
    CHECK(p.videoTracks[0].clips.size() == 2);
    REQUIRE(p.videoTracks.size() == 2);
    CHECK(p.videoTracks[1].clips[0].duration == 135);

    // Sin pulsos, sin clips o con la pista bloqueada no se toca nada.
    p = before;
    CHECK(edit::beatMontage(p, {a, b}, {10}, {}) == 0);
    CHECK(edit::beatMontage(p, {}, beats, {}) == 0);
    REQUIRE(edit::setTrackLocked(p, v1, true));
    CHECK(edit::beatMontage(p, {a, b}, beats, {}) == 0);
}

TEST_CASE("F10: montaje y subtítulos desde la aplicación", "[app][f10]")
{
    QTemporaryDir dir;
    qputenv("MOVIX_TEMPLATES_DIR", dir.path().toUtf8());
    ProjectController project;
    project.newProject();
    QString notice;
    QObject::connect(&project, &ProjectController::notice, [&](const QString& text) { notice = text; });
    REQUIRE(project.addShape("rectangulo", -1, 0));
    const qint64 shape = project.selection()[0].toLongLong();
    CHECK_FALSE(project.beatMontage(1, true, true)); // sin pulsos
    CHECK_FALSE(notice.isEmpty());
    for (int frame : {0, 20, 40, 60}) {
        project.player()->seekFrame(frame);
        QTest::qWait(30);
        project.addMarker();
    }
    project.select(shape, false);
    const QVariantMap info = project.montageInfo();
    CHECK(info["clips"].toInt() == 1);
    REQUIRE(info["beats"].toInt() >= 2);
    REQUIRE(project.beatMontage(1, true, true));
    CHECK(project.project().validate());
    CHECK(project.selection().isEmpty());
    project.undo();
    CHECK(project.project().findClip(Id(shape)));

    // Resaltado desde las propiedades y para toda la pista.
    REQUIRE(project.addTitle(0, -1, 200));
    const qint64 first = project.selection()[0].toLongLong();
    project.setTitleStyle(first, {{"wordEffect", 2}, {"highlightColor", "#ff00ff00"}});
    project.endInteraction();
    const QVariantMap title = project.clipInfo(first)["title"].toMap();
    CHECK(title["wordEffect"].toInt() == 2);
    CHECK(title["highlightColor"].toString().compare("#ff00ff00", Qt::CaseInsensitive) == 0);
    const qint64 track = project.clipInfo(first)["trackId"].toLongLong();
    REQUIRE(project.addTitle(0, track, 600));
    const qint64 second = project.selection()[0].toLongLong();
    project.applyTitleStyleToTrack(first);
    CHECK(project.clipInfo(second)["title"].toMap()["wordEffect"].toInt() == 2);
    qunsetenv("MOVIX_TEMPLATES_DIR");
}

TEST_CASE("F10: subtítulos dinámicos con la transcripción real", "[ai][app][f10]")
{
    const std::filesystem::path models(MOVIX_TEST_MODELS_DIR);
    if (!std::filesystem::exists(models / "ggml-base.bin") || !std::filesystem::exists(models / "ggml-silero-v6.2.0.bin"))
        SKIP("Faltan los modelos de prueba");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(test::mediaPath("speech_noisy.wav")))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 10000));
    REQUIRE(project.appendToTimeline(qint64(project.project().media[0].id)));
    CHECK(ai.subtitleStyles().size() == int(subtitleStyles().size()));
    ai.transcribe("whisper-base", "es", false, true, 14, 1, "impacto");
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    INFO((errors.isEmpty() ? QString() : errors.last().at(0).toString()).toStdString());
    REQUIRE(errors.isEmpty());
    const Track& track = project.project().videoTracks.back();
    REQUIRE(track.clips.size() >= 4);
    for (const Clip& c : track.clips) {
        REQUIRE(c.title);
        INFO(c.title->text);
        CHECK(c.title->wordEffect == WordEffect::Pop);
        CHECK(c.title->font == "Impact");
        CHECK(c.transform.y.value == Approx(0.2));
        const QString text = QString::fromStdString(c.title->text);
        CHECK(text == text.toUpper());
        // Un tiempo por palabra, en orden y dentro del clip.
        const auto& times = c.title->wordTimes;
        REQUIRE(int(times.size()) == countWords(c.title->text));
        CHECK(std::is_sorted(times.begin(), times.end()));
        CHECK(times.front() >= -0.05);
        CHECK(times.back() <= toSeconds(project.project().settings.frameToTime(c.duration)));
    }
    qunsetenv("MOVIX_MODELS_DIR");
}

// Hoja para revisar a la vista los estilos (con QT_QPA_PLATFORM=windows y MOVIX_SUBTITLE_SHEET).
TEST_CASE("F10: hoja de estilos de subtítulos", "[.hoja-subtitulos]")
{
    const QString path = qEnvironmentVariable("MOVIX_SUBTITLE_SHEET");
    REQUIRE_FALSE(path.isEmpty());
    const auto& styles = subtitleStyles();
    QImage sheet(3 * 646, int(styles.size()) * 366, QImage::Format_RGB32);
    sheet.fill(QColor(30, 34, 46));
    QPainter p(&sheet);
    int row = 0;
    for (const SubtitleStylePreset& preset : styles) {
        TitleStyle s = preset.style;
        const QString text = QString::fromUtf8(preset.maxLines == 1 ? "Hola a todos" : "Hoy vamos a ver\ncómo se hace");
        s.text = (preset.uppercase ? text.toUpper() : text).toStdString();
        for (int col = 0; col < 3; ++col) {
            const QPoint at(col * 646, row * 366);
            p.fillRect(QRect(at, QSize(W, H)), QColor(86, 110, 130));
            const auto frame = render::QtGraphicsRenderer().render(s, W, H, -1, col);
            p.drawImage(at + QPoint(0, int(preset.y * H * 0.5)),
                        QImage(frame->rgba.data(), W, H, W * 4, QImage::Format_RGBA8888));
        }
        p.setPen(Qt::white);
        p.drawText(QPoint(8, row * 366 + 16), QString::fromStdString(preset.name));
        ++row;
    }
    p.end();
    CHECK(sheet.save(path));
}
