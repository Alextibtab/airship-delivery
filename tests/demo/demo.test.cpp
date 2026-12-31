#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

import std;
import glm;
import airship.assets;
import airship.demo;
import airship.gfx;
import airship.sim;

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
    return (!mesh.texture || *mesh.texture < model.textures.size()) &&
           (!mesh.metal_rough_texture || *mesh.metal_rough_texture < model.textures.size()) &&
           (!mesh.normal_texture || *mesh.normal_texture < model.textures.size());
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
    // And its view must be an angle a picture can be made with.
    CHECK(setup.camera_view > glm::radians(1.0F));
    CHECK(setup.camera_view < glm::radians(170.0F));
    CHECK(glm::length(setup.sun.towards) > 0.0F);
    // Waves are for a sea, a sea can be made from them, and every train of
    // it can be drawn.
    if (setup.waves) {
      CHECK(setup.sun.sea.has_value());
      CHECK(sim::make_waves(*setup.waves).size() <= gfx::most_sea_waves);
    }
  }
}

TEST_CASE("The sea scenes have waves, driven the way their ripples drift", "[demo][waves]") {
  const demo::Resources files = resources();
  for (const std::string_view name : {"sea", "island", "all-together"}) {
    CAPTURE(name);
    const demo::Entry *entry = demo::find_scene(name);
    REQUIRE(entry != nullptr);
    const demo::Setup setup = entry->build(files);
    if (!setup.waves || !setup.sun.sea) {
      FAIL_CHECK("no sea, or a sea with no waves");
      continue;
    }
    CHECK(setup.waves->towards == setup.sun.sea->ripple_towards);
    CHECK(setup.waves->steepness > 0.0F);
  }
}

TEST_CASE("A scene's boxes are each a thing of the scene, drawn where the box starts",
          "[demo][afloat]") {
  const demo::Resources files = resources();
  std::size_t with_boxes = 0;
  for (const demo::Entry &entry : demo::scenes()) {
    const demo::Setup setup = entry.build(files);
    CAPTURE(entry.name);
    if (setup.floats.empty()) {
      continue;
    }
    ++with_boxes;
    // Boxes are for a sea.
    if (!setup.sun.sea) {
      FAIL_CHECK("boxes and no sea");
      continue;
    }
    const float level = setup.sun.sea->level;
    std::set<std::size_t> items;
    for (const demo::Floating &floating : setup.floats) {
      REQUIRE(floating.item < setup.content.items.size());
      // No two boxes are drawn as the same thing.
      CHECK(items.insert(floating.item).second);
      const gfx::SceneSource::Item &item = setup.content.items[floating.item];
      // One cube, a metre across about its own middle, not moved within
      // its model: the placement is all that sizes and places it.
      REQUIRE(item.model.meshes.size() == 1);
      REQUIRE(item.model.parts.size() == 1);
      CHECK(item.model.parts[0].transform == glm::mat4{1.0F});
      glm::vec3 least{1e9F};
      glm::vec3 most{-1e9F};
      for (const gfx::Vertex &corner : item.model.meshes[0].vertices) {
        const glm::vec3 at{corner.position[0], corner.position[1], corner.position[2]};
        least = glm::min(least, at);
        most = glm::max(most, at);
      }
      CHECK(least == glm::vec3{-0.5F});
      CHECK(most == glm::vec3{0.5F});
      CHECK(item.placement == demo::placement_of(floating.box));
      // It starts over the water, to fall in or be set down, and is let
      // go again in a time worth watching.
      CHECK(floating.box.at.y > level);
      CHECK(floating.again_every >= 10.0F);
      CHECK(floating.again_every <= 120.0F);
      // And it is a box the simulation will move.
      sim::Box moved = floating.box;
      sim::move(moved, {}, level, 0.0, 1.0F / 60.0F);
      CHECK(moved.at != floating.box.at);
    }
  }
  // The sea scene has them, and so the scenes made from it.
  CHECK(with_boxes >= 1);
  const demo::Entry *sea = demo::find_scene("sea");
  REQUIRE(sea != nullptr);
  CHECK(sea->build(files).floats.size() == 4);
}

