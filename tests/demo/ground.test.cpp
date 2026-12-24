#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.demo;
import airship.gfx;
import airship.terrain;

using namespace airship;
using Catch::Approx;

namespace {

// A field of heights worked out from each point's place, in metres.
template <typename Height>
terrain::HeightField field(std::uint32_t side, float spacing, Height height) {
  terrain::HeightField made{.side = side, .spacing = spacing, .heights = {}};
  for (std::uint32_t south = 0; south < side; ++south) {
    for (std::uint32_t east = 0; east < side; ++east) {
      made.heights.push_back(height(made.place_of(east, south)));
    }
  }
  return made;
}

glm::vec3 position(const gfx::Vertex &vertex) {
  return {vertex.position[0], vertex.position[1], vertex.position[2]};
}
glm::vec3 normal(const gfx::Vertex &vertex) {
  return {vertex.normal[0], vertex.normal[1], vertex.normal[2]};
}
glm::vec3 colour(const gfx::Vertex &vertex) {
  return {vertex.colour[0], vertex.colour[1], vertex.colour[2]};
}

void check_close(glm::vec3 actual, glm::vec3 expected) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK(glm::distance(actual, expected) < 1e-4F);
}

// Every triangle of the mesh, as its three corners.
std::vector<std::array<glm::vec3, 3>> triangles(const gfx::ModelSource::Mesh &mesh) {
  std::vector<std::array<glm::vec3, 3>> all;
  for (std::size_t first = 0; first + 2 < mesh.indices.size(); first += 3) {
    all.push_back({position(mesh.vertices[mesh.indices[first]]),
                   position(mesh.vertices[mesh.indices[first + 1]]),
                   position(mesh.vertices[mesh.indices[first + 2]])});
  }
  return all;
}

} // namespace

TEST_CASE("Ground becomes a vertex for each point and two triangles for each square",
          "[demo][ground]") {
  // Four points a side, 5 m apart, climbing to the east and falling to the
  // south, all of it above the sea.
  const terrain::HeightField ground =
      field(4, 5.0F, [](glm::vec2 place) { return 40.0F + 0.5F * place.x - 0.25F * place.y; });
  const gfx::ModelSource::Mesh mesh = demo::ground_mesh(ground);
  REQUIRE(mesh.vertices.size() == 16);
  REQUIRE(mesh.indices.size() == std::size_t{9} * 2 * 3);
  CHECK(std::ranges::all_of(mesh.indices, [](std::uint32_t index) { return index < 16; }));
  // Every point of the grid is there, at its place and its height: east is
  // +X, south is +Z and the height is Y.
  for (std::uint32_t south = 0; south < 4; ++south) {
    for (std::uint32_t east = 0; east < 4; ++east) {
      const glm::vec2 place = ground.place_of(east, south);
      const glm::vec3 wanted{place.x, ground.at(east, south), place.y};
      CHECK(std::ranges::count_if(mesh.vertices, [&](const gfx::Vertex &vertex) {
              return glm::distance(position(vertex), wanted) < 1e-4F;
            }) == 1);
    }
  }
  // Every vertex faces the way the slope does: away from the climb.
  for (const gfx::Vertex &vertex : mesh.vertices) {
    check_close(normal(vertex), glm::normalize(glm::vec3{-0.5F, 1.0F, 0.25F}));
  }
  // The triangles are anticlockwise seen from above, cover the whole
  // square of ground between them, and none is a sliver.
  float covered = 0.0F;
  for (const auto &[first, second, third] : triangles(mesh)) {
    const glm::vec3 facing = glm::cross(second - first, third - first);
    CHECK(facing.y > 0.0F);
    covered += 0.5F * facing.y;
    CHECK(0.5F * facing.y == Approx(12.5F));
  }
  CHECK(covered == Approx(15.0F * 15.0F));
}

TEST_CASE("Flat ground faces straight up", "[demo][ground]") {
  const gfx::ModelSource::Mesh mesh =
      demo::ground_mesh(field(3, 2.0F, [](glm::vec2) { return 30.0F; }));
  REQUIRE(mesh.vertices.size() == 9);
  for (const gfx::Vertex &vertex : mesh.vertices) {
    check_close(normal(vertex), {0.0F, 1.0F, 0.0F});
  }
}

