#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import airship.gfx;

using namespace airship::gfx;
using Catch::Matchers::ContainsSubstring;

namespace {

// A camera, described the way these tests need it: by where it is and what it
// looks at, with the tangent of half its field of view up and down.
struct Looking {
  glm::vec3 eye{0.0F};
  glm::vec3 at{0.0F, 0.0F, -1.0F};
  float half_tangent = 1.0F;
  float aspect = 1.0F;
  float near_plane = 0.1F;

  // The three directions of the camera, each one unit long.
  [[nodiscard]] glm::vec3 ahead() const { return glm::normalize(at - eye); }
  [[nodiscard]] glm::vec3 right() const {
    return glm::normalize(glm::cross(ahead(), glm::vec3{0.0F, 1.0F, 0.0F}));
  }
  [[nodiscard]] glm::vec3 up() const { return glm::cross(right(), ahead()); }

  // The projection scene::Camera makes (src/scene/camera.cpp): reversed
  // depth, and no far plane.
  [[nodiscard]] View view() const {
    glm::mat4 projection{0.0F};
    projection[0][0] = 1.0F / (half_tangent * aspect);
    projection[1][1] = -1.0F / half_tangent;
    projection[3][2] = near_plane;
    projection[2][3] = -1.0F;
    return {.view_projection = projection * glm::lookAt(eye, at, glm::vec3{0.0F, 1.0F, 0.0F}),
            .eye = eye};
  }

  // A corner of what the camera sees at a distance straight ahead, worked
  // out from the camera's own directions and not from its matrix.
  [[nodiscard]] glm::vec3 corner(float distance, float across, float down) const {
    return eye + distance * (ahead() + across * half_tangent * aspect * right() +
                             down * half_tangent * up());
  }
};

// How far the eight corners of a stretch of a view are from a ball's centre:
// the four near ones, then the four far ones.
std::array<float, 8> distances(const Looking &looking, float nearest, float farthest,
                               const Ball &ball) {
  std::array<float, 8> result{};
  std::size_t next = 0;
  for (const float distance : {nearest, farthest}) {
    for (const float across : {-1.0F, 1.0F}) {
      for (const float down : {-1.0F, 1.0F}) {
        result.at(next++) =
            glm::distance(looking.corner(distance, across, down), glm::vec3{ball.centre});
      }
    }
  }
  return result;
}

// A ball as these tests write one: in floats, like the places they try it
// with.
struct Round {
  glm::vec3 centre{0.0F};
  float radius = 0.0F;

  [[nodiscard]] Ball ball() const {
    return {.centre = glm::dvec3{centre}, .radius = static_cast<double>(radius)};
  }
};

// Where a place in the world lands on a shadow map.
glm::vec3 on_map(const SunView &sun, glm::vec3 place) {
  return glm::vec3{sun.world_to_map * glm::vec4{place, 1.0F}};
}

// A few cameras that have nothing in common.
const std::array<Looking, 4> cameras{{
    {.eye = {0.0F, 0.0F, 0.0F}, .at = {0.0F, 0.0F, -1.0F}},
    {.eye = {12.0F, 30.0F, -7.0F},
     .at = {40.0F, 2.0F, 9.0F},
     .half_tangent = 0.25F,
     .aspect = 16.0F / 9.0F},
    {.eye = {-300.0F, 5.0F, 80.0F},
     .at = {-300.5F, 4.0F, 80.2F},
     .half_tangent = 0.6F,
     .aspect = 0.7F,
     .near_plane = 0.5F},
    {.eye = {1.0F, 2.0F, 3.0F},
     .at = {1.0F, 50.0F, 3.5F},
     .half_tangent = 2.0F,
     .aspect = 2.4F,
     .near_plane = 0.01F},
}};

} // namespace

TEST_CASE("The ball round a stretch of a view holds all of it and no more", "[gfx][shadow]") {
  for (const Looking &looking : cameras) {
    for (const auto &[nearest, farthest] : {std::pair{0.1F, 8.0F}, std::pair{8.0F, 30.0F},
                                            std::pair{30.0F, 31.0F}, std::pair{2.0F, 400.0F}}) {
      CAPTURE(looking.eye.x, looking.half_tangent, nearest, farthest);
      const Ball ball = ball_round(looking.view(), nearest, farthest);
      const std::array<float, 8> away = distances(looking, nearest, farthest, ball);
      const auto radius = static_cast<float>(ball.radius);
      // Every corner is inside it, so everything between them is.
      for (const float distance : away) {
        CHECK(distance <= radius * 1.0001F);
      }
      // The four far corners are on its surface: any smaller and they would
      // be outside.
      for (std::size_t corner = 4; corner < 8; ++corner) {
        CHECK(away.at(corner) >= radius * 0.9999F);
      }
      // It is centred on the line straight ahead, no further than the far end.
      const glm::vec3 to_centre = glm::vec3{ball.centre} - looking.eye;
      const float ahead = glm::dot(to_centre, looking.ahead());
      CHECK(glm::length(to_centre - ahead * looking.ahead()) <= 1e-4F * farthest);
      CHECK(ahead <= farthest * 1.0001F);
      // And unless it sits on the far end, the near corners are on its
      // surface too, which is what makes it the smallest.
      if (ahead < farthest * 0.999F) {
        for (std::size_t corner = 0; corner < 4; ++corner) {
          CHECK(away.at(corner) >= radius * 0.9999F);
        }
      }
    }
  }
}

TEST_CASE("The ball round a stretch of a view is where the sums say", "[gfx][shadow]") {
  // A square view an eighth as tall as it is deep each side of the middle.
  // A corner is then the root of an eighth to the side for each unit ahead,
  // so between 2 and 4 the centre is at (2 + 4)(1 + 1/8)/2 = 3.375 and the
  // radius squared is (4 - 3.375)^2 + 16/8 = 2.390625.
  const Looking narrow{.half_tangent = 0.25F};
  const Ball between = ball_round(narrow.view(), 2.0F, 4.0F);
  CHECK(glm::distance(between.centre, glm::dvec3{0.0, 0.0, -3.375}) < 1e-5);
  CHECK(std::abs(between.radius - std::sqrt(2.390625)) < 1e-5);

  // A square view as tall as it is deep each side: a corner is root 2 to the
  // side for each unit ahead. Between 1 and 3 the sum puts the centre at
  // (1 + 3)(1 + 2)/2 = 6, beyond the far end, so the ball sits on the far
  // end and reaches its corners: a radius of 3 root 2.
  const Looking wide{.half_tangent = 1.0F};
  const Ball clamped = ball_round(wide.view(), 1.0F, 3.0F);
  CHECK(glm::distance(clamped.centre, glm::dvec3{0.0, 0.0, -3.0}) < 1e-5);
  CHECK(std::abs(clamped.radius - 3.0 * std::sqrt(2.0)) < 1e-5);
}

