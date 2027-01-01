#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.demo;
import airship.gfx;
import airship.sim;

using namespace airship;
using Catch::Approx;

namespace {

demo::Crates two_crates() {
  return {.items = {4, 7}, .crate = {.size = glm::vec3{2.0F}, .mass = 2400.0F}};
}

} // namespace

TEST_CASE("Crates are kept out of sight until they are let go", "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  REQUIRE(dropped.size() == 2);
  CHECK(dropped.item(0) == 4);
  CHECK(dropped.item(1) == 7);
  CHECK_FALSE(dropped.out(0));
  CHECK(dropped.placement(0) == demo::crate_parked());
  // Far under any sea.
  CHECK(demo::crate_parked()[3].y < gfx::Sea::lowest_level - 1000.0F);
  // Time passing moves nothing that is not out.
  dropped.move_to(0.0, {}, 0.0F);
  dropped.move_to(0.5, {}, 0.0F);
  CHECK(dropped.placement(1) == demo::crate_parked());
  // A scene with none has nothing to let go, and letting go does nothing.
  demo::Dropped none;
  none.drop({.at = {0.0F, 50.0F, 0.0F}}, 0.0);
  none.move_to(1.0, {}, 0.0F);
  CHECK(none.size() == 0);
}

TEST_CASE("A crate let go falls from where it was, the scene's own size and weight",
          "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  dropped.move_to(10.0, {}, 0.0F);
  const glm::vec3 from{30.0F, 80.0F, -20.0F};
  dropped.drop({.size = glm::vec3{9.0F}, .mass = 1.0F, .at = from, .velocity = {5.0F, 0.0F, 0.0F}},
               10.0);
  REQUIRE(dropped.out(0));
  CHECK_FALSE(dropped.out(1));
  CHECK(dropped.box(0).size == glm::vec3{2.0F});
  CHECK(dropped.box(0).mass == 2400.0F);
  // Drawn where it was let go, at its own size.
  CHECK(dropped.placement(0) == demo::placement_of(dropped.box(0)));
  CHECK(glm::vec3{dropped.placement(0)[3]} == from);

  // A second later it has fallen about five metres and gone five east.
  for (int frame = 1; frame <= 60; ++frame) {
    dropped.move_to(10.0 + frame / 60.0, {}, 0.0F);
  }
  const sim::Box &fallen = dropped.box(0);
  CHECK(fallen.at.y == Approx(80.0F - 4.9F).margin(0.3));
  CHECK(fallen.at.x == Approx(35.0F).margin(0.3));
  // The other is still parked.
  CHECK(dropped.placement(1) == demo::crate_parked());
}

TEST_CASE("A crate let go over the sea ends up afloat", "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  dropped.drop({.at = {0.0F, 12.0F, 0.0F}}, 0.0);
  for (int frame = 1; frame <= 60 * 30; ++frame) {
    dropped.move_to(frame / 60.0, {}, 0.0F);
  }
  // 2400 kg in 8 cubic metres floats with three tenths of itself under
  // water: its middle is 0.4 m above the surface, give or take its bobbing.
  CHECK(dropped.box(0).at.y == Approx(0.4F).margin(0.25));
  CHECK(glm::length(dropped.box(0).velocity) < 0.5F);
}

TEST_CASE("When every crate is out the oldest is let go again", "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  dropped.drop({.at = {1.0F, 50.0F, 0.0F}}, 0.0);
  dropped.drop({.at = {2.0F, 50.0F, 0.0F}}, 0.0);
  CHECK(dropped.box(0).at.x == 1.0F);
  CHECK(dropped.box(1).at.x == 2.0F);
  dropped.drop({.at = {3.0F, 50.0F, 0.0F}}, 0.0);
  CHECK(dropped.box(0).at.x == 3.0F);
  CHECK(dropped.box(1).at.x == 2.0F);
}

TEST_CASE("Crates carry on from where they are when the clock jumps", "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  dropped.drop({.at = {0.0F, 500.0F, 0.0F}}, 0.0);
  dropped.move_to(0.5, {}, 0.0F);
  const glm::vec3 after_half = dropped.box(0).at;
  CHECK(after_half.y < 500.0F);
  // An hour on at once, or back to the start: it is not stepped through the
  // gap, and is where it was.
  dropped.move_to(3600.0, {}, 0.0F);
  CHECK(dropped.box(0).at == after_half);
  dropped.move_to(0.0, {}, 0.0F);
  CHECK(dropped.box(0).at == after_half);
  // And falls on from there.
  dropped.move_to(0.5, {}, 0.0F);
  CHECK(dropped.box(0).at.y < after_half.y);
}

TEST_CASE("Between two steps a crate is drawn between where they had it", "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  dropped.drop({.at = {0.0F, 100.0F, 0.0F}, .velocity = {60.0F, 0.0F, 0.0F}}, 0.0);
  // Two and a half steps: the crate has taken two, and is drawn half way
  // from the first to the second.
  dropped.move_to(2.5 / 60.0, {}, 0.0F);
  const glm::mat4 drawn = dropped.placement(0);
  CHECK(drawn[3].x == Approx(1.5F).margin(0.01));
  CHECK(dropped.box(0).at.x == Approx(2.0F).margin(0.01));
}