TEST_CASE("A square is cut along the diagonal that lies along the ground", "[demo][ground]") {
  // Four points, one corner raised: the cut that keeps the other three in
  // one flat triangle is the one not through the raised corner.
  for (std::size_t raised = 0; raised < 4; ++raised) {
    terrain::HeightField ground{.side = 2, .spacing = 10.0F, .heights = {20, 20, 20, 20}};
    ground.heights[raised] = 35.0F;
    const gfx::ModelSource::Mesh mesh = demo::ground_mesh(ground);
    CAPTURE(raised);
    REQUIRE(mesh.indices.size() == 6);
    const auto flat = std::ranges::count_if(triangles(mesh), [](const auto &triangle) {
      return triangle[0].y == 20.0F && triangle[1].y == 20.0F && triangle[2].y == 20.0F;
    });
    CHECK(flat == 1);
  }
}

TEST_CASE("Ground deep under the sea is left out, with the points only it used", "[demo][ground]") {
  // A slope from 50 m under the sea in the west to 50 m over it in the
  // east, 11 points a side and 10 m apart: a column of points every 10 m of
  // height.
  const terrain::HeightField ground = field(11, 10.0F, [](glm::vec2 place) { return place.x; });
  const demo::GroundLook look{.deepest_kept = 15.0F};
  const gfx::ModelSource::Mesh mesh = demo::ground_mesh(ground, look);
  // Squares are kept from the one whose shallower side is at -10 m: its
  // deeper side, at -20 m, is in the mesh, and nothing deeper is.
  float deepest = 0.0F;
  for (const gfx::Vertex &vertex : mesh.vertices) {
    deepest = std::min(deepest, vertex.position[1]);
  }
  CHECK(deepest == Approx(-20.0F));
  CHECK(mesh.vertices.size() == std::size_t{8} * 11);
  CHECK(mesh.indices.size() == std::size_t{7} * 10 * 2 * 3);
  CHECK(std::ranges::all_of(mesh.indices,
                            [&](std::uint32_t index) { return index < mesh.vertices.size(); }));
  // All of it deep: nothing at all.
  const gfx::ModelSource::Mesh none =
      demo::ground_mesh(field(5, 10.0F, [](glm::vec2) { return -100.0F; }));
  CHECK(none.vertices.empty());
  CHECK(none.indices.empty());
}

TEST_CASE("Ground is sand by the water, rock where it is steep and grass between",
          "[demo][ground]") {
  const demo::GroundLook look{};
  const auto colour_of = [&](float height, float slope) {
    const gfx::ModelSource::Mesh mesh = demo::ground_mesh(
        field(3, 4.0F, [&](glm::vec2 place) { return height + slope * place.x; }), look);
    // The middle point, whose height is the one asked for.
    const auto middle = std::ranges::find_if(mesh.vertices, [](const gfx::Vertex &vertex) {
      return vertex.position[0] == 0.0F && vertex.position[2] == 0.0F;
    });
    REQUIRE(middle != mesh.vertices.end());
    return colour(*middle);
  };
  check_close(colour_of(1.0F, 0.0F), look.sand);
  check_close(colour_of(-3.0F, 0.0F), look.sand);
  check_close(colour_of(60.0F, 0.0F), look.grass);
  check_close(colour_of(60.0F, 0.3F), look.grass);
  check_close(colour_of(60.0F, 1.5F), look.rock);
  // Between sand and grass, and between grass and rock, it is some of each.
  const glm::vec3 drying = colour_of(look.sand_up_to + 0.5F * look.sand_fades, 0.0F);
  CHECK(drying.g > look.grass.g);
  CHECK(drying.r < look.sand.r);
  const glm::vec3 stony = colour_of(60.0F, 0.5F * (look.rock_from + look.rock_by));
  check_close(stony, 0.5F * (look.grass + look.rock));
}