TEST_CASE("The ball does not depend on how the view's matrix is scaled", "[gfx][shadow]") {
  // The four numbers a matrix makes of a place are only ever used as
  // ratios, so a matrix multiplied through by anything above nothing draws
  // the same picture, and must be given the same ball.
  const Looking looking = cameras.at(1);
  const Ball ball = ball_round(looking.view(), 2.0F, 40.0F);
  for (const float by : {3.0F, 0.01F}) {
    CAPTURE(by);
    View scaled = looking.view();
    scaled.view_projection *= by;
    const Ball same = ball_round(scaled, 2.0F, 40.0F);
    CHECK(glm::distance(same.centre, ball.centre) <= 1e-4 * ball.radius);
    CHECK(std::abs(same.radius - ball.radius) <= 1e-5 * ball.radius);
  }
}

TEST_CASE("The ball stays the same size as the camera turns and moves", "[gfx][shadow]") {
  // The shadow map's pixels are a fixed share of the ball, so a ball that
  // changed size with the camera would make every shadow's edge swim.
  const Looking still{.half_tangent = 0.4F, .aspect = 1.6F};
  const double radius = ball_round(still.view(), 0.5F, 60.0F).radius;
  for (const glm::vec3 eye : {glm::vec3{0.0F}, glm::vec3{500.0F, 80.0F, -900.0F}}) {
    for (const glm::vec3 direction :
         {glm::vec3{1.0F, 0.0F, 0.0F}, glm::vec3{0.3F, -0.8F, 0.5F}, glm::vec3{-0.2F, 0.97F, 0.1F},
          glm::vec3{0.001F, -0.02F, -1.0F}}) {
      Looking turned = still;
      turned.eye = eye;
      turned.at = eye + direction;
      CAPTURE(eye.x, direction.x, direction.y);
      const Ball ball = ball_round(turned.view(), 0.5F, 60.0F);
      CHECK(std::abs(ball.radius - radius) <= 1e-5 * radius);
    }
  }
}

TEST_CASE("Far from the middle of the world the ball still holds what it is drawn round",
          "[gfx][shadow]") {
  // A thousand kilometres out a float is good to six centimetres, which is a
  // thirtieth of this ball. The ball is in doubles so that its centre is
  // not moved by being written down. The corners are worked out in doubles
  // here too: straight ahead is -Z, and a corner is 0.3 to each side for
  // every unit ahead.
  const Looking distant{
      .eye = {0.0F, 0.0F, 1.0e6F}, .at = {0.0F, 0.0F, 1.0e6F - 8.0F}, .half_tangent = 0.3F};
  const Ball ball = ball_round(distant.view(), 2.0F, 4.0F);
  // The half-tangent as the float it is, not as 0.3.
  const auto to_the_side = static_cast<double>(distant.half_tangent);
  for (const double distance : {2.0, 4.0}) {
    for (const double across : {-1.0, 1.0}) {
      for (const double down : {-1.0, 1.0}) {
        const glm::dvec3 corner =
            glm::dvec3{distant.eye} +
            distance * glm::dvec3{across * to_the_side, down * to_the_side, -1.0};
        CAPTURE(distance, across, down);
        CHECK(glm::distance(corner, ball.centre) <= ball.radius * (1.0 + 1e-6));
      }
    }
  }
  // And it is no bigger there than at the middle of the world.
  const Looking here{.half_tangent = 0.3F};
  const double radius = ball_round(here.view(), 2.0F, 4.0F).radius;
  CHECK(std::abs(ball.radius - radius) <= 1e-6 * radius);
  // The stretch may be as long as a float can say. In a square view as tall
  // as it is deep, the ball's radius is then root 2 times that, which is
  // more than a float can: one more thing the doubles are for.
  const Ball vast = ball_round(Looking{}.view(), 1.0F, 3.0e38F);
  CHECK(std::isfinite(vast.radius));
  CHECK(std::abs(vast.radius - 3.0e38 * std::sqrt(2.0)) < 1.0e33);
}

TEST_CASE("A view that is off-centre is given a ball that holds it", "[gfx][shadow]") {
  // The square view of the worked example, with what it sees pushed half its
  // width to one side: a place d ahead is on screen at (x / d + 0.5) across,
  // so the edges of the view are at x = -1.5 d and x = 0.5 d. The ball is
  // not the smallest for such a view, and is not claimed to be; it has to
  // hold all of it.
  View view = Looking{}.view();
  view.view_projection[2][0] = 0.5F;
  const Ball ball = ball_round(view, 1.0F, 3.0F);
  for (const double distance : {1.0, 3.0}) {
    for (const double across : {-1.5, 0.5}) {
      for (const double down : {-1.0, 1.0}) {
        const glm::dvec3 corner = distance * glm::dvec3{across, down, -1.0};
        CAPTURE(distance, across, down);
        CHECK(glm::distance(corner, ball.centre) <= ball.radius * (1.0 + 1e-6));
      }
    }
  }
}

