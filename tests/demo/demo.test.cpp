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

TEST_CASE("The scenes are the three there are, by the names saved notes use", "[demo]") {
  // A saved note names its scene (demo::Note::scene), so a scene that is
  // renamed or dropped leaves notes that no longer load.
  const std::span<const demo::Entry> scenes = demo::scenes();
  REQUIRE(scenes.size() == 3);
  CHECK(scenes[0].name == "sunlight");
  CHECK(scenes[1].name == "day-and-night");
  CHECK(scenes[2].name == "all-together");
}

TEST_CASE("A scene with a sea has waves, driven the way its ripples drift", "[demo][waves]") {
  const demo::Resources files = resources();
  std::size_t with_a_sea = 0;
  for (const demo::Entry &entry : demo::scenes()) {
    CAPTURE(entry.name);
    const demo::Setup setup = entry.build(files);
    if (!setup.sun.sea) {
      continue;
    }
    ++with_a_sea;
    if (!setup.waves) {
      FAIL_CHECK("a sea with no waves");
      continue;
    }
    CHECK(setup.waves->towards == setup.sun.sea->ripple_towards);
    CHECK(setup.waves->steepness > 0.0F);
  }
  CHECK(with_a_sea >= 1);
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
  CHECK(with_boxes >= 1);
  const demo::Entry *all = demo::find_scene("all-together");
  REQUIRE(all != nullptr);
  CHECK(all->build(files).floats.size() == 4);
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

TEST_CASE("A box has six faces, each with its outside out", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("all-together")->build(files);
  REQUIRE_FALSE(setup.floats.empty());
  const gfx::ModelSource::Mesh &cube =
      setup.content.items.at(setup.floats.front().item).model.meshes.at(0);
  REQUIRE(cube.vertices.size() == 24);
  REQUIRE(cube.indices.size() == 36);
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
  }
}

TEST_CASE("A ball is round, and a picture can be laid on it", "[demo]") {
  const demo::Resources files = resources();
  // The ball that hovers over the deck: the second thing in the scene.
  const demo::Setup setup = demo::find_scene("day-and-night")->build(files);
  REQUIRE(setup.content.items.size() > 1);
  const gfx::ModelSource::Mesh ball = setup.content.items[1].model.meshes.at(0);
  SECTION("it is round, with its outside out") {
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
  SECTION("it has a picture's place at each corner, and which way the picture runs there") {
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
}

TEST_CASE("The deck has ground under everything, and things on it and over it", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("day-and-night")->build(files);
  // What stands still, the ball that hovers, and the airship come first.
  REQUIRE(setup.content.items.size() >= 3);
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
}

TEST_CASE("The deck's ball goes round over the ground", "[demo]") {
  const demo::Resources files = resources();
  const demo::Setup setup = demo::find_scene("day-and-night")->build(files);
  REQUIRE(setup.animate != nullptr);
  std::vector<glm::mat4> as_built;
  as_built.reserve(setup.content.items.size());
  for (const gfx::SceneSource::Item &item : setup.content.items) {
    as_built.push_back(item.placement);
  }
  REQUIRE(as_built.size() >= 3);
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
    for (std::size_t item = 0; item < now.size(); ++item) {
      if (item != 1) {
        CHECK(now[item] == as_built[item]);
      }
    }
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
  CHECK(setup.camera_view == glm::radians(60.0F));
  // Nothing moves, the sun is the one tools/smoke-colours.py works from, and
  // the picture goes to the screen as it is.
  CHECK(setup.animate == nullptr);
  CHECK(setup.sun.colour == gfx::Sun{}.colour);
  CHECK(setup.sun.towards == gfx::Sun{}.towards);
  CHECK(setup.sun.surroundings == gfx::Sun{}.surroundings);
  CHECK(setup.display.exposure_stops == 0.0F);
  CHECK(setup.display.tone_map == gfx::ToneMap::Clamp);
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

TEST_CASE("The detailed airship is made of many more parts", "[demo]") {
  const demo::Resources files = resources();
  // A part of the model with several materials is a draw for each.
  CHECK(demo::model_source(files.detailed_airship).parts.size() >
        2 * demo::model_source(files.airship).parts.size());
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
