#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

import std;
import glm;
import airship.scene;

using namespace airship::scene;
using Catch::Matchers::WithinAbs;

namespace {

// A matcher for "equal, give or take rounding". Catch2's works in double.
auto is(float expected) {
  return WithinAbs(static_cast<double>(expected), 1e-5);
}

void check_close(glm::vec3 actual, glm::vec3 expected) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK_THAT(actual.x, is(expected.x));
  CHECK_THAT(actual.y, is(expected.y));
  CHECK_THAT(actual.z, is(expected.z));
}

// Where a point given relative to the camera ends up on screen: what the GPU
// computes by dividing clip space by w. x and y are the position in the window,
// z is the depth.
glm::vec3 on_screen(const glm::mat4 &projection, glm::vec3 view_position) {
  const glm::vec4 clip = projection * glm::vec4{view_position, 1.0F};
  return glm::vec3{clip} / clip.w;
}

constexpr float fov = glm::radians(60.0F);
constexpr float near_plane = 0.5F;

} // namespace

TEST_CASE("An unrotated camera looks along -Z with +Y up", "[scene][camera]") {
  const Camera camera;

  check_close(camera.forward(), {0.0F, 0.0F, -1.0F});
  check_close(camera.up(), {0.0F, 1.0F, 0.0F});
  check_close(camera.right(), {1.0F, 0.0F, 0.0F});
}

TEST_CASE("The view matrix gives positions relative to the camera", "[scene][camera]") {
  Camera camera;
  camera.position = {1.0F, 2.0F, 3.0F};

  SECTION("a point five metres ahead of an unrotated camera") {
    const glm::vec4 seen = camera.view() * glm::vec4{1.0F, 2.0F, -2.0F, 1.0F};
    check_close(glm::vec3{seen}, {0.0F, 0.0F, -5.0F});
  }
  SECTION("the point it was turned to face is straight ahead, at its distance") {
    camera.look_at({11.0F, 2.0F, 3.0F});
    const glm::vec4 seen = camera.view() * glm::vec4{11.0F, 2.0F, 3.0F, 1.0F};
    check_close(glm::vec3{seen}, {0.0F, 0.0F, -10.0F});
  }
}

TEST_CASE("Looking at a point turns the camera towards it and keeps it level", "[scene][camera]") {
  Camera camera;

  SECTION("to the east") {
    camera.look_at({10.0F, 0.0F, 0.0F});
    check_close(camera.forward(), {1.0F, 0.0F, 0.0F});
    check_close(camera.up(), {0.0F, 1.0F, 0.0F});
  }
  SECTION("ahead and above: the camera's right stays horizontal") {
    camera.look_at({0.0F, 5.0F, -5.0F});
    check_close(camera.forward(), glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F}));
    CHECK_THAT(camera.right().y, is(0.0F));
  }
  SECTION("straight up and straight down still give a usable direction") {
    camera.look_at({0.0F, 10.0F, 0.0F});
    check_close(camera.forward(), {0.0F, 1.0F, 0.0F});
    check_close(camera.right(), {1.0F, 0.0F, 0.0F});
    camera.look_at({0.0F, -10.0F, 0.0F});
    check_close(camera.forward(), {0.0F, -1.0F, 0.0F});
    check_close(camera.right(), {1.0F, 0.0F, 0.0F});
    CHECK_THAT(glm::length(camera.orientation), is(1.0F));
  }
  SECTION("almost straight up: the camera does not roll over as it gets closer") {
    // Both are ahead (towards -Z) and nearly overhead, so the camera's right
    // must stay the world's right. An earlier version flipped it for the second.
    camera.look_at({0.0F, 10.0F, -0.2F});
    check_close(camera.right(), {1.0F, 0.0F, 0.0F});
    camera.look_at({0.0F, 10.0F, -0.1F});
    check_close(camera.right(), {1.0F, 0.0F, 0.0F});
    camera.look_at({0.0F, 10.0F, -0.0001F});
    check_close(camera.right(), {1.0F, 0.0F, 0.0F});
  }
  SECTION("almost straight down, heading east: level, with south on the right") {
    camera.look_at({0.001F, -10.0F, 0.0F});
    check_close(camera.right(), {0.0F, 0.0F, 1.0F});
    CHECK_THAT(camera.forward().y, is(-1.0F));
  }
  SECTION("its own position changes nothing") {
    camera.look_at({10.0F, 0.0F, 0.0F});
    const glm::quat before = camera.orientation;
    camera.look_at(camera.position);
    CHECK(camera.orientation == before);
  }
}