TEST_CASE("A stretch of a view that makes no sense is refused", "[gfx][shadow]") {
  const View view = Looking{}.view();
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  const float endless = std::numeric_limits<float>::infinity();
  for (const auto &[nearest, farthest] :
       {std::pair{0.0F, 5.0F}, std::pair{-1.0F, 5.0F}, std::pair{5.0F, 5.0F}, std::pair{6.0F, 5.0F},
        std::pair{1.0F, endless}, std::pair{not_a_number, 5.0F}, std::pair{1.0F, not_a_number}}) {
    CAPTURE(nearest, farthest);
    CHECK_THROWS_WITH(ball_round(view, nearest, farthest), ContainsSubstring("0 < nearest"));
  }
  // A matrix that squashes the world flat cannot be turned back into it.
  CHECK_THROWS_AS(ball_round({.view_projection = glm::mat4{0.0F}}, 1.0F, 5.0F), Error);
  // A view with no perspective: its sight lines are parallel and do not
  // start from an eye.
  CHECK_THROWS_WITH(ball_round({.view_projection = glm::mat4{1.0F}}, 1.0F, 5.0F),
                    ContainsSubstring("perspective"));
  // And a perspective view with somebody else's eye.
  View elsewhere = view;
  elsewhere.eye = {3.0F, 0.0F, 0.0F};
  CHECK_THROWS_WITH(ball_round(elsewhere, 1.0F, 5.0F), ContainsSubstring("eye"));
  // A hundred kilometres out, an eye five metres from the matrix's own is
  // still somebody else's, and the matrix's own is still its own.
  const Looking distant{.eye = {100005.0F, 0.0F, 0.0F}, .at = {100005.0F, 0.0F, -1.0F}};
  View nearly = distant.view();
  CHECK_NOTHROW(ball_round(nearly, 1.0F, 3.0F));
  nearly.eye = {100000.0F, 0.0F, 0.0F};
  CHECK_THROWS_WITH(ball_round(nearly, 1.0F, 3.0F), ContainsSubstring("eye"));
}

TEST_CASE("The sun's view takes in the ball, and what stands between it and the sun",
          "[gfx][shadow]") {
  const std::array<glm::vec3, 5> suns{{
      {0.35F, 0.80F, 0.50F},
      {0.0F, 1.0F, 0.0F},
      {0.0F, -3.0F, 0.0F},
      {1.0F, 0.0F, 0.0F},
      // Just either side of where the sideways directions are made from
      // another axis.
      {0.1F, 0.99F, 0.1F},
  }};
  const std::array<Round, 3> balls{{
      {.centre = {0.0F, 0.0F, 0.0F}, .radius = 1.0F},
      {.centre = {123.4F, -56.7F, 890.1F}, .radius = 37.5F},
      {.centre = {-4000.0F, 300.0F, 2500.0F}, .radius = 400.0F},
  }};
  for (const glm::vec3 towards_sun : suns) {
    const glm::vec3 sunward = glm::normalize(towards_sun);
    for (const Round &ball : balls) {
      for (const float casters : {0.0F, 250.0F}) {
        CAPTURE(towards_sun.x, towards_sun.y, ball.radius, casters);
        const SunView sun = sun_view(ball.ball(), towards_sun, 1024, casters);
        // Places all over the ball's surface land on the map.
        for (int x = -1; x <= 1; ++x) {
          for (int y = -1; y <= 1; ++y) {
            for (int z = -1; z <= 1; ++z) {
              if (x == 0 && y == 0 && z == 0) {
                continue;
              }
              const glm::vec3 out = glm::normalize(glm::vec3{x, y, z});
              const glm::vec3 landed = on_map(sun, ball.centre + ball.radius * out);
              CHECK(std::abs(landed.x) <= 1.0F);
              CHECK(std::abs(landed.y) <= 1.0F);
              CHECK(landed.z >= -1e-4F);
              CHECK(landed.z <= 1.0F + 1e-4F);
            }
          }
        }
        // The side of the ball away from the sun is at depth 0, and depth 1
        // is as far beyond the sunward side as was asked for.
        const glm::vec3 far_side = ball.centre - ball.radius * sunward;
        const glm::vec3 near_side = ball.centre + (ball.radius + casters) * sunward;
        CHECK(std::abs(on_map(sun, far_side).z) < 1e-4F);
        CHECK(std::abs(on_map(sun, near_side).z - 1.0F) < 1e-4F);
        // The sun's rays run straight down the map: moving towards the sun
        // changes the depth and nothing else.
        const glm::vec3 moved =
            on_map(sun, ball.centre + 5.0F * sunward) - on_map(sun, ball.centre);
        CHECK(std::abs(moved.x) < 1e-4F);
        CHECK(std::abs(moved.y) < 1e-4F);
        CHECK(moved.z > 0.0F);
      }
    }
  }
}

TEST_CASE("One pixel of the map is the same width everywhere, and the size it says",
          "[gfx][shadow]") {
  const Round ball{.centre = {10.0F, 20.0F, 30.0F}, .radius = 50.0F};
  for (const std::uint32_t pixels : {8U, 512U, 2048U}) {
    CAPTURE(pixels);
    const SunView sun = sun_view(ball.ball(), {0.35F, 0.80F, 0.50F}, pixels, 100.0F);
    // The box is the ball and a pixel and a half more each side.
    const float count = static_cast<float>(pixels);
    CHECK(std::abs(sun.pixel - 2.0F * ball.radius / (count - 3.0F)) <= 1e-5F * sun.pixel);
    // The two directions across the map are at right angles to each other
    // and to the sun, and a step of one pixel's width along either moves a
    // place one pixel across the map: 2 / pixels, since the map is 2 wide.
    const glm::mat3 turn{sun.world_to_map};
    const glm::vec3 across = glm::row(turn, 0);
    const glm::vec3 along = glm::row(turn, 1);
    const glm::vec3 depth = glm::row(turn, 2);
    CHECK(std::abs(glm::dot(across, along)) < 1e-6F);
    CHECK(std::abs(glm::dot(across, depth)) < 1e-6F);
    CHECK(std::abs(glm::dot(along, depth)) < 1e-6F);
    CHECK(std::abs(glm::length(across) * sun.pixel - 2.0F / count) <= 1e-5F * 2.0F / count);
    CHECK(std::abs(glm::length(along) * sun.pixel - 2.0F / count) <= 1e-5F * 2.0F / count);
  }
}