TEST_CASE("The island scene has an island standing in its sea", "[demo][ground]") {
  const demo::Entry *entry = demo::find_scene("island");
  REQUIRE(entry != nullptr);
  const demo::Resources files = demo::load_resources(AIRSHIP_ASSET_DIRECTORY);
  const demo::Setup setup = entry->build(files);
  const std::optional<gfx::Sea> sea = setup.sun.sea;
  REQUIRE(sea.has_value());
  REQUIRE_FALSE(setup.content.items.empty());
  const gfx::ModelSource &model = setup.content.items.back().model;
  REQUIRE(model.meshes.size() == 1);
  REQUIRE(model.parts.size() == 1);
  const gfx::ModelSource::Mesh &mesh = model.meshes.front();
  CHECK(mesh.indices.size() > std::size_t{3} * 50'000);
  CHECK_FALSE(mesh.double_sided);
  // Placed where its own sea level is the scene's sea level, with land
  // above it and a shore below.
  CHECK(model.parts.front().transform[3].y == sea.value_or(gfx::Sea{.level = 1e9F}).level);
  const auto [lowest, highest] = std::ranges::minmax(
      mesh.vertices, {}, [](const gfx::Vertex &vertex) { return vertex.position[1]; });
  CHECK(highest.position[1] > 100.0F);
  CHECK(lowest.position[1] < -5.0F);
  // The sea can be let down to gfx::Sea::lowest_level, and even there no
  // ground above the water may be missing: every square of the island with
  // a corner that high is in the mesh, as two triangles. The sea floor
  // further down is left out, so the mesh is not the whole grid.
  const terrain::HeightField made = terrain::make_island({.seed = 11});
  const float stands_at = model.parts.front().transform[3].y;
  std::size_t uncovered = 0;
  for (std::uint32_t south = 0; south + 1 < made.side; ++south) {
    for (std::uint32_t east = 0; east + 1 < made.side; ++east) {
      const float highest_corner =
          std::max({made.at(east, south), made.at(east + 1, south), made.at(east, south + 1),
                    made.at(east + 1, south + 1)});
      uncovered += stands_at + highest_corner >= gfx::Sea::lowest_level ? 1 : 0;
    }
  }
  const std::size_t squares = std::size_t{made.side - 1} * (made.side - 1);
  CHECK(mesh.indices.size() >= uncovered * 2 * 3);
  CHECK(mesh.indices.size() < squares * 2 * 3);
  // The second time it is the same island, kept from the first.
  const demo::Setup again = entry->build(files);
  CHECK(again.content.items.back().model.meshes.front().indices == mesh.indices);
}

TEST_CASE("The all-together scene has every piece the others have one of", "[demo][ground]") {
  const demo::Entry *entry = demo::find_scene("all-together");
  REQUIRE(entry != nullptr);
  const demo::Resources files = demo::load_resources(AIRSHIP_ASSET_DIRECTORY);
  const demo::Setup setup = entry->build(files);
  // The sky and what is in it.
  CHECK(setup.sun.air.has_value());
  CHECK(setup.sun.clouds.has_value());
  CHECK(setup.sun.moon.has_value());
  CHECK(setup.sun.stars.has_value());
  // The sea, with its ripples.
  CHECK(setup.sun.sea.value_or(gfx::Sea{.ripples = 0.0F}).ripples > 0.0F);
  // A day and a night, not yet running, with the sun up to begin with.
  const gfx::DayCycle cycle = setup.cycle.value_or(gfx::DayCycle{.hours = 0.0F});
  CHECK_FALSE(cycle.running);
  CHECK(gfx::day_look(cycle).towards_sun.y > 0.1F);
  // The orbs' lights, on the deck round the origin.
  REQUIRE_FALSE(setup.lights.empty());
  for (const gfx::PointLight &light : setup.lights) {
    CHECK(glm::length(light.place) < 10.0F);
  }
  // The island is still there, and the same one as the island scene's.
  const demo::Entry *island_entry = demo::find_scene("island");
  const demo::Entry *airship_entry = demo::find_scene("detailed-airship");
  REQUIRE(island_entry != nullptr);
  REQUIRE(airship_entry != nullptr);
  const demo::Setup alone = island_entry->build(files);
  const demo::Setup airship = airship_entry->build(files);
  const auto has_island = [&](const gfx::SceneSource::Item &item) {
    return !item.model.meshes.empty() &&
           item.model.meshes.front().indices ==
               alone.content.items.back().model.meshes.front().indices;
  };
  CHECK(std::ranges::count_if(setup.content.items, has_island) == 1);
  // The detailed airship is the last thing in, at its full size, well clear
  // of the sea and with its nose towards the island: a model's nose is to
  // the north, its -Z.
  const glm::mat4 &placed = setup.content.items.back().placement;
  CHECK(setup.content.items.back().model.parts.size() ==
        airship.content.items.front().model.parts.size());
  const glm::vec3 at{placed[3]};
  const glm::vec3 nose = glm::normalize(glm::vec3{placed * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}});
  CHECK(glm::length(glm::vec3{placed[0]}) == Catch::Approx(1.0F));
  CHECK(at.y > 100.0F);
  const glm::vec3 island_at{alone.content.items.back().model.parts.front().transform[3]};
  const glm::vec3 to_island =
      glm::normalize(glm::vec3{island_at.x - at.x, 0.0F, island_at.z - at.z});
  CHECK(glm::dot(nose, to_island) > 0.999F);
  // The camera opens behind it, with it and the island both ahead.
  const glm::vec3 looking = glm::normalize(setup.camera_target - setup.camera_position);
  CHECK(glm::dot(looking, glm::normalize(at - setup.camera_position)) > 0.8F);
  CHECK(glm::dot(looking, glm::normalize(island_at - setup.camera_position)) > 0.8F);
}
