#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

import std;
import glm;
import airship.scene;

using namespace airship::scene;
using Catch::Matchers::WithinAbs;

namespace {

auto is(float expected) {
  return WithinAbs(static_cast<double>(expected), 1e-4);
}

void check_close(glm::vec3 actual, glm::vec3 expected) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK_THAT(actual.x, is(expected.x));
  CHECK_THAT(actual.y, is(expected.y));
  CHECK_THAT(actual.z, is(expected.z));
}

} // namespace

TEST_CASE("A fly camera starts facing the way the camera already was", "[scene][fly]") {
  Camera camera;
  camera.position = {1.2F, 0.9F, 2.0F};
  camera.look_at({0.0F, 0.0F, 0.0F});
  const glm::vec3 forward = camera.forward();
  const glm::vec3 up = camera.up();
  FlyCamera fly{camera};

  fly.update(camera, {}, 1.0F / 60.0F);

  check_close(camera.forward(), forward);
  check_close(camera.up(), up);
  check_close(camera.position, {1.2F, 0.9F, 2.0F});
}

TEST_CASE("The mouse turns a fly camera", "[scene][fly]") {
  Camera camera;
  FlyCamera fly{camera};
  const float quarter_turn = glm::half_pi<float>() / fly.sensitivity;

  SECTION("right is to the right") {
    fly.update(camera, {.mouse_x = quarter_turn}, 0.0F);
    check_close(camera.forward(), {1.0F, 0.0F, 0.0F});
  }
  SECTION("left is to the left") {
    fly.update(camera, {.mouse_x = -quarter_turn}, 0.0F);
    check_close(camera.forward(), {-1.0F, 0.0F, 0.0F});
  }
  SECTION("down looks down, and the camera stays level") {
    fly.update(camera, {.mouse_y = quarter_turn / 2.0F}, 0.0F);
    check_close(camera.forward(), glm::normalize(glm::vec3{0.0F, -1.0F, -1.0F}));
    CHECK_THAT(camera.right().y, is(0.0F));
  }
  SECTION("it cannot go past vertical and end up upside down") {
    fly.update(camera, {.mouse_y = -10.0F * quarter_turn}, 0.0F);
    CHECK(fly.pitch() < glm::half_pi<float>());
    CHECK(camera.up().y > 0.0F);
  }
  SECTION("many turns one way leave the heading within one turn") {
    for (int turn = 0; turn < 100; ++turn) {
      fly.update(camera, {.mouse_x = 4.0F * quarter_turn}, 0.0F);
    }
    CHECK(std::abs(fly.yaw()) <= glm::pi<float>());
    check_close(camera.forward(), {0.0F, 0.0F, -1.0F});
  }
}

TEST_CASE("The keys move a fly camera", "[scene][fly]") {
  Camera camera;
  FlyCamera fly{camera};
  fly.speed = 2.0F;

  SECTION("forward for one second covers the speed in metres") {
    fly.update(camera, {.forward = 1.0F}, 1.0F);
    check_close(camera.position, {0.0F, 0.0F, -2.0F});
  }
  SECTION("the distance does not depend on how the time is cut into frames") {
    for (int frame = 0; frame < 100; ++frame) {
      fly.update(camera, {.forward = 1.0F}, 0.01F);
    }
    check_close(camera.position, {0.0F, 0.0F, -2.0F});
  }
  SECTION("sideways follows the way the camera faces") {
    fly.update(camera, {.mouse_x = glm::half_pi<float>() / fly.sensitivity}, 0.0F);
    fly.update(camera, {.right = 1.0F}, 1.0F);
    // Facing +X, the camera's right is +Z.
    check_close(camera.position, {0.0F, 0.0F, 2.0F});
  }
  SECTION("up is the world's up even when looking down") {
    fly.update(camera, {.mouse_y = 200.0F}, 0.0F);
    fly.update(camera, {.up = 1.0F}, 1.0F);
    check_close(camera.position, {0.0F, 2.0F, 0.0F});
  }
  SECTION("two keys at once are no faster than one") {
    fly.update(camera, {.forward = 1.0F, .right = 1.0F}, 1.0F);
    CHECK_THAT(glm::length(camera.position), is(2.0F));
  }
  SECTION("fast multiplies the speed") {
    fly.fast_multiplier = 4.0F;
    fly.update(camera, {.forward = 1.0F, .fast = true}, 1.0F);
    check_close(camera.position, {0.0F, 0.0F, -8.0F});
  }
}
