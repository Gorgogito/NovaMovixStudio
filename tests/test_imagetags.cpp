#include "AiController.h"
#include "ProjectController.h"
#include "TestMedia.h"
#include "ai/ImageTags.h"
#include "core/Edits.h"
#include "core/MediaSearch.h"
#include "core/ProjectFile.h"

#include <QSignalSpy>
#include <QTest>
#include <QUrl>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>

using namespace movix;

namespace {

std::string modelPath()
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "clip-vit-b32-vision" / "model.onnx").string();
}

std::string astronaut()
{
    return (std::filesystem::path(MOVIX_TEST_MODELS_DIR) / "faces" / "astronaut.png").string();
}

bool available()
{
    return std::filesystem::exists(modelPath()) && std::filesystem::exists(astronaut());
}

bool has(const std::vector<ai::ContentTag>& tags, const char* name)
{
    return std::any_of(tags.begin(), tags.end(), [&](const ai::ContentTag& t) { return t.name == QString::fromUtf8(name); });
}

} // namespace

TEST_CASE("Etiquetas de contenido: los datos y las etiquetas guardadas en el proyecto", "[core][etiquetas]")
{
    CHECK(ai::contentTagNames().size() >= 200);
    // Sin un vector del tamaño correcto no hay etiquetas.
    CHECK(ai::contentTagsOf({1.0f, 0.0f}).empty());

    auto p = core::Project::createDefault();
    core::MediaItem item;
    item.path = "C:/no/existe/foto.png";
    item.name = "foto.png";
    item.hasVideo = true;
    item.isStill = true;
    item.width = 512;
    item.height = 512;
    const core::Id id = core::edit::addMedia(p, item);
    REQUIRE(core::edit::setMediaContentTags(p, id, {"astronauta", "espacio", "astronauta", "#luna"}));
    CHECK(p.findMedia(id)->contentTags == std::vector<std::string>{"astronauta", "espacio", "luna"});
    CHECK_FALSE(core::edit::setMediaContentTags(p, id, {"astronauta", "espacio", "luna"}));
    CHECK_FALSE(core::edit::setMediaContentTags(p, 9999, {"x"}));

    // Salen como etiquetas automáticas y se buscan como tales.
    const auto automatic = core::automaticTags(*p.findMedia(id), 0);
    CHECK(std::find(automatic.begin(), automatic.end(), "espacio") != automatic.end());
    CHECK(core::matchesSearch(*p.findMedia(id), 0, "#espacio"));
    CHECK(core::matchesSearch(*p.findMedia(id), 0, "astronauta imagen"));
    CHECK_FALSE(core::matchesSearch(*p.findMedia(id), 0, "playa"));

    const auto loaded = core::deserializeProject(core::serializeProject(p, "C:/no/existe.mxproj"), "C:/no/existe.mxproj");
    REQUIRE(loaded.project);
    CHECK(loaded.project->media[0].contentTags == p.findMedia(id)->contentTags);

    // Un medio sin etiquetas de contenido no escribe nada.
    core::edit::setMediaContentTags(p, id, {});
    CHECK(p.findMedia(id)->contentTags.empty());
}

TEST_CASE("Etiquetas de contenido: CLIP reconoce una foto y un video", "[ai][etiquetas]")
{
    if (!available())
        SKIP("Falta el modelo CLIP de prueba");
    std::vector<ai::ContentTag> tags;
    std::string error;
    REQUIRE(ai::tagMedia(modelPath(), astronaut(), tags, &error));
    INFO(error);
    REQUIRE_FALSE(tags.empty());
    CHECK(has(tags, "astronauta"));
    CHECK(tags.front().probability > 0.3f);
    CHECK(tags.size() <= 5);
    for (size_t i = 1; i < tags.size(); ++i)
        CHECK(tags[i - 1].probability >= tags[i].probability);

    // Un video: se promedian fotogramas repartidos y no falla (el contenido es sintético).
    REQUIRE(ai::tagMedia(modelPath(), test::mediaPath("subject_ball.mp4"), tags, &error));
    CHECK(tags.size() <= 5);

    // Cancelar.
    CHECK_FALSE(ai::tagMedia(modelPath(), astronaut(), tags, &error, [] { return true; }));
    // Un archivo que no existe informa del error.
    CHECK_FALSE(ai::tagMedia(modelPath(), "C:/no/existe/nada.mp4", tags, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("Aplicación: etiquetar los medios por su contenido con el proceso de IA", "[ai][app][etiquetas]")
{
    if (!available())
        SKIP("Falta el modelo CLIP de prueba");
    qputenv("MOVIX_MODELS_DIR", MOVIX_TEST_MODELS_DIR);
    ProjectController project;
    AiController ai;
    ai.setProject(&project);
    QSignalSpy errors(&ai, &AiController::errorOccurred);
    QSignalSpy notices(&ai, &AiController::notice);

    project.newProject();
    project.importFiles({QUrl::fromLocalFile(QString::fromStdString(astronaut()))});
    REQUIRE(QTest::qWaitFor([&] { return project.importing() == 0 && !project.project().media.empty(); }, 15000));

    ai.tagByContent(); // sin selección: los medios que aún no tienen etiquetas de contenido
    REQUIRE(QTest::qWaitFor([&] { return !ai.busy(); }, 120000));
    INFO((errors.isEmpty() ? QString() : errors.last().at(0).toString()).toStdString());
    REQUIRE(errors.isEmpty());
    const auto& tags = project.project().media[0].contentTags;
    CHECK(std::find(tags.begin(), tags.end(), "astronauta") != tags.end());
    CHECK(project.mediaTags().contains(QStringLiteral("astronauta")));

    // Una segunda vez no hay nada nuevo que etiquetar.
    notices.clear();
    ai.tagByContent();
    CHECK_FALSE(ai.busy());
    CHECK_FALSE(notices.isEmpty());

    // Deshacer quita las etiquetas.
    project.undo();
    CHECK(project.project().media[0].contentTags.empty());
}