TEST_CASE("The game's waves are handed to a frame with their place in their cycle",
          "[demo][waves]") {
  const std::vector<sim::Wave> waves = sim::make_waves({.seed = 5, .count = 6});
  const glm::vec2 around{1'200.0F, -340.0F};
  const double seconds = 75.0;
  const std::vector<gfx::SeaWave> drawn = demo::waves_drawn(waves, around, seconds);
  REQUIRE(drawn.size() == waves.size());
  for (std::size_t train = 0; train < waves.size(); ++train) {
    CAPTURE(train);
    CHECK(drawn[train].towards == waves[train].towards);
    CHECK(drawn[train].length == waves[train].length);
    CHECK(drawn[train].rise == waves[train].rise);
    CHECK(drawn[train].angle ==
          static_cast<float>(sim::place_in_cycle(waves[train], around, seconds)));
  }
  // A moment later every train has moved on, the longest the least. An
  // angle falls as time goes on, and comes round from nothing to a whole
  // turn.
  const std::vector<gfx::SeaWave> later = demo::waves_drawn(waves, around, seconds + 0.1);
  const auto moved = [&](std::size_t train) {
    const float turn = 2.0F * std::numbers::pi_v<float>;
    return std::fmod(drawn[train].angle - later[train].angle + turn, turn);
  };
  for (std::size_t train = 0; train < waves.size(); ++train) {
    CAPTURE(train);
    CHECK(moved(train) > 0.01F);
    CHECK(moved(train) < 1.0F);
  }
  CHECK(moved(0) < moved(waves.size() - 1));
  // No more than a frame has room for, and the first ones given: those are
  // the longest.
  std::vector<sim::Wave> many(gfx::most_sea_waves + 4);
  for (std::size_t train = 0; train < many.size(); ++train) {
    many[train].length = 100.0F - static_cast<float>(train);
  }
  const std::vector<gfx::SeaWave> kept = demo::waves_drawn(many, around, seconds);
  REQUIRE(kept.size() == gfx::most_sea_waves);
  CHECK(kept.front().length == many.front().length);
  CHECK(kept.back().length == many[gfx::most_sea_waves - 1].length);
  CHECK(demo::waves_drawn({}, around, seconds).empty());
}

TEST_CASE("The renderer's stages come first in the list, oldest first", "[demo]") {
  const std::array<std::string_view, 12> stages{
      "clear-colour", "triangle",     "square",    "camera",           "depth",  "texture", "model",
      "sunlight",     "bright-light", "materials", "surface-pictures", "shadows"};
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
    // Its corners are pure red, green and blue, which the shader that sets
    // its colours moving relies on to know where on the triangle a pixel is.
    CHECK(mesh.look == gfx::Look::Rings);
    std::array<float, 3> sum{};
    for (const gfx::Vertex &corner : mesh.vertices) {
      CHECK(std::ranges::count(corner.colour, 1.0F) == 1);
      CHECK(std::ranges::count(corner.colour, 0.0F) == 2);
      std::ranges::transform(sum, corner.colour, sum.begin(), std::plus{});
    }
    CHECK(sum == std::array{1.0F, 1.0F, 1.0F});
    CHECK(setup.camera_position.x == 0.0F);
    CHECK(setup.camera_position.y == 0.0F);
  }
  SECTION("then a square of four corners and two triangles") {
    const demo::Setup setup = build("square");
    REQUIRE(setup.content.items.size() == 1);
    const gfx::ModelSource::Mesh &mesh = setup.content.items[0].model.meshes.front();
    CHECK(mesh.vertices.size() == 4);
    CHECK(mesh.indices.size() == 6);
    CHECK(mesh.look == gfx::Look::Plasma);
    CHECK(setup.camera_position == build("triangle").camera_position);
  }
  SECTION("and from there on everything is drawn by the shader that lights it") {
    for (const demo::Entry &entry : demo::scenes()) {
      if (entry.name == "triangle" || entry.name == "square") {
        continue;
      }
      CAPTURE(entry.name);
      for (const gfx::SceneSource::Item &item : entry.build(files).content.items) {
        CHECK(std::ranges::all_of(item.model.meshes, [](const gfx::ModelSource::Mesh &mesh) {
          return mesh.look == gfx::Look::Lit;
        }));
      }
    }
  }
  SECTION("then the camera moves to one side") {
    const demo::Setup setup = build("camera");
    CHECK(setup.content.items.size() == 1);
    CHECK(setup.camera_position == side);
  }
  SECTION("then a second square, with no picture on it, and three cubes") {
    const demo::Setup setup = build("depth");
    REQUIRE(setup.content.items.size() == 5);
    CHECK_FALSE(has_texture(setup.content.items[1]));
    CHECK(setup.camera_position == side);
    // The cubes are this stage's alone: the next has the two squares again.
    CHECK(build("texture").content.items.size() == 2);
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
  SECTION("then balls that differ only in what they are made of") {
    const demo::Setup setup = build("materials");
    REQUIRE(setup.content.items.size() == 1);
    const gfx::ModelSource &balls = setup.content.items[0].model;
    // With surroundings that differ by height, for the balls to reflect:
    // bluest overhead, brightest at the horizon, darkest below.
    const gfx::Surroundings &round = setup.sun.surroundings;
    CHECK(round != gfx::Surroundings::even(round.horizon));
    CHECK(round.overhead.z > 2.0F * round.overhead.x);
    CHECK(round.horizon.y > round.overhead.y);
    CHECK(round.horizon.y > round.below.y);
    CHECK(round.below.x > round.below.z);
    // Six rows of eleven.
    REQUIRE(balls.meshes.size() == 66);
    REQUIRE(balls.parts.size() == 66);
    const auto close = [](float a, float b) { return std::abs(a - b) < 1e-5F; };
    for (std::size_t i = 0; i < balls.meshes.size(); ++i) {
      CAPTURE(i);
      const std::size_t row = i / 11;
      const float along = static_cast<float>(i % 11) / 10.0F;
      const gfx::ModelSource::Mesh &mesh = balls.meshes[i];
      // A row is one colour, and each ball is a tenth further along it: the
      // first five rows from polished to chalky, two not metal and three
      // metal, and the last from not metal to metal.
      CHECK(mesh.colour == balls.meshes[row * 11].colour);
      if (row < 5) {
        CHECK(mesh.metallic == (row < 2 ? 0.0F : 1.0F));
        CHECK(close(mesh.roughness, along));
      } else {
        CHECK(close(mesh.metallic, along));
        CHECK(mesh.roughness == balls.meshes[row * 11].roughness);
      }
      // Each is in a place of its own, a ball's width or more from the rest.
      REQUIRE(balls.parts[i].mesh == i);
      const glm::vec3 place{balls.parts[i].transform[3]};
      for (std::size_t other = 0; other < i; ++other) {
        CHECK(glm::distance(place, glm::vec3{balls.parts[other].transform[3]}) >= 1.0F);
      }
    }
    // A highlight is brighter than white, so the scene asks for a curve.
    CHECK(setup.display.tone_map != gfx::ToneMap::Clamp);
    // Seen through a long lens, where every other stage has an ordinary view.
    CHECK(setup.camera_view < build("sunlight").camera_view);
    CHECK(build("sunlight").camera_view == glm::radians(60.0F));
  }
  SECTION("and each ball is round, with its outside out") {
    const gfx::ModelSource::Mesh ball = build("materials").content.items[0].model.meshes[0];
    const auto at = [&](std::uint32_t index) {
      const auto &position = ball.vertices.at(index).position;
      return glm::vec3{position[0], position[1], position[2]};
    };
    for (const gfx::Vertex &vertex : ball.vertices) {
      const glm::vec3 position{vertex.position[0], vertex.position[1], vertex.position[2]};
      const glm::vec3 normal{vertex.normal[0], vertex.normal[1], vertex.normal[2]};
      // Half a metre from the middle, facing straight away from it.
      CHECK(std::abs(glm::length(position) - 0.5F) < 1e-5F);
      CHECK(glm::distance(normal, 2.0F * position) < 1e-5F);
    }
    REQUIRE(ball.indices.size() % 3 == 0);
    std::size_t with_area = 0;
    for (std::size_t i = 0; i < ball.indices.size(); i += 3) {
      const glm::vec3 a = at(ball.indices[i]);
      const glm::vec3 b = at(ball.indices[i + 1]);
      const glm::vec3 c = at(ball.indices[i + 2]);
      const glm::vec3 facing = glm::cross(b - a, c - a);
      if (glm::length(facing) < 1e-9F) {
        continue;
      }
      ++with_area;
      // Anticlockwise from outside: the way it faces is away from the middle.
      CHECK(glm::dot(facing, a + b + c) > 0.0F);
    }
    // Two triangles to a piece, less the ones with no area at the two ends.
    CHECK(with_area == 2 * 48 * 24 - 2 * 48);
  }
  SECTION("and has a picture's place at each corner, and which way the picture runs there") {
    const gfx::ModelSource::Mesh ball = build("materials").content.items[0].model.meshes[0];
    const auto position = [&](std::uint32_t index) {
      const auto &at = ball.vertices.at(index).position;
      return glm::vec3{at[0], at[1], at[2]};
    };
    const auto place = [&](std::uint32_t index) {
      const auto &uv = ball.vertices.at(index).uv;
      return glm::vec2{uv[0], uv[1]};
    };
    glm::vec2 least{1.0F};
    glm::vec2 most{0.0F};
    for (const gfx::Vertex &vertex : ball.vertices) {
      const glm::vec3 normal{vertex.normal[0], vertex.normal[1], vertex.normal[2]};
      const glm::vec3 tangent{vertex.tangent[0], vertex.tangent[1], vertex.tangent[2]};
      // One unit long, and lying in the surface.
      CHECK(std::abs(glm::length(tangent) - 1.0F) < 1e-5F);
      CHECK(std::abs(glm::dot(tangent, normal)) < 1e-5F);
      // Not mirrored anywhere.
      CHECK(vertex.tangent[3] == 1.0F);
      least = glm::min(least, glm::vec2{vertex.uv[0], vertex.uv[1]});
      most = glm::max(most, glm::vec2{vertex.uv[0], vertex.uv[1]});
    }
    // The whole picture, once.
    CHECK(least == glm::vec2{0.0F});
    CHECK(most == glm::vec2{1.0F});

    std::size_t checked = 0;
    for (std::size_t i = 0; i < ball.indices.size(); i += 3) {
      const std::array corners{ball.indices[i], ball.indices[i + 1], ball.indices[i + 2]};
      const glm::vec3 edge_1 = position(corners[1]) - position(corners[0]);
      const glm::vec3 edge_2 = position(corners[2]) - position(corners[0]);
      const glm::vec3 faces = glm::cross(edge_1, edge_2);
      if (glm::length(faces) < 1e-9F) {
        continue;
      }
      // Which way the picture's left-to-right and its top-to-bottom run
      // across this triangle, from where its corners are on the ball and
      // where they are on the picture: the two directions that, taken as
      // far as the corners' places on the picture differ, give its edges.
      const glm::vec2 across_1 = place(corners[1]) - place(corners[0]);
      const glm::vec2 across_2 = place(corners[2]) - place(corners[0]);
      const float scale = 1.0F / (across_1.x * across_2.y - across_2.x * across_1.y);
      const glm::vec3 rightwards =
          glm::normalize(scale * (edge_1 * across_2.y - edge_2 * across_1.y));
      const glm::vec3 downwards =
          glm::normalize(scale * (edge_2 * across_1.x - edge_1 * across_2.x));
      // Seen from outside, the picture is the right way round: its
      // left-to-right, then its bottom-to-top, then out of the ball, turn
      // the way x, y and z do.
      CHECK(glm::dot(glm::cross(rightwards, -downwards), faces) > 0.0F);
      for (const std::uint32_t corner : corners) {
        const gfx::Vertex &vertex = ball.vertices.at(corner);
        const glm::vec3 normal{vertex.normal[0], vertex.normal[1], vertex.normal[2]};
        const glm::vec3 tangent{vertex.tangent[0], vertex.tangent[1], vertex.tangent[2]};
        // The tangent is the picture's left-to-right, to within the turn
        // from one corner to the next (a forty-eighth of the way round).
        CHECK(glm::dot(tangent, rightwards) > 0.98F);
        // And the other direction a picture of bumps is laid by, which the
        // shader makes from the normal and the tangent, is up the picture.
        CHECK(glm::dot(vertex.tangent[3] * glm::cross(normal, tangent), -downwards) > 0.98F);
      }
      ++checked;
    }
    CHECK(checked == 2 * 48 * 24 - 2 * 48);
  }
  SECTION("and only the stages from the eighth on have a sun") {
    for (const std::string_view name :
         {"clear-colour", "triangle", "square", "camera", "depth", "texture", "model"}) {
      CAPTURE(name);
      const gfx::Sun sun = build(name).sun;
      // Every surface gets the same light: its own colour is what is seen.
      CHECK(sun.colour == glm::vec3{0.0F});
      CHECK(sun.surroundings == gfx::Surroundings::even(glm::vec3{1.0F}));
    }
    const demo::Setup last = build("sunlight");
    CHECK(last.sun.colour == gfx::Sun{}.colour);
    CHECK(last.sun.surroundings == gfx::Sun{}.surroundings);
    CHECK(last.content.items.size() == build("model").content.items.size());
  }
}

TEST_CASE("The surface pictures stage shows each made-up surface plain and with its pictures",
          "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("surface-pictures")->build(files);
  const std::array<demo::Surface, demo::surface_count> surfaces = demo::make_surfaces();

  REQUIRE(setup.content.items.size() == 1);
  const gfx::ModelSource &balls = setup.content.items[0].model;
  REQUIRE(balls.meshes.size() == 2 * surfaces.size());
  REQUIRE(balls.parts.size() == 2 * surfaces.size());
  REQUIRE(balls.textures.size() == 3 * surfaces.size());
  CHECK(refers_only_to_what_it_has(balls));

  const auto shows = [](const gfx::TextureSource &texture, const assets::Image &picture,
                        gfx::ColourSpace as) {
    return texture.colour_space == as && std::cmp_equal(texture.extent.width, picture.size.width) &&
           std::cmp_equal(texture.extent.height, picture.size.height) &&
           std::ranges::equal(texture.pixels, picture.pixels);
  };
  const auto place_of = [&](std::size_t part) { return glm::vec3{balls.parts[part].transform[3]}; };
  const auto size_of = [&](std::size_t part) { return balls.parts[part].transform[0][0]; };

  for (std::size_t i = 0; i < surfaces.size(); ++i) {
    const demo::Surface &surface = surfaces[i];
    CAPTURE(surface.name);
    REQUIRE(balls.parts[2 * i].mesh == 2 * i);
    REQUIRE(balls.parts[2 * i + 1].mesh == 2 * i + 1);
    const gfx::ModelSource::Mesh &plain = balls.meshes[2 * i];
    const gfx::ModelSource::Mesh &pictured = balls.meshes[2 * i + 1];

    // One has no pictures, and is all over what the surface is on average.
    CHECK(plain.texture == std::nullopt);
    CHECK(plain.metal_rough_texture == std::nullopt);
    CHECK(plain.normal_texture == std::nullopt);
    CHECK(plain.colour == glm::vec4{surface.colour, 1.0F});
    CHECK(plain.metallic == surface.metallic);
    CHECK(plain.roughness == surface.roughness);

    // The other has all three of the surface's pictures, each marked as
    // what it holds: colours, and two of plain numbers.
    REQUIRE(pictured.texture);
    REQUIRE(pictured.metal_rough_texture);
    REQUIRE(pictured.normal_texture);
    // (Looked up with at() and a number past the end if missing, though
    // REQUIRE has made sure of them: clang-tidy cannot see that it has.)
    const std::size_t none = balls.textures.size();
    CHECK(shows(balls.textures.at(pictured.texture.value_or(none)), surface.colours,
                gfx::ColourSpace::Srgb));
    CHECK(shows(balls.textures.at(pictured.metal_rough_texture.value_or(none)), surface.numbers,
                gfx::ColourSpace::Linear));
    CHECK(shows(balls.textures.at(pictured.normal_texture.value_or(none)), surface.bumps,
                gfx::ColourSpace::Linear));
    // Nothing of its own is laid over them: the pictures are multiplied
    // with these, and the bumps are as deep as their picture says.
    CHECK(pictured.colour == glm::vec4{1.0F});
    CHECK(pictured.metallic == 1.0F);
    CHECK(pictured.roughness == 1.0F);
    CHECK(pictured.normal_scale == 1.0F);
    CHECK(plain.emissive == glm::vec3{0.0F});
    CHECK(pictured.emissive == glm::vec3{0.0F});

    // The two are one shape, and differ in nothing but their materials.
    CHECK(plain.indices == pictured.indices);
    REQUIRE(plain.vertices.size() == pictured.vertices.size());
    glm::vec2 most{0.0F};
    for (std::size_t corner = 0; corner < plain.vertices.size(); ++corner) {
      REQUIRE(plain.vertices[corner].position == pictured.vertices[corner].position);
      REQUIRE(plain.vertices[corner].normal == pictured.vertices[corner].normal);
      const gfx::Vertex &vertex = pictured.vertices[corner];
      // A picture of bumps needs a tangent at every corner.
      REQUIRE(glm::length(glm::vec3{vertex.tangent[0], vertex.tangent[1], vertex.tangent[2]}) >
              0.99F);
      most = glm::max(most, glm::vec2{vertex.uv[0], vertex.uv[1]});
    }
    // The pictures go round the ball more than once, and twice as many
    // times round as down, which keeps them square at its middle.
    CHECK(most.y > 1.0F);
    CHECK(most.x == 2.0F * most.y);

    // Plain above, pictured straight below, the same size and clear of
    // each other, and each surface to the right of the one before.
    const glm::vec3 above = place_of(2 * i);
    const glm::vec3 below = place_of(2 * i + 1);
    CHECK(above.x == below.x);
    CHECK(above.z == below.z);
    CHECK(size_of(2 * i) == size_of(2 * i + 1));
    CHECK(above.y - below.y > size_of(2 * i));
    if (i > 0) {
      CHECK(above.x - place_of(2 * i - 2).x > size_of(2 * i));
    }
  }

  // Lit and looked at as the balls of the stage before are, so that the two
  // can be compared.
  const demo::Setup before = demo::find_scene("materials")->build(files);
  CHECK(setup.sun.towards == before.sun.towards);
  CHECK(setup.sun.colour == before.sun.colour);
  CHECK(setup.sun.surroundings == before.sun.surroundings);
  CHECK(setup.display.tone_map == before.display.tone_map);
  CHECK(setup.camera_position == before.camera_position);
  CHECK(setup.camera_target == before.camera_target);
  CHECK(setup.camera_view == before.camera_view);

  // Built again, it shows the same pictures: they are made once and kept.
  const demo::Setup again = demo::find_scene("surface-pictures")->build(files);
  CHECK(again.content.items[0].model.textures[0].pixels.data() == balls.textures[0].pixels.data());
}

TEST_CASE("The depth stage's cubes go round and through the squares", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("depth")->build(files);
  REQUIRE(setup.animate != nullptr);
  std::vector<glm::mat4> as_built;
  as_built.reserve(setup.content.items.size());
  for (const gfx::SceneSource::Item &item : setup.content.items) {
    as_built.push_back(item.placement);
  }
  REQUIRE(as_built.size() == 5);
  const auto after = [&](float seconds) {
    std::vector<glm::mat4> placements = as_built;
    setup.animate(seconds, placements);
    return placements;
  };
  const auto place_of = [](const glm::mat4 &placement) { return glm::vec3{placement[3]}; };

  // At no seconds everything is where the scene was built with it.
  CHECK(after(0.0F) == as_built);

  for (const float seconds : {0.5F, 3.0F, 47.0F, 600.0F}) {
    CAPTURE(seconds);
    const std::vector<glm::mat4> now = after(seconds);
    // The squares stand still.
    CHECK(now[0] == as_built[0]);
    CHECK(now[1] == as_built[1]);
    for (std::size_t cube = 2; cube < 5; ++cube) {
      CAPTURE(cube);
      CHECK(now[cube] != as_built[cube]);
      // Never far from the squares, which are at the origin, and never the
      // same place as another cube.
      CHECK(glm::length(place_of(now[cube])) < 1.0F);
      for (std::size_t other = 2; other < cube; ++other) {
        CHECK(glm::distance(place_of(now[cube]), place_of(now[other])) > 0.3F);
      }
      // Turned and moved but not squashed: each side stays 0.3 m.
      for (int side = 0; side < 3; ++side) {
        CHECK(std::abs(glm::length(glm::vec3{now[cube][side]}) - 0.3F) < 1e-5F);
      }
    }
  }
  // Each goes through the coloured square's plane (z = 0) on its way round:
  // in a lap, which takes a little over ten seconds, it is on both sides.
  float nearest = 0.0F;
  float furthest = 0.0F;
  for (int quarter = 0; quarter < 44; ++quarter) {
    const float seconds = 0.25F * static_cast<float>(quarter);
    const float z = place_of(after(seconds)[2]).z;
    nearest = std::max(nearest, z);
    furthest = std::min(furthest, z);
  }
  CHECK(nearest > 0.4F);
  CHECK(furthest < -0.4F);

  SECTION("a cube has six faces, each of its own colour, with its outside out") {
    const gfx::ModelSource::Mesh &cube = setup.content.items[2].model.meshes.at(0);
    REQUIRE(cube.vertices.size() == 24);
    REQUIRE(cube.indices.size() == 36);
    std::set<std::array<float, 3>> colours;
    for (std::size_t i = 0; i < cube.indices.size(); i += 3) {
      const auto corner = [&](std::size_t n) {
        const gfx::Vertex &vertex = cube.vertices.at(cube.indices[i + n]);
        return std::pair{glm::vec3{vertex.position[0], vertex.position[1], vertex.position[2]},
                         glm::vec3{vertex.normal[0], vertex.normal[1], vertex.normal[2]}};
      };
      const auto [a, normal] = corner(0);
      const glm::vec3 b = corner(1).first;
      const glm::vec3 c = corner(2).first;
      // Anticlockwise from outside, so the way the triangle faces is the way
      // its corners say, which is away from the middle.
      const glm::vec3 facing = glm::normalize(glm::cross(b - a, c - a));
      CHECK(glm::distance(facing, normal) < 1e-5F);
      CHECK(glm::dot(normal, a) > 0.0F);
      colours.insert(cube.vertices.at(cube.indices[i]).colour);
    }
    CHECK(colours.size() == 6);
    for (const gfx::Vertex &vertex : cube.vertices) {
      // Every corner is half a metre out along each axis.
      CHECK(std::abs(vertex.position[0]) == 0.5F);
      CHECK(std::abs(vertex.position[1]) == 0.5F);
      CHECK(std::abs(vertex.position[2]) == 0.5F);
    }
  }
  SECTION("the scene the smoke test looks at stands still") {
    CHECK(demo::starting_scene().build(files).animate == nullptr);
  }
}

TEST_CASE("The shadows stage has ground under everything, and things on it and over it", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("shadows")->build(files);
  // What stands still, the ball that hovers, and the airship.
  REQUIRE(setup.content.items.size() == 3);
  REQUIRE(setup.animate != nullptr);

  // How low and how high each part of an item reaches, and every corner it
  // has, in the world.
  struct Reach {
    float lowest = std::numeric_limits<float>::max();
    float highest = std::numeric_limits<float>::lowest();
  };
  std::vector<glm::vec3> corners;
  const auto reaches = [&](const gfx::SceneSource::Item &item, const glm::mat4 &placement) {
    std::vector<Reach> result;
    for (const gfx::ModelSource::Part &part : item.model.parts) {
      Reach &reach = result.emplace_back();
      for (const gfx::Vertex &vertex : item.model.meshes[part.mesh].vertices) {
        const glm::vec3 at{
            placement * part.transform *
            glm::vec4{vertex.position[0], vertex.position[1], vertex.position[2], 1.0F}};
        reach.lowest = std::min(reach.lowest, at.y);
        reach.highest = std::max(reach.highest, at.y);
        corners.push_back(at);
      }
    }
    return result;
  };

  const gfx::SceneSource::Item &still = setup.content.items[0];
  const std::vector<Reach> standing = reaches(still, still.placement);
  // The first part is the ground: flat, at no height, and wide.
  REQUIRE(standing.size() > 10);
  CHECK(standing.front().lowest == 0.0F);
  CHECK(standing.front().highest == 0.0F);
  const auto [west, east] = std::ranges::minmax(corners, {}, &glm::vec3::x);
  const auto [north, south] = std::ranges::minmax(corners, {}, &glm::vec3::z);
  // Everything else rests on the ground or on the top of another part: a
  // shadow that does not meet the foot of what casts it is then the
  // renderer's doing, and not a thing that was floating all along.
  for (std::size_t part = 1; part < standing.size(); ++part) {
    CAPTURE(part);
    const float foot = standing[part].lowest;
    const bool rests = std::ranges::any_of(standing, [&](const Reach &other) {
      return &other != &standing[part] && std::abs(other.highest - foot) < 1e-4F;
    });
    CHECK(rests);
    CHECK(standing[part].highest > foot);
  }
  // Some of it is a long way off: the last of the posts. (The ground's own
  // four corners come first, and reach further than anything.)
  CHECK(std::ranges::min(corners | std::views::drop(4), {}, &glm::vec3::z).z < -50.0F);

  // The other two are held well clear of the ground.
  for (const std::size_t held : {std::size_t{1}, std::size_t{2}}) {
    CAPTURE(held);
    const gfx::SceneSource::Item &item = setup.content.items[held];
    for (const Reach &reach : reaches(item, item.placement)) {
      CHECK(reach.lowest > 1.0F);
    }
  }

  // The sun is up, and every corner's shadow lands on the ground: slid along
  // the sun's rays to no height, it is still over the square.
  const glm::vec3 sun = glm::normalize(setup.sun.towards);
  REQUIRE(sun.y > 0.2F);
  // (The ground's own corners land where they are, on its edge.)
  CHECK(std::ranges::all_of(corners, [&](const glm::vec3 &corner) {
    const glm::vec3 lands = corner - sun * (corner.y / sun.y);
    return lands.x >= west.x && lands.x <= east.x && lands.z >= north.z && lands.z <= south.z;
  }));
  // The pole's shadow climbs on to the table: slid along the sun's rays down
  // to the tabletop's height, the pole's top is over the tabletop, well in
  // from its edges. The parts are in the order they are listed in: the
  // ground, the crate, the pole, the tabletop. Each box has 24 corners, four
  // to a side, and the ground four.
  const auto corners_of = [&](std::size_t box) {
    return std::span{corners}.subspan(4 + 24 * (box - 1), 24);
  };
  const std::span<const glm::vec3> pole = corners_of(2);
  const std::span<const glm::vec3> tabletop = corners_of(3);
  const float pole_top = std::ranges::max(pole, {}, &glm::vec3::y).y;
  const float table_top = std::ranges::max(tabletop, {}, &glm::vec3::y).y;
  CHECK(pole_top == standing[2].highest);
  CHECK(table_top == standing[3].highest);
  const auto [table_west, table_east] = std::ranges::minmax(tabletop, {}, &glm::vec3::x);
  const auto [table_north, table_south] = std::ranges::minmax(tabletop, {}, &glm::vec3::z);
  int tops = 0;
  for (const glm::vec3 &corner : pole) {
    if (corner.y < pole_top) {
      continue;
    }
    ++tops;
    const glm::vec3 lands = corner - sun * ((corner.y - table_top) / sun.y);
    CAPTURE(lands.x, lands.z);
    CHECK(lands.x > table_west.x + 0.3F);
    CHECK(lands.x < table_east.x - 0.3F);
    CHECK(lands.z > table_north.z + 0.3F);
    CHECK(lands.z < table_south.z - 0.3F);
  }
  CHECK(tops >= 4);

  // And the far side of the furthest shadow is well short of the edge.
  CHECK(std::ranges::count_if(corners, [&](const glm::vec3 &corner) {
          const glm::vec3 lands = corner - sun * (corner.y / sun.y);
          return std::abs(lands.x) > 70.0F || std::abs(lands.z) > 70.0F;
        }) == 4);
}

TEST_CASE("The shadows stage's ball goes round over the ground", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("shadows")->build(files);
  REQUIRE(setup.animate != nullptr);
  std::vector<glm::mat4> as_built;
  as_built.reserve(setup.content.items.size());
  for (const gfx::SceneSource::Item &item : setup.content.items) {
    as_built.push_back(item.placement);
  }
  REQUIRE(as_built.size() == 3);
  const auto after = [&](float seconds) {
    std::vector<glm::mat4> placements = as_built;
    setup.animate(seconds, placements);
    return placements;
  };
  const auto place_of = [](const glm::mat4 &placement) { return glm::vec3{placement[3]}; };

  // At no seconds everything is where the scene was built with it.
  CHECK(after(0.0F) == as_built);

  // Half way round it is as high as it was and somewhere else, and the point
  // it goes round is half way between the two.
  const glm::vec3 began = place_of(as_built[1]);
  const glm::vec3 opposite = place_of(after(6.0F)[1]);
  const glm::vec3 middle = 0.5F * (began + opposite);
  const float reach = 0.5F * glm::distance(began, opposite);
  CHECK(reach > 0.5F);
  for (const float seconds : {0.5F, 3.0F, 6.0F, 47.0F, 600.0F}) {
    CAPTURE(seconds);
    const std::vector<glm::mat4> now = after(seconds);
    // Nothing else moves.
    CHECK(now[0] == as_built[0]);
    CHECK(now[2] == as_built[2]);
    // It keeps its height and its distance from the middle, and its size.
    const glm::vec3 place = place_of(now[1]);
    CHECK(std::abs(place.y - began.y) < 1e-4F);
    CHECK(std::abs(glm::distance(place, middle) - reach) < 1e-3F);
    CHECK(glm::mat3{now[1]} == glm::mat3{as_built[1]});
  }
  // And it comes back to where it began once in twelve seconds.
  CHECK(glm::distance(place_of(after(12.0F)[1]), began) < 1e-3F);
  CHECK(glm::distance(place_of(after(3.0F)[1]), began) > reach);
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

TEST_CASE("A file's scene is seen from its camera, under its sun", "[demo]") {
  assets::Model model;
  // A camera three metres up and ten back, looking along its own -Z, which
  // a quarter turn about the upright axis has swung round to -X.
  model.cameras.push_back({
      .transform = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 3.0F, 10.0F}) *
                   glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F}),
      .vertical_fov = 0.7F,
      .near = 0.1F,
  });
  // A point light first, which is not a sun, and then a directional one
  // shining straight down, warm and at 1366 lux: two of the game's units.
  model.lights.push_back({.kind = assets::LightKind::Point, .intensity = 5000.0F});
  model.lights.push_back({
      .kind = assets::LightKind::Directional,
      .colour = {1.0F, 0.5F, 0.25F},
      .intensity = 1366.0F,
      .transform =
          glm::rotate(glm::mat4{1.0F}, -glm::half_pi<float>(), glm::vec3{1.0F, 0.0F, 0.0F}),
  });

  const demo::Setup setup = demo::file_scene(model);
  CHECK(glm::distance(setup.camera_position, glm::vec3{0.0F, 3.0F, 10.0F}) < 1e-5F);
  // Looking along -X: one metre ahead is one metre that way.
  CHECK(glm::distance(setup.camera_target, glm::vec3{-1.0F, 3.0F, 10.0F}) < 1e-5F);
  CHECK(setup.camera_view == 0.7F);
  // Shining down, so the sun is straight up.
  CHECK(glm::distance(setup.sun.towards, glm::vec3{0.0F, 1.0F, 0.0F}) < 1e-5F);
  CHECK(glm::distance(setup.sun.colour, glm::vec3{2.0F, 1.0F, 0.5F}) < 1e-5F);
  CHECK(setup.display.tone_map == gfx::ToneMap::Neutral);
}

