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
