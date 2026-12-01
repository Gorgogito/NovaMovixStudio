// Borrar objetos: relleno del hueco con LaMa y borrado de un objeto en todo un video.
#include "ai/Inpaint.h"
#include "media/FrameConvert.h"
#include "media/VideoDecoder.h"
#include "TestMedia.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>

using namespace movix;

namespace {

std::string model(const char* folder)
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / folder / "model.onnx").string();
}
std::string folder(const char* name)
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / name).string();
}

std::vector<uint8_t> frameAt(const std::string& path, double t, int w, int h)
{
    media::VideoDecoder dec;
    REQUIRE(dec.open(path));
    REQUIRE(dec.seek(fromSeconds(t)));
    auto f = dec.decodeNext();
    REQUIRE(f);
    std::vector<uint8_t> rgba;
    REQUIRE(media::frameToRgba(*f, w, h, rgba));
    return rgba;
}

// Píxeles «de bola» (rojos): rojo alto y verde y azul bajos.
int redPixels(const std::vector<uint8_t>& rgba)
{
    int n = 0;
    for (size_t i = 0; i < rgba.size(); i += 4)
        if (rgba[i] > 180 && rgba[i + 1] < 90 && rgba[i + 2] < 90)
            ++n;
    return n;
}

} // namespace

TEST_CASE("Borrar objetos: ensanchar la máscara y la ventana", "[ai][borrar]")
{
    const int w = 100, h = 80;
    std::vector<uint8_t> mask(size_t(w) * h, 0);
    CHECK(ai::windowAround(mask, w, h).empty());
    mask[size_t(40) * w + 50] = 255;
    ai::dilateMask(mask, w, h, 3);
    int count = 0;
    for (uint8_t v : mask)
        count += v > 127;
    CHECK(count == 7 * 7);
    CHECK(mask[size_t(37) * w + 47] == 255);
    CHECK(mask[size_t(36) * w + 47] == 0);
    ai::dilateMask(mask, w, h, 0); // sin cambio
    CHECK(mask[size_t(37) * w + 47] == 255);

    const auto window = ai::windowAround(mask, w, h);
    REQUIRE_FALSE(window.empty());
    CHECK(window.x >= 0);
    CHECK(window.y >= 0);
    CHECK(window.x + window.width <= w);
    CHECK(window.y + window.height <= h);
    // Contiene toda la máscara.
    CHECK(window.x <= 47);
    CHECK(window.x + window.width > 53);
    CHECK(window.y <= 37);
    CHECK(window.y + window.height > 43);
}

TEST_CASE("Borrar objetos: LaMa rellena el hueco con el fondo", "[ai][borrar]")
{
    if (!std::filesystem::exists(model("lama")))
        SKIP("Falta el modelo de prueba");
    // Un fondo en degradado con rayas suaves y un cuadrado rojo encima.
    const int w = 320, h = 240;
    std::vector<uint8_t> rgba(size_t(w) * h * 4, 255), original;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = rgba.data() + (size_t(y) * w + size_t(x)) * 4;
            p[0] = uint8_t(60 + 100 * y / h);
            p[1] = uint8_t(100 + 60 * x / w);
            p[2] = uint8_t(130 + 20 * std::sin(x / 8.0));
        }
    original = rgba;
    std::vector<uint8_t> mask(size_t(w) * h, 0);
    for (int y = 90; y < 150; ++y)
        for (int x = 130; x < 190; ++x) {
            uint8_t* p = rgba.data() + (size_t(y) * w + size_t(x)) * 4;
            p[0] = 230;
            p[1] = 30;
            p[2] = 30;
            mask[size_t(y) * w + size_t(x)] = 255;
        }
    std::string error;
    REQUIRE(ai::inpaintFrame(model("lama"), rgba.data(), w, h, mask, {}, &error));
    // Dentro del hueco ya no hay rojo y el color se parece al del fondo original.
    CHECK(redPixels(rgba) == 0);
    double error2 = 0;
    for (int y = 90; y < 150; ++y)
        for (int x = 130; x < 190; ++x)
            for (int c = 0; c < 3; ++c) {
                const double d = double(rgba[(size_t(y) * w + size_t(x)) * 4 + size_t(c)]) - original[(size_t(y) * w + size_t(x)) * 4 + size_t(c)];
                error2 += d * d;
            }
    const double rms = std::sqrt(error2 / (60.0 * 60.0 * 3.0));
    INFO("error medio " << rms);
    CHECK(rms < 40.0);
    // Lejos del hueco, nada cambia.
    for (int x = 0; x < 60; ++x)
        for (int c = 0; c < 3; ++c)
            CHECK(rgba[(size_t(10) * w + size_t(x)) * 4 + size_t(c)] == original[(size_t(10) * w + size_t(x)) * 4 + size_t(c)]);
    // Sin máscara, no se toca nada.
    auto copy = original;
    REQUIRE(ai::inpaintFrame(model("lama"), copy.data(), w, h, std::vector<uint8_t>(size_t(w) * h, 0), {}, &error));
    CHECK(copy == original);
    // Un fotograma que no es válido se rechaza.
    CHECK_FALSE(ai::inpaintFrame(model("lama"), copy.data(), 4, 4, std::vector<uint8_t>(16, 0), {}, &error));
}

TEST_CASE("Borrar objetos: la bola desaparece de todo el video", "[ai][borrar]")
{
    if (!std::filesystem::exists(model("lama")) || !std::filesystem::exists(folder("sam2-tiny")))
        SKIP("Faltan los modelos de prueba");
    const std::string output = (std::filesystem::temp_directory_path() / "movix_borrar_bola.mp4").string();
    std::filesystem::remove(output);
    ai::VideoResult result;
    std::string error;
    // La bola está en el centro (320, 180) en el instante 0.
    REQUIRE(ai::eraseObject(model("lama"), folder("sam2-tiny"), test::mediaPath("subject_ball.mp4"), 0, 0, 0, 0.5, 0.5, output, result,
                            &error));
    INFO(error);
    CHECK(result.frames == 10);
    CHECK(result.width == 640);
    CHECK(result.height == 360);
    CHECK(std::filesystem::exists(output));
    // Antes había bola; después, nada que se parezca (en tres instantes distintos).
    for (double t : {0.0, 0.4, 0.8}) {
        INFO(t);
        CHECK(redPixels(frameAt(test::mediaPath("subject_ball.mp4"), t, 640, 360)) > 5000);
        CHECK(redPixels(frameAt(output, t, 640, 360)) < 300);
    }
    std::filesystem::remove(output);
}