TEST_CASE("A file with no camera or sun is seen as a model alone would be", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup alone = demo::find_scene("airship")->build(files);
  const demo::Setup from_file = demo::file_scene(files.airship);
  // The same sun and the same side of it, round a lower middle.
  CHECK(from_file.sun.towards == alone.sun.towards);
  CHECK(from_file.sun.colour == alone.sun.colour);
  CHECK(from_file.camera_target == glm::vec3{0.0F, 1.0F, 0.0F});
  CHECK(from_file.camera_position.z < 0.0F);
}

TEST_CASE("The scene from a file has the file's camera and sun", "[demo]") {
  const demo::Resources files = resources();
  REQUIRE(files.test_scene.cameras.size() == 1);
  REQUIRE(files.test_scene.lights.size() == 1);
  const demo::Entry *const entry = demo::find_scene("scene-from-a-file");
  REQUIRE(entry != nullptr);
  const demo::Setup setup = entry->build(files);
  // tools/blender/make-test-scene.py puts the camera at Blender's
  // (2, -13, 6), which is the game's (2, 6, 13), with a 45 degree view, and
  // the sun at strength 2.5 in a warm white.
  CHECK(glm::distance(setup.camera_position, glm::vec3{2.0F, 6.0F, 13.0F}) < 1e-4F);
  CHECK(std::abs(setup.camera_view - glm::radians(45.0F)) < 1e-5F);
  CHECK(glm::distance(setup.sun.colour, 2.5F * glm::vec3{1.0F, 0.95F, 0.85F}) < 1e-4F);
  // And the sun is above the ground.
  CHECK(setup.sun.towards.y > 0.0F);
}