TEST_CASE("The sun's view is the same way round as a camera's", "[gfx][shadow]") {
  // Which side of a triangle is its front is told from which way round its
  // corners run on the image. A map that was the mirror image of a camera's
  // picture would take every triangle's back for its front. So a camera
  // that looks along the sun's rays, from the sun, must see things the same
  // way round as the map does, whichever way up the two happen to be: two
  // steps that turn clockwise on one turn clockwise on the other. Which way
  // two steps turn is the sign of the determinant of the pair.
  for (const glm::vec3 towards_sun :
       {glm::vec3{0.35F, 0.80F, 0.50F}, glm::vec3{-1.0F, 0.1F, 0.0F}, glm::vec3{0.0F, 0.2F, -2.0F},
        glm::vec3{0.1F, 0.99F, 0.1F}, glm::vec3{0.3F, -0.6F, 0.2F}}) {
    CAPTURE(towards_sun.x, towards_sun.y, towards_sun.z);
    const Looking from_the_sun{.eye = 100.0F * towards_sun, .at = glm::vec3{0.0F}};
    const SunView sun = sun_view(Round{.radius = 3.0F}.ball(), towards_sun, 64, 1.0F);
    const glm::mat4 seen = from_the_sun.view().view_projection;
    const auto on_screen = [&](glm::vec3 place) {
      const glm::vec4 clip = seen * glm::vec4{place, 1.0F};
      return glm::vec2{clip} / clip.w;
    };
    // Two steps across the sun's rays.
    const glm::vec3 first = glm::normalize(glm::cross(towards_sun, glm::vec3{0.3F, 0.1F, 0.9F}));
    const glm::vec3 second = glm::normalize(glm::cross(towards_sun, first));
    const glm::mat2 by_camera{on_screen(first) - on_screen(glm::vec3{0.0F}),
                              on_screen(second) - on_screen(glm::vec3{0.0F})};
    const glm::mat2 by_map{glm::vec2{on_map(sun, first) - on_map(sun, glm::vec3{0.0F})},
                           glm::vec2{on_map(sun, second) - on_map(sun, glm::vec3{0.0F})}};
    REQUIRE(std::abs(glm::determinant(by_camera)) > 1e-8F);
    CHECK(glm::determinant(by_camera) * glm::determinant(by_map) > 0.0F);
  }
}

TEST_CASE("The sun's view moves over the world a whole pixel at a time", "[gfx][shadow]") {
  // A map that slid by part of a pixel would sample the scene at new places
  // every frame, and the edges of shadows would crawl. So wherever the ball
  // is, a place in the world lands a whole number of pixels from where it
  // landed for any other ball of that size.
  const glm::vec3 towards_sun{0.35F, 0.80F, 0.50F};
  const std::uint32_t pixels = 1024;
  const float radius = 40.0F;
  const glm::vec3 place{3.0F, 1.0F, -2.0F};
  const auto in_pixels = [&](glm::vec3 centre) {
    const SunView sun =
        sun_view(Round{.centre = centre, .radius = radius}.ball(), towards_sun, pixels, 50.0F);
    return glm::vec2{on_map(sun, place)} * (static_cast<float>(pixels) / 2.0F);
  };
  const glm::vec2 first = in_pixels({0.0F, 0.0F, 0.0F});
  for (const glm::vec3 centre :
       {glm::vec3{0.013F, 0.0F, 0.0F}, glm::vec3{0.4F, -0.3F, 0.77F},
        glm::vec3{5.123F, 9.87F, -3.3F}, glm::vec3{-17.001F, 2.5F, 30.49F}}) {
    CAPTURE(centre.x, centre.y, centre.z);
    const glm::vec2 moved = in_pixels(centre) - first;
    CHECK(std::abs(moved.x - std::round(moved.x)) < 0.01F);
    CHECK(std::abs(moved.y - std::round(moved.y)) < 0.01F);
    // And the ball's centre is never more than half a pixel from the
    // middle of its map.
    const SunView sun =
        sun_view(Round{.centre = centre, .radius = radius}.ball(), towards_sun, pixels, 50.0F);
    const glm::vec2 middle = glm::vec2{on_map(sun, centre)} * (static_cast<float>(pixels) / 2.0F);
    CHECK(std::abs(middle.x) <= 0.51F);
    CHECK(std::abs(middle.y) <= 0.51F);
  }
  // A ball that moves by less than half a pixel can leave the map where it was.
  const SunView here = sun_view(Round{.centre = {0.0F, 0.0F, 0.0F}, .radius = radius}.ball(),
                                towards_sun, pixels, 50.0F);
  const SunView nearly = sun_view(
      Round{.centre = 0.2F * here.pixel * glm::vec3{1.0F, 0.0F, 0.0F}, .radius = radius}.ball(),
      towards_sun, pixels, 50.0F);
  CHECK(glm::vec2{on_map(here, place)} == glm::vec2{on_map(nearly, place)});
}

TEST_CASE("The ball stays a whole pixel clear of the map's edge wherever the step puts it",
          "[gfx][shadow]") {
  // The step can put the middle of the map half a pixel from the middle of
  // the ball. Of the pixel and a half the map has to spare each side, a
  // whole one must be left: no less, or a lookup that reads a pixel's
  // neighbours could leave the map; and not much more, or the map's pixels
  // are being wasted on ground outside the ball.
  for (const std::uint32_t pixels : {8U, 64U}) {
    const float count = static_cast<float>(pixels);
    for (const glm::vec3 towards_sun :
         {glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{0.35F, 0.80F, 0.50F}}) {
      CAPTURE(pixels, towards_sun.x);
      float least = std::numeric_limits<float>::max();
      for (int step = 0; step < 400; ++step) {
        const Round ball{.centre = static_cast<float>(step) * glm::vec3{0.0137F, 0.0F, -0.0071F},
                         .radius = 3.0F};
        const SunView sun = sun_view(ball.ball(), towards_sun, pixels, 0.0F);
        const glm::mat3 turn{sun.world_to_map};
        for (const int row : {0, 1}) {
          // The two places on the ball that land furthest along this side
          // of the map.
          const glm::vec3 along = glm::normalize(glm::row(turn, row));
          for (const float way : {-1.0F, 1.0F}) {
            const float landed = on_map(sun, ball.centre + way * ball.radius * along)[row];
            // The map is 2 wide, so a pixel is 2 / pixels of it.
            least = std::min(least, (1.0F - std::abs(landed)) * count / 2.0F);
          }
        }
      }
      CHECK(least >= 1.0F - 1e-3F);
      CHECK(least < 1.05F);
    }
  }
}

