#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

import std;
import glm;
import airship.demo;
import airship.gfx;

using namespace airship;

namespace {

// The files the build puts next to the game.
demo::Resources resources() {
  return demo::load_resources(AIRSHIP_ASSET_DIRECTORY);
}

// What gfx::Model checks before it copies anything to the GPU, checked here
// without one: every part names a mesh the model has, and every mesh a texture
// it has.
bool refers_only_to_what_it_has(const gfx::ModelSource &model) {
  const bool parts = std::ranges::all_of(model.parts, [&](const gfx::ModelSource::Part &part) {
    return part.mesh < model.meshes.size();
  });
  const bool meshes = std::ranges::all_of(model.meshes, [&](const gfx::ModelSource::Mesh &mesh) {
    return !mesh.texture || *mesh.texture < model.textures.size();
  });
  return parts && meshes;
}

} // namespace

TEST_CASE("Every scene has a name that can be typed and found", "[demo]") {
  REQUIRE_FALSE(demo::scenes().empty());

  std::set<std::string_view> names;
  for (const demo::Entry &entry : demo::scenes()) {
    CAPTURE(entry.name);
    // Lower-case words joined by hyphens: nothing a shell needs quoted.
    CHECK_FALSE(entry.name.empty());
    CHECK(std::ranges::all_of(entry.name, [](char letter) {
      return (letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '-';
    }));
    CHECK_FALSE(entry.title.empty());
    CHECK_FALSE(entry.about.empty());
    CHECK(names.insert(entry.name).second);
    CHECK(demo::find_scene(entry.name) == &entry);
  }

  CHECK(demo::find_scene("no-such-scene") == nullptr);
  CHECK(demo::find_scene("") == nullptr);
}

TEST_CASE("Every scene can be built from the game's files", "[demo]") {
  const demo::Resources files = resources();

  for (const demo::Entry &entry : demo::scenes()) {
    CAPTURE(entry.name);
    const demo::Setup setup = entry.build(files);

    for (const gfx::SceneSource::Item &item : setup.content.items) {
      CHECK(refers_only_to_what_it_has(item.model));
      CHECK_FALSE(item.model.parts.empty());
    }
    // A camera cannot look at the point it is standing on, and a sun must be
    // somewhere.
    CHECK(glm::distance(setup.camera_position, setup.camera_target) > 0.1F);
    CHECK(glm::length(setup.sun.towards) > 0.0F);
  }
}

TEST_CASE("The renderer's stages come first in the list, oldest first", "[demo]") {
  const std::array<std::string_view, 9> stages{"clear-colour", "triangle", "square",
                                               "camera",       "depth",    "texture",
                                               "model",        "sunlight", "bright-light"};
  const std::span<const demo::Entry> scenes = demo::scenes();
  REQUIRE(scenes.size() >= stages.size());
  for (std::size_t i = 0; i < stages.size(); ++i) {
    CAPTURE(i);
    CHECK(scenes[i].name == stages[i]);
    // Its number is in its title, so the menu shows the order.
    CHECK(scenes[i].title.starts_with(std::format("{}. ", i + 1)));
  }
}

TEST_CASE("Each stage has what the one before it had and one thing more", "[demo]") {
  const demo::Resources files = resources();
  const auto build = [&](std::string_view name) {
    const demo::Entry *const entry = demo::find_scene(name);
    REQUIRE(entry != nullptr);
    return entry->build(files);
  };
  const auto has_texture = [](const gfx::SceneSource::Item &item) {
    return item.model.meshes.front().texture.has_value();
  };
  const glm::vec3 side{1.2F, 0.9F, 2.0F};

  SECTION("nothing is drawn at first") {
    CHECK(build("clear-colour").content.items.empty());
  }
  SECTION("then one triangle, seen from straight in front") {
    const demo::Setup setup = build("triangle");
    REQUIRE(setup.content.items.size() == 1);
    const gfx::ModelSource::Mesh &mesh = setup.content.items[0].model.meshes.front();
    CHECK(mesh.vertices.size() == 3);
    CHECK(mesh.indices.size() == 3);
    CHECK(std::ranges::all_of(mesh.indices, [](std::uint32_t index) { return index < 3; }));
    CHECK(setup.camera_position.x == 0.0F);
    CHECK(setup.camera_position.y == 0.0F);
  }
  SECTION("then a square of four corners and two triangles") {
    const demo::Setup setup = build("square");
    REQUIRE(setup.content.items.size() == 1);
    const gfx::ModelSource::Mesh &mesh = setup.content.items[0].model.meshes.front();
    CHECK(mesh.vertices.size() == 4);
    CHECK(mesh.indices.size() == 6);
    CHECK(setup.camera_position == build("triangle").camera_position);
  }
  SECTION("then the camera moves to one side") {
    const demo::Setup setup = build("camera");
    CHECK(setup.content.items.size() == 1);
    CHECK(setup.camera_position == side);
  }
  SECTION("then a second square, with no picture on it") {
    const demo::Setup setup = build("depth");
    REQUIRE(setup.content.items.size() == 2);
    CHECK_FALSE(has_texture(setup.content.items[1]));
    CHECK(setup.camera_position == side);
  }
  SECTION("then a picture on the second square") {
    const demo::Setup setup = build("texture");
    REQUIRE(setup.content.items.size() == 2);
    CHECK_FALSE(has_texture(setup.content.items[0]));
    CHECK(has_texture(setup.content.items[1]));
  }
  SECTION("then a model") {
    const demo::Setup setup = build("model");
    REQUIRE(setup.content.items.size() == 3);
    CHECK(setup.content.items[2].model.parts.size() > 3);
  }
  SECTION("then light brighter than a screen's white, and a curve to bring it into range") {
    for (const std::string_view name : {"clear-colour", "triangle", "square", "camera", "depth",
                                        "texture", "model", "sunlight"}) {
      CAPTURE(name);
      // The picture goes to the screen as it is.
      const gfx::Display display = build(name).display;
      CHECK(display.exposure_stops == 0.0F);
      CHECK(display.tone_map == gfx::ToneMap::Clamp);
    }
    const demo::Setup before = build("sunlight");
    const demo::Setup setup = build("bright-light");
    CHECK(setup.content.items.size() == before.content.items.size());
    CHECK(setup.camera_position == before.camera_position);
    // A surface facing the sun is lit several times brighter than white.
    CHECK(setup.sun.colour.g > 4.0F);
    CHECK(setup.sky.blue > 1.0F);
    CHECK(setup.display.tone_map != gfx::ToneMap::Clamp);
  }
  SECTION("and only the last two have a sun") {
    for (const std::string_view name :
         {"clear-colour", "triangle", "square", "camera", "depth", "texture", "model"}) {
      CAPTURE(name);
      const gfx::Sun sun = build(name).sun;
      // Every surface gets the same light: its own colour is what is seen.
      CHECK(sun.colour == glm::vec3{0.0F});
      CHECK(sun.ambient == glm::vec3{1.0F});
    }
    const demo::Setup last = build("sunlight");
    CHECK(last.sun.colour == gfx::Sun{}.colour);
    CHECK(last.sun.ambient == gfx::Sun{}.ambient);
    CHECK(last.content.items.size() == build("model").content.items.size());
  }
}

TEST_CASE("The scene the game starts in is the one the smoke test looks at", "[demo]") {
  const demo::Resources files = resources();
  const demo::Entry &first = demo::starting_scene();
  CHECK(first.name == "sunlight");
  CHECK(demo::find_scene("sunlight") == &first);

  const demo::Setup setup = first.build(files);
  // Two squares and the airship, in that order: tools/render-smoke.sh checks
  // points on each, from this camera.
  REQUIRE(setup.content.items.size() == 3);
  CHECK(setup.content.items[0].model.meshes.front().vertices.size() == 4);
  CHECK_FALSE(setup.content.items[0].model.meshes.front().texture.has_value());
  CHECK(setup.content.items[1].model.meshes.front().texture == std::size_t{0});
  CHECK(setup.content.items[2].model.parts.size() > 3);
  CHECK(setup.camera_position == glm::vec3{1.2F, 0.9F, 2.0F});
  CHECK(setup.camera_target == glm::vec3{0.0F, 0.0F, 0.0F});
}

TEST_CASE("Each airship scene shows one airship alone, standing on the origin", "[demo]") {
  const demo::Resources files = resources();
  const std::string_view name = GENERATE("airship", "detailed-airship");
  CAPTURE(name);
  const demo::Entry *const entry = demo::find_scene(name);
  REQUIRE(entry != nullptr);

  const demo::Setup setup = entry->build(files);
  REQUIRE(setup.content.items.size() == 1);
  CHECK(setup.content.items[0].placement == glm::mat4{1.0F});
  // Seen from ahead of it (north is -Z) and from its left (-X), and above.
  CHECK(setup.camera_position.z < 0.0F);
  CHECK(setup.camera_position.x < 0.0F);
  CHECK(setup.camera_position.y > setup.camera_target.y);
}

TEST_CASE("The detailed airship scene is made of many more parts", "[demo]") {
  const demo::Resources files = resources();
  const auto parts = [&](std::string_view name) {
    const demo::Entry *const entry = demo::find_scene(name);
    REQUIRE(entry != nullptr);
    return entry->build(files).content.items.front().model.parts.size();
  };
  // A part of the model with several materials is a draw for each.
  CHECK(parts("detailed-airship") > 2 * parts("airship"));
}