TEST_CASE("A model's meshes are drawn from behind only if their materials say so", "[demo]") {
  assets::Model model;
  assets::ModelMaterial sheet;
  sheet.double_sided = true;
  model.materials.push_back(sheet);
  model.materials.emplace_back();
  const auto square = [](std::optional<std::size_t> material) {
    assets::ModelMesh mesh;
    mesh.vertices = {{.position = {0, 0, 0}, .normal = {0, 0, 1}},
                     {.position = {1, 0, 0}, .normal = {0, 0, 1}},
                     {.position = {0, 1, 0}, .normal = {0, 0, 1}}};
    mesh.indices = {0, 1, 2};
    mesh.material = material;
    return mesh;
  };
  model.meshes = {square(0), square(1), square(std::nullopt)};
  const gfx::ModelSource source = demo::model_source(model);
  REQUIRE(source.meshes.size() == 3);
  CHECK(source.meshes[0].double_sided);
  CHECK_FALSE(source.meshes[1].double_sided);
  // With no material, glTF's default, which is single-sided.
  CHECK_FALSE(source.meshes[2].double_sided);
  // And the airship's are all single-sided: its insides are not to be seen.
  const demo::Resources files = resources();
  for (const gfx::ModelSource::Mesh &mesh : demo::model_source(files.airship).meshes) {
    CHECK_FALSE(mesh.double_sided);
  }
}

