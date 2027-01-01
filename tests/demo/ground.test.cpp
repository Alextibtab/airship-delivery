#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.demo;
import airship.gfx;
import airship.sim;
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

// The island among a scene's things: the one that is a single mesh of far
// more triangles than anything else there has.
// The islands of a scene: the things drawn as ground.
std::vector<const gfx::SceneSource::Item *> islands_of(const demo::Setup &setup) {
  std::vector<const gfx::SceneSource::Item *> islands;
  for (const gfx::SceneSource::Item &item : setup.content.items) {
    if (item.model.meshes.size() == 1 && item.model.meshes.front().look == gfx::Look::Ground) {
      islands.push_back(&item);
    }
  }
  return islands;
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
  const gfx::ModelSource::Mesh mesh = demo::ground_mesh(ground, 15.0F);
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

TEST_CASE("A coarser copy of ground uses every so-many-th point, and always the last",
          "[demo][ground]") {
  // Ten squares a side, 2 m each, on a slope.
  const terrain::HeightField ground =
      field(11, 2.0F, [](glm::vec2 place) { return 30.0F + 0.5F * place.x - 0.25F * place.y; });
  // Every fifth point: three a side, two squares by two.
  const gfx::ModelSource::Mesh fifth = demo::ground_mesh(ground, 8.0F, 5);
  CHECK(fifth.vertices.size() == 9);
  CHECK(fifth.indices.size() == std::size_t{2} * 2 * 2 * 3);
  // Every fourth does not divide ten: points 0, 4, 8 and the last, 10.
  const gfx::ModelSource::Mesh fourth = demo::ground_mesh(ground, 8.0F, 4);
  CHECK(fourth.vertices.size() == 16);
  for (const gfx::ModelSource::Mesh *mesh : {&fifth, &fourth}) {
    float least = 1e9F;
    float most = -1e9F;
    for (const gfx::Vertex &vertex : mesh->vertices) {
      least = std::min(least, vertex.position[0]);
      most = std::max(most, vertex.position[0]);
      // Each is a point of the ground, at the ground's own height, facing
      // as the slope does.
      CHECK(vertex.position[1] ==
            Approx(ground.height_at({vertex.position[0], vertex.position[2]})));
      check_close(normal(vertex), glm::normalize(glm::vec3{-0.5F, 1.0F, 0.25F}));
    }
    // It reaches the ground's edges.
    CHECK(least == Approx(-10.0F));
    CHECK(most == Approx(10.0F));
    CHECK(mesh->look == gfx::Look::Ground);
  }
  // Every point is the ground itself, and none at all is no ground.
  CHECK(demo::ground_mesh(ground, 8.0F, 1).vertices.size() == 121);
  CHECK(demo::ground_mesh(ground, 8.0F, 0).vertices.empty());
  // More than there are points: the four corners.
  CHECK(demo::ground_mesh(ground, 8.0F, 64).vertices.size() == 4);
}

TEST_CASE("A coarse square is kept if any of the ground in it is shallow", "[demo][ground]") {
  // Deep everywhere but for one shoal, at a point that no corner of a
  // square four points wide falls on.
  terrain::HeightField ground = field(9, 2.0F, [](glm::vec2) { return -50.0F; });
  ground.heights[std::size_t{2} * 9 + 2] = -1.0F;
  const gfx::ModelSource::Mesh coarse = demo::ground_mesh(ground, 8.0F, 4);
  // Of the four squares, the one that holds the shoal.
  CHECK(coarse.indices.size() == std::size_t{2} * 3);
  CHECK(coarse.vertices.size() == 4);
}

TEST_CASE("Ground is drawn by the ground shader and says where on its square each point is",
          "[demo][ground]") {
  const gfx::ModelSource::Mesh mesh =
      demo::ground_mesh(field(3, 4.0F, [](glm::vec2 place) { return 60.0F + place.x; }));
  // The shader works the colour out at every pixel. A vertex carries white,
  // which leaves it as it is.
  CHECK(mesh.look == gfx::Look::Ground);
  REQUIRE(mesh.vertices.size() == 9);
  for (const gfx::Vertex &vertex : mesh.vertices) {
    check_close(colour(vertex), glm::vec3{1.0F});
    // From (0, 0) at the north-west corner to (1, 1): 8 m of ground a side.
    CHECK(vertex.uv[0] == Approx((vertex.position[0] + 4.0F) / 8.0F));
    CHECK(vertex.uv[1] == Approx((vertex.position[2] + 4.0F) / 8.0F));
  }
}

TEST_CASE("The all-together scene has islands standing in its sea", "[demo][ground]") {
  const demo::Entry *entry = demo::find_scene("all-together");
  REQUIRE(entry != nullptr);
  const demo::Resources files = demo::load_resources(AIRSHIP_ASSET_DIRECTORY);
  const demo::Setup setup = entry->build(files);
  const std::optional<gfx::Sea> sea = setup.sun.sea;
  REQUIRE(sea.has_value());
  const std::vector<const gfx::SceneSource::Item *> islands = islands_of(setup);
  REQUIRE(islands.size() >= 5);
  for (const gfx::SceneSource::Item *island : islands) {
    REQUIRE(island->model.parts.size() == 1);
    const gfx::ModelSource::Mesh &mesh = island->model.meshes.front();
    CHECK(mesh.indices.size() > std::size_t{3} * 5'000);
    CHECK_FALSE(mesh.double_sided);
    // Stood where its own sea level is the scene's sea level, upright, with
    // land above it and a shore below.
    CHECK(island->model.parts.front().transform == glm::mat4{1.0F});
    CHECK(island->placement[3].y == sea.value_or(gfx::Sea{.level = 1e9F}).level);
    CHECK(glm::vec3{island->placement[1]} == glm::vec3{0.0F, 1.0F, 0.0F});
    const auto [lowest, highest] = std::ranges::minmax(
        mesh.vertices, {}, [](const gfx::Vertex &vertex) { return vertex.position[1]; });
    CHECK(highest.position[1] > 20.0F);
    CHECK(lowest.position[1] < -5.0F);
  }
  // The first is the island the scene has always had, where it always was.
  const gfx::SceneSource::Item &first = *islands.front();
  CHECK(glm::vec3{first.placement[3]} == glm::vec3{0.0F, 0.0F, -1900.0F});
  const gfx::ModelSource::Mesh &mesh = first.model.meshes.front();
  // The sea can be let down to gfx::Sea::lowest_level, and even there no
  // ground above the water may be missing: every square of the island with
  // a corner that high is in the mesh, as two triangles. The sea floor
  // further down is left out, so the mesh is not the whole grid.
  const terrain::HeightField made = terrain::make_island({.seed = 11});
  std::size_t uncovered = 0;
  for (std::uint32_t south = 0; south + 1 < made.side; ++south) {
    for (std::uint32_t east = 0; east + 1 < made.side; ++east) {
      const float highest_corner =
          std::max({made.at(east, south), made.at(east + 1, south), made.at(east, south + 1),
                    made.at(east + 1, south + 1)});
      uncovered += highest_corner >= gfx::Sea::lowest_level ? 1 : 0;
    }
  }
  const std::size_t squares = std::size_t{made.side - 1} * (made.side - 1);
  CHECK(mesh.indices.size() >= uncovered * 2 * 3);
  CHECK(mesh.indices.size() < squares * 2 * 3);
  // No two islands stand where their squares could touch.
  for (std::size_t one = 0; one < islands.size(); ++one) {
    for (std::size_t other = one + 1; other < islands.size(); ++other) {
      CHECK(glm::distance(glm::vec3{islands[one]->placement[3]},
                          glm::vec3{islands[other]->placement[3]}) > 900.0F);
    }
  }
  // The second time they are the same islands, kept from the first.
  const demo::Setup again = entry->build(files);
  CHECK(islands_of(again).front()->model.meshes.front().indices == mesh.indices);
}

TEST_CASE("The all-together scene is the world and nothing else", "[demo][ground]") {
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
  // Nothing of the test scenes: no lamps, no boxes of its own, and only the
  // islands, the airship and its crates to draw.
  CHECK(setup.lights.empty());
  CHECK(setup.floats.empty());
  const std::vector<const gfx::SceneSource::Item *> islands = islands_of(setup);
  CHECK(setup.content.items.size() == islands.size() + 1 + setup.crates.items.size());
  // The detailed airship is the thing that is flown, at its full size, well
  // clear of the sea and with its nose towards the island: a model's nose
  // is to the north, its -Z.
  REQUIRE(setup.flown.has_value());
  const demo::Flown flown = setup.flown.value_or(demo::Flown{});
  REQUIRE(flown.item < setup.content.items.size());
  const gfx::SceneSource::Item &airship = setup.content.items[flown.item];
  const glm::mat4 &placed = airship.placement;
  CHECK(placed == sim::placement_of(flown.start));
  CHECK(airship.model.parts.size() == demo::model_source(files.detailed_airship).parts.size());
  // Its crates are cubes, out of sight until they are let go, and float.
  CHECK(setup.crates.items.size() >= 3);
  for (const std::size_t item : setup.crates.items) {
    REQUIRE(item < setup.content.items.size());
    CHECK(setup.content.items[item].placement == demo::crate_parked());
    CHECK(setup.content.items[item].model.meshes.size() == 1);
  }
  const glm::vec3 crate = setup.crates.crate.size;
  CHECK(setup.crates.crate.mass < 0.6F * sim::water_weight * crate.x * crate.y * crate.z);
  const glm::vec3 at{placed[3]};
  const glm::vec3 nose = glm::normalize(glm::vec3{placed * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}});
  CHECK(glm::length(glm::vec3{placed[0]}) == Catch::Approx(1.0F));
  CHECK(at.y > 100.0F);
  const glm::vec3 island_at{islands.front()->placement[3]};
  const glm::vec3 to_island =
      glm::normalize(glm::vec3{island_at.x - at.x, 0.0F, island_at.z - at.z});
  CHECK(glm::dot(nose, to_island) > 0.999F);
  // The camera opens behind it, with it and the island both ahead.
  const glm::vec3 looking = glm::normalize(setup.camera_target - setup.camera_position);
  CHECK(glm::dot(looking, glm::normalize(at - setup.camera_position)) > 0.8F);
  CHECK(glm::dot(looking, glm::normalize(island_at - setup.camera_position)) > 0.8F);
}

TEST_CASE("The world's sea is told of each island's ground where the island stands",
          "[demo][ground][all-together]") {
  const demo::Entry *entry = demo::find_scene("all-together");
  REQUIRE(entry != nullptr);
  const demo::Resources files = demo::load_resources(AIRSHIP_ASSET_DIRECTORY);
  const demo::Setup setup = entry->build(files);
  const std::vector<const gfx::SceneSource::Item *> islands = islands_of(setup);
  const std::vector<gfx::SeaBedSource::Patch> &patches = setup.content.sea_bed.patches;
  REQUIRE(patches.size() == islands.size());
  REQUIRE(patches.size() <= gfx::most_sea_bed_patches);
  for (std::size_t number = 0; number < patches.size(); ++number) {
    CAPTURE(number);
    const gfx::SeaBedSource::Patch &patch = patches[number];
    REQUIRE(patch.heights.size() == std::size_t{patch.side} * patch.side);
    // A place a quarter of the island's width east of its middle, in its
    // own space, put where the island's item is: the sea finds that place
    // three quarters of the way across the patch and half way down.
    const float quarter = 0.25F * patch.spacing * static_cast<float>(patch.side - 1);
    const glm::vec3 world{islands[number]->placement * glm::vec4{quarter, 0.0F, 0.0F, 1.0F}};
    const gfx::SeaBedPatch told =
        gfx::sea_bed_patch(patch, {0, 0}, {.width = 4096, .height = 4096});
    const auto asked = gfx::in_sea_bed(told, {world.x, world.z});
    REQUIRE(asked.has_value());
    const glm::vec2 found = asked.value_or(glm::vec2{-1.0F});
    const auto last = static_cast<float>(patch.side - 1);
    CHECK(found.x == Approx((0.75F * last + 0.5F) / 4096.0F).epsilon(1e-4));
    CHECK(found.y == Approx((0.5F * last + 0.5F) / 4096.0F).epsilon(1e-4));
    // Some of it is land and some is sea floor.
    const auto [lowest, highest] = std::ranges::minmax(patch.heights);
    CHECK(lowest < -5.0F);
    CHECK(highest > 20.0F);
  }
}
