#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.scene;

using namespace airship;
using Catch::Approx;

TEST_CASE("A chase camera sits astern of what it follows and looks at it", "[scene][chase]") {
  const scene::ChaseCamera chase{.above = 0.0F, .distance = 100.0F};
  scene::Camera camera;
  const glm::vec3 target{50.0F, 200.0F, -70.0F};
  // The thing heads north (-Z): the camera is 100 m to its south, level.
  chase.place(camera, target, 0.0F);
  CHECK(glm::distance(camera.position, target + glm::vec3{0.0F, 0.0F, 100.0F}) < 1e-3F);
  CHECK(glm::distance(camera.forward(), glm::vec3{0.0F, 0.0F, -1.0F}) < 1e-5F);
  // Heading east, it is to the west, and goes round with the thing.
  chase.place(camera, target, glm::half_pi<float>());
  CHECK(glm::distance(camera.position, target + glm::vec3{-100.0F, 0.0F, 0.0F}) < 1e-3F);
  CHECK(glm::distance(camera.forward(), glm::vec3{1.0F, 0.0F, 0.0F}) < 1e-5F);
}

TEST_CASE("The mouse carries a chase camera round and over", "[scene][chase]") {
  scene::ChaseCamera chase{.above = 0.0F, .distance = 100.0F, .sensitivity = 0.01F};
  scene::Camera camera;
  const glm::vec3 target{0.0F, 200.0F, 0.0F};
  // The mouse moved right swings the view right: the camera goes round to
  // the thing's port side (west of one heading north) and looks east.
  chase.turn(glm::half_pi<float>() / 0.01F, 0.0F);
  chase.place(camera, target, 0.0F);
  CHECK(glm::distance(camera.position, target + glm::vec3{-100.0F, 0.0F, 0.0F}) < 1e-2F);
  CHECK(camera.forward().x == Approx(1.0F).margin(1e-4));
  // Moved down, it rises over the thing and looks down on it, always the
  // same distance off, and stops short of straight overhead.
  chase.turn(0.0F, 50.0F);
  chase.place(camera, target, 0.0F);
  CHECK(camera.position.y == Approx(200.0F + 100.0F * std::sin(0.5F)));
  CHECK(glm::distance(camera.position, target) == Approx(100.0F));
  CHECK(camera.forward().y < 0.0F);
  chase.turn(0.0F, 1e6F);
  CHECK(chase.above == scene::ChaseCamera::most_pitch);
  chase.turn(0.0F, -1e7F);
  CHECK(chase.above == -scene::ChaseCamera::most_pitch);
}