TEST_CASE("The spheres scene looks straight at Khronos' spheres", "[demo]") {
  const demo::Resources files = resources();
  const demo::Entry *const entry = demo::find_scene("metal-rough-spheres");
  REQUIRE(entry != nullptr);
  const demo::Setup setup = entry->build(files);
  REQUIRE(setup.content.items.size() == 1);
  // The model as it is, not moved.
  CHECK(setup.content.items[0].placement == glm::mat4{1.0F});
  CHECK(setup.content.items[0].model.meshes.size() == files.metal_rough_spheres.meshes.size());
  // From in front (+Z), level with the middle of the grid, looking along -Z.
  CHECK(setup.camera_position.z > 10.0F);
  CHECK(glm::normalize(setup.camera_target - setup.camera_position) ==
        glm::vec3{0.0F, 0.0F, -1.0F});
  // The sun is in front of the spheres, so their lit sides are the ones seen.
  CHECK(setup.sun.towards.z > 0.0F);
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

TEST_CASE("A model as read becomes one the renderer takes, with each picture marked by its use",
          "[demo][model]") {
  // Three pictures of one pixel, told apart by their first byte.
  const auto picture = [](std::uint8_t marked) {
    return assets::Image{.size = {.width = 1, .height = 1},
                         .pixels = {std::byte{marked}, std::byte{0}, std::byte{0}, std::byte{255}}};
  };
  const auto triangle = [](std::optional<std::size_t> material) {
    return assets::ModelMesh{
        .vertices = {{.position = {0.0F, 0.0F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}},
                     {.position = {1.0F, 0.0F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}},
                     {.position = {0.0F, 1.0F, 0.0F}, .normal = {0.0F, 0.0F, 1.0F}}},
        .indices = {0, 1, 2},
        .material = material,
    };
  };
  assets::Model model;
  model.images = {picture(10), picture(20), picture(30)};
  model.materials = {
      // A colour's picture and a picture of numbers.
      {.name = "Brass",
       .base_colour_image = 0,
       .metallic = 0.5F,
       .metal_rough_image = 1,
       .normal_image = 1,
       .normal_scale = 0.5F},
      // Only numbers, and from the picture the first takes its colour from.
      {.name = "Steel", .roughness = 0.25F, .metal_rough_image = 0},
      // Only a colour, the same one as the first.
      {.name = "Paint", .base_colour = {0.0F, 1.0F, 0.0F, 1.0F}, .base_colour_image = 0},
      // Nothing uses this one, nor the third picture, which only it uses.
      {.name = "Spare", .base_colour_image = 2},
  };
  model.meshes = {triangle(0), triangle(1), triangle(2), triangle(std::nullopt)};
  // The brass has a picture of bumps, so its mesh has tangents.
  for (assets::ModelVertex &vertex : model.meshes[0].vertices) {
    vertex.tangent = {0.0F, 1.0F, 0.0F, -1.0F};
  }
  model.nodes = {{.name = "All", .meshes = {0, 1, 2, 3}}};

  const gfx::ModelSource source = demo::model_source(model);

  REQUIRE(source.meshes.size() == 4);
  REQUIRE(source.parts.size() == 4);
  CHECK(refers_only_to_what_it_has(source));
  // A texture for each picture in each way it is used, and none for a
  // picture no mesh's material uses: the first as colours, the second as
  // numbers, and the first again as numbers.
  REQUIRE(source.textures.size() == 3);
  const auto marked = [&](std::optional<std::size_t> texture) {
    REQUIRE(texture.has_value());
    return std::pair{std::to_integer<int>(source.textures[*texture].pixels[0]),
                     source.textures[*texture].colour_space};
  };

  const gfx::ModelSource::Mesh &brass = source.meshes[0];
  CHECK(marked(brass.texture) == std::pair{10, gfx::ColourSpace::Srgb});
  CHECK(marked(brass.metal_rough_texture) == std::pair{20, gfx::ColourSpace::Linear});
  CHECK(brass.metallic == 0.5F);
  CHECK(brass.roughness == 1.0F);
  // Its bumps come from the picture its numbers do, and both uses are of
  // plain numbers, so they share the one texture.
  CHECK(brass.normal_texture == brass.metal_rough_texture);
  CHECK(brass.normal_scale == 0.5F);
  CHECK(brass.vertices[1].tangent == std::array{0.0F, 1.0F, 0.0F, -1.0F});

  const gfx::ModelSource::Mesh &steel = source.meshes[1];
  CHECK(steel.texture == std::nullopt);
  CHECK(marked(steel.metal_rough_texture) == std::pair{10, gfx::ColourSpace::Linear});
  CHECK(steel.roughness == 0.25F);
  CHECK(steel.normal_texture == std::nullopt);
  // The same pixels as the brass's colour, and not the same texture.
  CHECK(steel.metal_rough_texture != brass.texture);

  const gfx::ModelSource::Mesh &paint = source.meshes[2];
  CHECK(paint.texture == brass.texture);
  CHECK(paint.metal_rough_texture == std::nullopt);
  CHECK(paint.colour == glm::vec4{0.0F, 1.0F, 0.0F, 1.0F});

  // A mesh with no material is drawn plain, as before.
  CHECK(source.meshes[3].texture == std::nullopt);
  CHECK(source.meshes[3].metal_rough_texture == std::nullopt);

  SECTION("a model that refers to what it does not have is refused") {
    assets::Model broken = model;
    broken.meshes[0].material = 4;
    CHECK_THROWS_AS(demo::model_source(broken), assets::Error);
    broken = model;
    broken.materials[0].metal_rough_image = 3;
    CHECK_THROWS_AS(demo::model_source(broken), assets::Error);
    broken = model;
    broken.materials[2].base_colour_image = 3;
    CHECK_THROWS_AS(demo::model_source(broken), assets::Error);
    broken = model;
    broken.materials[0].normal_image = 3;
    CHECK_THROWS_AS(demo::model_source(broken), assets::Error);
    // Bumps, and a corner with no tangent to lay them by.
    broken = model;
    broken.meshes[0].vertices[2].tangent = glm::vec4{0.0F};
    CHECK_THROWS_AS(demo::model_source(broken), assets::Error);
  }
}