TEST_CASE("A sun's view that makes no sense is refused", "[gfx][shadow]") {
  const Ball ball = Round{.centre = {0.0F, 0.0F, 0.0F}, .radius = 10.0F}.ball();
  const glm::vec3 sun{0.0F, 1.0F, 0.0F};
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK_THROWS_WITH(sun_view(ball, glm::vec3{0.0F}, 1024, 0.0F), ContainsSubstring("direction"));
  CHECK_THROWS_WITH(sun_view(ball, {not_a_number, 1.0F, 0.0F}, 1024, 0.0F),
                    ContainsSubstring("direction"));
  CHECK_THROWS_WITH(sun_view(Round{.radius = 0.0F}.ball(), sun, 1024, 0.0F),
                    ContainsSubstring("radius"));
  CHECK_THROWS_WITH(sun_view(Round{.radius = -2.0F}.ball(), sun, 1024, 0.0F),
                    ContainsSubstring("radius"));
  CHECK_THROWS_WITH(sun_view(Round{.radius = not_a_number}.ball(), sun, 1024, 0.0F),
                    ContainsSubstring("radius"));
  CHECK_THROWS_WITH(
      sun_view(Round{.centre = {not_a_number, 0.0F, 0.0F}, .radius = 1.0F}.ball(), sun, 1024, 0.0F),
      ContainsSubstring("radius"));
  CHECK_THROWS_WITH(sun_view(ball, sun, 7, 0.0F), ContainsSubstring("8 pixels"));
  CHECK_THROWS_WITH(sun_view(ball, sun, 1024, -1.0F), ContainsSubstring("towards the sun"));
  CHECK_THROWS_WITH(sun_view(ball, sun, 1024, not_a_number), ContainsSubstring("towards the sun"));
  // A ball in doubles can be more than the floats of a matrix can say: too
  // large, too small, or too far away.
  CHECK_THROWS_WITH(sun_view({.radius = 1.0e300}, sun, 1024, 0.0F), ContainsSubstring("floats"));
  CHECK_THROWS_WITH(sun_view({.radius = 1.0e-300}, sun, 1024, 0.0F), ContainsSubstring("floats"));
  CHECK_THROWS_WITH(sun_view({.centre = {1.0e300, 0.0, 0.0}, .radius = 1.0}, sun, 1024, 0.0F),
                    ContainsSubstring("floats"));
  // One so large that its pixel can still be said, with a map of so many,
  // but whose matrix has gone to nothing.
  CHECK_THROWS_WITH(sun_view({.radius = 1.0e46}, sun, 1'000'000'000, 0.0F),
                    ContainsSubstring("floats"));
}

TEST_CASE("A frame's values are told where the sun's maps are", "[gfx][shadow]") {
  const Looking looking{.eye = {3.0F, 12.0F, -2.0F}, .at = {9.0F, 4.0F, 5.0F}};
  std::vector<Cascade> maps =
      cascades(looking.view(), {.nearest = 0.1F, .farthest = 60.0F, .maps = 3, .first_ends = 5.0F},
               {0.35F, 0.80F, 0.50F}, 1024);
  REQUIRE(maps.size() == 3);
  // Each with a soft edge of a width of its own.
  maps[0].edge = 7;
  maps[1].edge = 3;
  maps[2].edge = 5;
  const glm::vec3 eye{4.0F, 9.0F, -3.0F};
  const FrameConstants plain = FrameConstants::from({.eye = eye}, Sun{});
  // A frame without shadows says so by having no maps.
  CHECK(plain.shadow.x == 0.0F);

  // The camera looks along a 2, 3, 6 line, which is 7 long.
  const glm::vec3 looks{4.0F, -6.0F, 12.0F};
  const FrameConstants told = shadowed(plain, looks, maps, 1024);
  // How many maps, how many pixels along a side of each, and the distances
  // between which shadows fade: the last fifth of what the last map reaches.
  CHECK(told.shadow.x == 3.0F);
  CHECK(told.shadow.y == 1024.0F);
  CHECK(std::abs(told.shadow.z - 48.0F) < 1e-4F);
  CHECK(told.shadow.w == 60.0F);
  // For each map: the sun's matrix, the width of a pixel in the world, and
  // the stretch of the view it covers.
  for (std::size_t map = 0; map < maps.size(); ++map) {
    CAPTURE(map);
    const auto which = static_cast<int>(map);
    CHECK(told.world_to_map.at(map) == maps[map].sun.world_to_map);
    CHECK(told.map_pixel[which] == maps[map].sun.pixel);
    CHECK(told.map_from[which] == maps[map].from);
    CHECK(told.map_to[which] == maps[map].to);
    CHECK(told.map_edge[which] == static_cast<float>(maps[map].edge));
  }
  // The map there is not is left as it was.
  CHECK(told.world_to_map.at(3) == plain.world_to_map.at(3));
  CHECK(told.map_pixel[3] == 0.0F);
  CHECK(told.map_edge[3] == 0.0F);
  // How far ahead of the eye a place is: nothing at the eye, 7 for a place
  // 7 along the line, and nothing more for a step to the side.
  const auto ahead_of = [&](glm::vec3 place) {
    return glm::dot(told.ahead, glm::vec4{place, 1.0F});
  };
  CHECK(std::abs(ahead_of(eye)) < 1e-5F);
  CHECK(std::abs(ahead_of(eye + glm::vec3{2.0F, -3.0F, 6.0F}) - 7.0F) < 1e-5F);
  CHECK(std::abs(ahead_of(eye + glm::vec3{2.0F, -3.0F, 6.0F} + glm::vec3{3.0F, 2.0F, 0.0F}) -
                 7.0F) < 1e-5F);
  CHECK(std::abs(glm::length(glm::vec3{told.ahead}) - 1.0F) < 1e-6F);
  // Nothing else is touched.
  CHECK(told.view_projection == plain.view_projection);
  CHECK(told.eye == plain.eye);
  CHECK(told.towards_sun == plain.towards_sun);
  CHECK(told.matt_light == plain.matt_light);

  // One map is told the same way.
  const FrameConstants one = shadowed(plain, looks, std::span{maps}.first(1), 512);
  CHECK(one.shadow.x == 1.0F);
  CHECK(one.shadow.y == 512.0F);
  CHECK(one.shadow.w == maps[0].to);

  // No maps, or more than the frame's values have room for, are refused.
  CHECK_THROWS_WITH(shadowed(plain, looks, {}, 1024), ContainsSubstring("1 to 4 maps"));
  const std::vector<Cascade> five(5, maps[0]);
  CHECK_THROWS_WITH(shadowed(plain, looks, five, 1024), ContainsSubstring("1 to 4 maps"));

  // So is a soft edge of a width there is not: an even number of pixels, or
  // fewer than three, or more than seven. Whichever map has it.
  for (const std::uint32_t edge : {0U, 1U, 2U, 4U, 6U, 8U, 9U}) {
    for (std::size_t map = 0; map < maps.size(); ++map) {
      CAPTURE(edge, map);
      std::vector<Cascade> odd = maps;
      odd[map].edge = edge;
      CHECK_THROWS_WITH(shadowed(plain, looks, odd, 1024), ContainsSubstring("3, 5 or 7"));
    }
  }

  // The direction may be of any length: one whose square is too small to be
  // a float, or too large, gives the same answer.
  for (const float scale : {1.0e-30F, 1.0e30F}) {
    CAPTURE(scale);
    const FrameConstants scaled = shadowed(plain, scale * glm::vec3{2.0F, -3.0F, 6.0F}, maps, 1024);
    CHECK(glm::distance(scaled.ahead, told.ahead) < 1e-5F);
  }
  // None at all is refused, and so is one that is not a number.
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float endless = std::numeric_limits<float>::infinity();
  for (const glm::vec3 none :
       {glm::vec3{0.0F}, glm::vec3{nan, 0.0F, 1.0F}, glm::vec3{0.0F, endless, 0.0F}}) {
    CHECK_THROWS_WITH(shadowed(plain, none, maps, 1024),
                      ContainsSubstring("which way the camera looks"));
  }
}

TEST_CASE("A view's sight line is the way its camera looks", "[gfx][shadow]") {
  for (const Looking &looking :
       {Looking{}, Looking{.eye = {3.0F, 40.0F, -7.0F}, .at = {20.0F, 31.0F, 9.0F}},
        Looking{.eye = {-2.8F, 3.6F, 10.5F},
                .at = {-2.8F, 0.8F, 0.0F},
                .half_tangent = 0.577F,
                .aspect = 16.0F / 9.0F}}) {
    const glm::vec3 line = sight_line(looking.view());
    CAPTURE(line.x, line.y, line.z);
    CHECK(glm::distance(line, looking.ahead()) < 1e-6F);
    // However the view's matrix is scaled.
    View scaled = looking.view();
    scaled.view_projection *= 37.0F;
    CHECK(glm::distance(sight_line(scaled), looking.ahead()) < 1e-6F);
  }
  // A view that is not a camera's has none.
  CHECK_THROWS_WITH(sight_line({}), ContainsSubstring("perspective view"));
}

TEST_CASE("Shadows asked for with nothing said are in four maps and reach 150 metres",
          "[gfx][shadow]") {
  // What a view gets that asks for shadows and no more (Shadows): the
  // sharpest map for the first 4 metres, and each after it 150 / 4 to the
  // power of a third times further, about 3.35.
  const std::vector<float> ends = cascade_ends({});
  REQUIRE(ends.size() == 4);
  CHECK(ends[0] == 4.0F);
  CHECK(std::abs(ends[1] - 13.39F) < 0.01F);
  CHECK(std::abs(ends[2] - 44.81F) < 0.01F);
  CHECK(ends[3] == 150.0F);
  // And their edges are asked to be ten centimetres soft.
  CHECK(Shadows{}.soft == 0.1F);
}

TEST_CASE("A shadow's edge is the fewest map pixels that are as wide as was asked, from 3 to 7",
          "[gfx][shadow]") {
  // Pixels an eighth of a metre across, so that every width is a number a
  // float holds exactly: three are 0.375 m, five 0.625 and seven 0.875.
  const float pixel = 0.125F;
  const auto just_over = [](float width) { return std::nextafter(width, 10.0F); };
  CHECK(edge_pixels(0.0F, pixel) == 3);
  CHECK(edge_pixels(0.2F, pixel) == 3);
  CHECK(edge_pixels(0.375F, pixel) == 3);
  CHECK(edge_pixels(just_over(0.375F), pixel) == 5);
  CHECK(edge_pixels(0.5F, pixel) == 5);
  CHECK(edge_pixels(0.625F, pixel) == 5);
  CHECK(edge_pixels(just_over(0.625F), pixel) == 7);
  CHECK(edge_pixels(0.875F, pixel) == 7);
  // Wider than any there is: the widest.
  CHECK(edge_pixels(just_over(0.875F), pixel) == 7);
  CHECK(edge_pixels(1000.0F, pixel) == 7);
  // The same width is fewer of a coarse map's pixels and more of a fine
  // one's.
  CHECK(edge_pixels(0.1F, 0.17F) == 3);
  CHECK(edge_pixels(0.1F, 0.024F) == 5);
  CHECK(edge_pixels(0.1F, 0.009F) == 7);

  // A width below nothing, or that is not a number, is refused, and so are
  // pixels of no size.
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float endless = std::numeric_limits<float>::infinity();
  for (const float soft : {-0.01F, nan, endless, -endless}) {
    CAPTURE(soft);
    CHECK_THROWS_WITH(edge_pixels(soft, pixel), ContainsSubstring("metres wide"));
  }
  for (const float across : {0.0F, -0.125F, nan, endless}) {
    CAPTURE(across);
    CHECK_THROWS_WITH(edge_pixels(0.1F, across), ContainsSubstring("metres across"));
  }
}

TEST_CASE("Each of a view's shadow maps has edges as wide as was asked, in its own pixels",
          "[gfx][shadow]") {
  // A camera's usual view: 60 degrees from the bottom to the top, 16 to 9.
  const Looking looking{.eye = {3.0F, 40.0F, -7.0F},
                        .at = {20.0F, 31.0F, 9.0F},
                        .half_tangent = 0.577F,
                        .aspect = 16.0F / 9.0F};
  const glm::vec3 sun{0.35F, 0.80F, 0.50F};
  // With nothing said: four maps, here of 4096 pixels, whose pixels come out
  // about 2.3 millimetres across, then 8, 26 and 86. Edges ten centimetres
  // wide are more than seven of the first map's pixels or the second's, so
  // those get the widest there is; five of the third's, at 13 centimetres;
  // and three of the last's.
  const std::vector<Cascade> usual = cascades(looking.view(), {}, sun, 4096);
  REQUIRE(usual.size() == 4);
  CHECK(usual[0].sun.pixel > 0.0020F);
  CHECK(usual[0].sun.pixel < 0.0026F);
  CHECK(usual[1].sun.pixel > 0.0070F);
  CHECK(usual[1].sun.pixel < 0.0085F);
  CHECK(usual[2].sun.pixel > 0.0240F);
  CHECK(usual[2].sun.pixel < 0.0290F);
  CHECK(usual[3].sun.pixel > 0.0340F);
  CHECK(usual[0].edge == 7);
  CHECK(usual[1].edge == 7);
  CHECK(usual[2].edge == 5);
  CHECK(usual[3].edge == 3);
  // Each is what its own pixels make of the width, whatever the width.
  for (const float soft : {0.0F, 0.03F, 0.1F, 0.25F, 0.6F, 50.0F}) {
    const std::vector<Cascade> maps = cascades(looking.view(), {.soft = soft}, sun, 2048);
    REQUIRE(maps.size() == 4);
    for (std::size_t map = 0; map < maps.size(); ++map) {
      CAPTURE(soft, map);
      CHECK(maps[map].edge == edge_pixels(soft, maps[map].sun.pixel));
    }
    // None asked for is the narrowest everywhere, and one wider than any
    // map can make is the widest everywhere.
    if (soft == 0.0F) {
      CHECK(maps[0].edge == 3);
    }
    if (soft == 50.0F) {
      CHECK(maps[3].edge == 7);
    }
  }
  // A width that makes no sense is refused.
  CHECK_THROWS_WITH(cascades(looking.view(), {.soft = -1.0F}, sun, 2048),
                    ContainsSubstring("metres wide"));
}

TEST_CASE("One shadow map stops where shadows do", "[gfx][shadow]") {
  // Where the first of several would stop is not looked at, even if it
  // makes no sense for several.
  CHECK(cascade_ends({.farthest = 30.0F, .maps = 1}) == std::vector{30.0F});
  CHECK(cascade_ends({.farthest = 30.0F, .maps = 1, .first_ends = 500.0F}) == std::vector{30.0F});
}

TEST_CASE("Several shadow maps stop at distances that grow by the same multiple", "[gfx][shadow]") {
  // From 8 to 512 is 64 times, which in three steps is 4 times a step.
  const std::vector<float> four =
      cascade_ends({.nearest = 0.1F, .farthest = 512.0F, .maps = 4, .first_ends = 8.0F});
  REQUIRE(four.size() == 4);
  CHECK(four[0] == 8.0F);
  CHECK(std::abs(four[1] - 32.0F) < 1e-3F);
  CHECK(std::abs(four[2] - 128.0F) < 1e-2F);
  CHECK(four[3] == 512.0F);

  // Two maps: the first end and the last, and nothing to work out.
  CHECK(cascade_ends({.farthest = 60.0F, .maps = 2, .first_ends = 5.0F}) ==
        std::vector{5.0F, 60.0F});

  // Any number, any distances: the first and last are the ones given, to
  // the last digit, and each step is the same multiple.
  for (const std::uint32_t maps : {2U, 3U, 4U}) {
    for (const float farthest : {31.0F, 150.0F, 2000.0F}) {
      for (const float first_ends : {0.5F, 10.0F, 30.0F}) {
        CAPTURE(maps, farthest, first_ends);
        const std::vector<float> ends =
            cascade_ends({.farthest = farthest, .maps = maps, .first_ends = first_ends});
        REQUIRE(ends.size() == maps);
        CHECK(ends.front() == first_ends);
        CHECK(ends.back() == farthest);
        const double step =
            std::pow(static_cast<double>(farthest) / static_cast<double>(first_ends),
                     1.0 / static_cast<double>(maps - 1));
        for (std::size_t map = 1; map < ends.size(); ++map) {
          CHECK(ends[map] > ends[map - 1]);
          const double grew = static_cast<double>(ends[map]) / static_cast<double>(ends[map - 1]);
          CHECK(std::abs(grew - step) < 1e-4 * step);
        }
      }
    }
  }
}

TEST_CASE("Shadow maps that make no sense are refused", "[gfx][shadow]") {
  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float endless = std::numeric_limits<float>::infinity();
  CHECK_THROWS_WITH(cascade_ends({.maps = 0}), ContainsSubstring("1 to 4 maps"));
  CHECK_THROWS_WITH(cascade_ends({.maps = 5}), ContainsSubstring("1 to 4 maps"));
  for (const Shadows &stretch :
       {Shadows{.nearest = 0.0F}, Shadows{.nearest = 400.0F}, Shadows{.nearest = nan},
        Shadows{.farthest = nan}, Shadows{.farthest = endless}}) {
    CAPTURE(stretch.nearest, stretch.farthest);
    CHECK_THROWS_WITH(cascade_ends(stretch), ContainsSubstring("0 < nearest < farthest"));
  }
  for (const float overlap : {-0.1F, 1.0F, 3.0F, nan}) {
    CAPTURE(overlap);
    CHECK_THROWS_WITH(cascade_ends({.maps = 2, .overlap = overlap}),
                      ContainsSubstring("overlaps the next"));
    // Even for one map, which has no next: a number that makes no sense is
    // caught where it is given, not when a second map is turned on.
    CHECK_THROWS_WITH(cascade_ends({.overlap = overlap}), ContainsSubstring("overlaps the next"));
  }
  // The first of several must stop inside the stretch.
  for (const float first_ends : {0.1F, 0.05F, 30.0F, 31.0F, nan}) {
    CAPTURE(first_ends);
    CHECK_THROWS_WITH(
        cascade_ends({.nearest = 0.1F, .farthest = 30.0F, .maps = 3, .first_ends = first_ends}),
        ContainsSubstring("must stop between"));
  }
}

namespace {

// Checks the four maps of one camera's shadows.
void covers(const Looking &looking) {
  const glm::vec3 towards_sun{0.35F, 0.80F, 0.50F};
  const std::uint32_t pixels = 1024;
  const Shadows shadows{
      .nearest = 0.1F, .farthest = 400.0F, .casters = 150.0F, .maps = 4, .first_ends = 6.0F};
  const std::vector<Cascade> maps = cascades(looking.view(), shadows, towards_sun, pixels);
  const std::vector<float> ends = cascade_ends(shadows);
  REQUIRE(maps.size() == 4);

  // The first starts at the nearest shadow and the last stops at the
  // farthest. Each stops where cascade_ends says, and the next has started
  // a fifth of that distance before.
  CHECK(maps.front().from == shadows.nearest);
  CHECK(maps.back().to == shadows.farthest);
  for (std::size_t map = 0; map < maps.size(); ++map) {
    CAPTURE(map);
    CHECK(maps[map].to == ends[map]);
    if (map > 0) {
      CHECK(std::abs(maps[map].from - 0.8F * maps[map - 1].to) < 1e-4F * maps[map].from);
      CHECK(maps[map].from < maps[map - 1].to);
      // Covering more ground with the same pixels, each is coarser.
      CHECK(maps[map].sun.pixel > maps[map - 1].sun.pixel);
    }
    // Its view is the sun's view of the ball round its own stretch.
    const SunView alone = sun_view(ball_round(looking.view(), maps[map].from, maps[map].to),
                                   towards_sun, pixels, shadows.casters);
    CHECK(maps[map].sun.world_to_map == alone.world_to_map);
    CHECK(maps[map].sun.pixel == alone.pixel);
    // And every corner of that stretch of the view is on its map.
    for (const float distance : {maps[map].from, maps[map].to}) {
      for (const float across : {-1.0F, 1.0F}) {
        for (const float down : {-1.0F, 1.0F}) {
          const glm::vec4 on_map =
              maps[map].sun.world_to_map * glm::vec4{looking.corner(distance, across, down), 1.0F};
          CHECK(std::abs(on_map.x) < 1.0F);
          CHECK(std::abs(on_map.y) < 1.0F);
          CHECK(on_map.z > 0.0F);
          CHECK(on_map.z < 1.0F);
        }
      }
    }
  }
}

} // namespace

TEST_CASE("A view's shadow maps cover it from the nearest shadow to the farthest, overlapping",
          "[gfx][shadow]") {
  // A camera's usual wide view, and a narrow one. Round a wide view the ball
  // is as large wherever the stretch starts, since its far corners decide
  // it. Round a narrow one the start counts, and a map that covered more
  // than its own stretch would be seen to.
  const Looking wide{.eye = {3.0F, 40.0F, -7.0F},
                     .at = {20.0F, 31.0F, 9.0F},
                     .half_tangent = 0.577F,
                     .aspect = 16.0F / 9.0F};
  const Looking narrow{
      .eye = {3.0F, 40.0F, -7.0F}, .at = {20.0F, 31.0F, 9.0F}, .half_tangent = 0.2F};
  REQUIRE(ball_round(narrow.view(), 100.0F, 400.0F).radius <
          0.9 * ball_round(narrow.view(), 0.1F, 400.0F).radius);
  for (const Looking &looking : {wide, narrow}) {
    CAPTURE(looking.half_tangent);
    covers(looking);
  }
}

TEST_CASE("Shadow maps that would stop at the same distance are refused", "[gfx][shadow]") {
  const Looking looking{.eye = {-2.8F, 3.6F, 10.5F}, .at = {-2.8F, 0.8F, 0.0F}};
  const glm::vec3 towards_sun{-0.74F, 0.62F, 0.27F};
  // The last end is the very next float after the first. Two maps can stop
  // at the two of them; four have nowhere between to stop.
  const float next = std::nextafter(8.0F, 9.0F);
  for (const float overlap : {0.0F, 0.2F}) {
    CAPTURE(overlap);
    const Shadows two{.farthest = next, .maps = 2, .first_ends = 8.0F, .overlap = overlap};
    CHECK(cascade_ends(two) == std::vector{8.0F, next});
    for (const std::uint32_t maps : {3U, 4U}) {
      CAPTURE(maps);
      const Shadows crowded{.farthest = next, .maps = maps, .first_ends = 8.0F, .overlap = overlap};
      CHECK_THROWS_WITH(cascade_ends(crowded), ContainsSubstring("cannot be told apart"));
      CHECK_THROWS_WITH(cascades(looking.view(), crowded, towards_sun, 2048),
                        ContainsSubstring("cannot be told apart"));
    }
  }
  // With one float more of room, three floats for four maps, the first two
  // stop apart and it is the second and third that would stop together.
  const float third = std::nextafter(next, 9.0F);
  CHECK(cascade_ends({.farthest = third, .maps = 3, .first_ends = 8.0F}) ==
        std::vector{8.0F, next, third});
  CHECK_THROWS_WITH(cascade_ends({.farthest = third, .maps = 4, .first_ends = 8.0F}),
                    ContainsSubstring("cannot be told apart"));
  // Just enough room is enough: four maps, the four floats from 8 up. The
  // first and last are exact and each stops beyond the one before.
  const float last = std::nextafter(third, 9.0F);
  const std::vector<float> tight =
      cascade_ends({.farthest = last, .maps = 4, .first_ends = 8.0F, .overlap = 0.0F});
  REQUIRE(tight.size() == 4);
  CHECK(tight.front() == 8.0F);
  CHECK(tight.back() == last);
  for (std::size_t map = 1; map < tight.size(); ++map) {
    CAPTURE(map);
    CHECK(tight[map] > tight[map - 1]);
  }
  // A division with room to spare is as it was.
  CHECK(cascade_ends({.farthest = 512.0F, .maps = 4, .first_ends = 8.0F, .overlap = 0.0F}) ==
        std::vector{8.0F, 32.0F, 128.0F, 512.0F});
}

TEST_CASE("One shadow map for a view is the map of its whole stretch", "[gfx][shadow]") {
  const Looking looking{.eye = {-2.8F, 3.6F, 10.5F}, .at = {-2.8F, 0.8F, 0.0F}};
  const glm::vec3 towards_sun{-0.74F, 0.62F, 0.27F};
  const Shadows shadows{.nearest = 0.1F, .farthest = 30.0F, .maps = 1};
  const std::vector<Cascade> maps = cascades(looking.view(), shadows, towards_sun, 2048);
  REQUIRE(maps.size() == 1);
  CHECK(maps[0].from == 0.1F);
  CHECK(maps[0].to == 30.0F);
  const SunView whole =
      sun_view(ball_round(looking.view(), 0.1F, 30.0F), towards_sun, 2048, shadows.casters);
  CHECK(maps[0].sun.world_to_map == whole.world_to_map);
  CHECK(maps[0].sun.pixel == whole.pixel);

  // A stretch so short that the next map would start before the nearest
  // shadow starts there instead.
  const std::vector<Cascade> close =
      cascades(looking.view(), {.nearest = 0.1F, .farthest = 30.0F, .maps = 2, .first_ends = 0.11F},
               towards_sun, 2048);
  REQUIRE(close.size() == 2);
  CHECK(close[1].from == 0.1F);
}