TEST_CASE("The projection follows the conventions in docs/notes/maths.md", "[scene][camera]") {
  const glm::mat4 projection = perspective_projection(fov, 1.0F, near_plane);

  SECTION("a point straight ahead is in the middle of the window") {
    const glm::vec3 point = on_screen(projection, {0.0F, 0.0F, -10.0F});
    CHECK_THAT(point.x, is(0.0F));
    CHECK_THAT(point.y, is(0.0F));
  }
  SECTION("to the camera's right is towards the right edge") {
    CHECK(on_screen(projection, {1.0F, 0.0F, -10.0F}).x > 0.0F);
  }
  SECTION("above the camera is towards the top, which in Vulkan is negative y") {
    CHECK(on_screen(projection, {0.0F, 1.0F, -10.0F}).y < 0.0F);
  }
  SECTION("the edge of the field of view is the edge of the window") {
    const float distance = 10.0F;
    const float half_height = distance * std::tan(fov / 2.0F);
    CHECK_THAT(on_screen(projection, {0.0F, half_height, -distance}).y, is(-1.0F));
    CHECK_THAT(on_screen(projection, {0.0F, -half_height, -distance}).y, is(1.0F));
  }
  SECTION("things twice as far away are half the size") {
    const float near_x = on_screen(projection, {1.0F, 0.0F, -5.0F}).x;
    const float far_x = on_screen(projection, {1.0F, 0.0F, -10.0F}).x;
    CHECK_THAT(far_x, is(near_x / 2.0F));
  }
}

TEST_CASE("Depth is 1 at the near plane and falls towards 0 with distance", "[scene][camera]") {
  const glm::mat4 projection = perspective_projection(fov, 1.0F, near_plane);

  CHECK_THAT(on_screen(projection, {0.0F, 0.0F, -near_plane}).z, is(1.0F));
  CHECK_THAT(on_screen(projection, {0.0F, 0.0F, -2.0F * near_plane}).z, is(0.5F));

  const float near_depth = on_screen(projection, {0.0F, 0.0F, -10.0F}).z;
  const float far_depth = on_screen(projection, {0.0F, 0.0F, -10000.0F}).z;
  CHECK(near_depth > far_depth);
  CHECK(far_depth > 0.0F);
}

TEST_CASE("A wide window sees more to the sides, not less up and down", "[scene][camera]") {
  const glm::mat4 wide = perspective_projection(fov, 2.0F, near_plane);
  const float distance = 10.0F;
  const float half_height = distance * std::tan(fov / 2.0F);

  // The top edge is where it was...
  CHECK_THAT(on_screen(wide, {0.0F, half_height, -distance}).y, is(-1.0F));
  // ...and the right edge is twice as far out as the top edge is up.
  CHECK_THAT(on_screen(wide, {2.0F * half_height, 0.0F, -distance}).x, is(1.0F));
}

TEST_CASE("A point behind the camera has a negative w", "[scene][camera]") {
  // The GPU discards these before dividing, so they never reach the screen.
  const glm::mat4 projection = perspective_projection(fov, 1.0F, near_plane);

  CHECK((projection * glm::vec4{0.0F, 0.0F, 5.0F, 1.0F}).w < 0.0F);
}

TEST_CASE("A projection that cannot make a view is refused", "[scene][camera]") {
  const float nan = std::numeric_limits<float>::quiet_NaN();

  CHECK_THROWS_AS(perspective_projection(0.0F, 1.0F, near_plane), std::invalid_argument);
  CHECK_THROWS_AS(perspective_projection(glm::pi<float>(), 1.0F, near_plane),
                  std::invalid_argument);
  // A minimised window has no height, which makes the aspect ratio 0 or NaN.
  CHECK_THROWS_AS(perspective_projection(fov, 0.0F, near_plane), std::invalid_argument);
  CHECK_THROWS_AS(perspective_projection(fov, nan, near_plane), std::invalid_argument);
  CHECK_THROWS_AS(perspective_projection(fov, 1.0F, 0.0F), std::invalid_argument);
  CHECK_NOTHROW(perspective_projection(fov, 16.0F / 9.0F, near_plane));
}
