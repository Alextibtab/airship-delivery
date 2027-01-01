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

TEST_CASE("A crate falling into the sea makes one splash, where and when it goes in",
          "[demo][dropped]") {
  demo::Dropped dropped{two_crates()};
  // From 20 m up, going east at 5 m a second: it meets the sea two seconds
  // on, about 10 m east, at about 20 m a second.
  dropped.drop({.at = {0.0F, 21.0F, 0.0F}, .velocity = {5.0F, 0.0F, 0.0F}}, 100.0);
  dropped.move_to(100.0, {}, 0.0F);
  for (int frame = 1; frame <= 60; ++frame) {
    dropped.move_to(100.0 + frame / 60.0, {}, 0.0F);
  }
  CHECK(dropped.splashes().empty());
  for (int frame = 61; frame <= 60 * 20; ++frame) {
    dropped.move_to(100.0 + frame / 60.0, {}, 0.0F);
  }
  // One, however the crate bobs afterwards.
  REQUIRE(dropped.splashes().size() == 1);
  const demo::Splash splash = dropped.splashes()[0];
  CHECK(splash.seconds == Approx(102.0).margin(0.1));
  CHECK(splash.at.x == Approx(10.0F).margin(0.5));
  CHECK(splash.at.y == Approx(0.0F).margin(0.01));
  // Bigger than the crate is wide, and no more than two and a half times.
  CHECK(splash.size > 2.0F);
  CHECK(splash.size <= 5.0F);
}

TEST_CASE("A crate set down gently makes no splash, and only the newest splashes are kept",
          "[demo][dropped]") {
  demo::Dropped gentle{two_crates()};
  gentle.drop({.at = {0.0F, 1.2F, 0.0F}}, 0.0);
  for (int frame = 0; frame <= 60 * 10; ++frame) {
    gentle.move_to(frame / 60.0, {}, 0.0F);
  }
  CHECK(gentle.splashes().empty());

  // The size goes with the speed, between one width and two and a half.
  const sim::Box crate{.size = glm::vec3{2.0F}};
  CHECK(demo::splash_size(crate, demo::gentlest_splash) == Approx(2.0F));
  CHECK(demo::splash_size(crate, 40.0F) == Approx(5.0F));
  CHECK(demo::splash_size(crate, 400.0F) == Approx(5.0F));
  CHECK(demo::splash_size(crate, 20.0F) > demo::splash_size(crate, 10.0F));

  // Twelve crates in, one after another: the last eight splashes are kept.
  demo::Dropped many{two_crates()};
  many.move_to(0.0, {}, 0.0F);
  int frame = 0;
  for (int crate_number = 0; crate_number < 12; ++crate_number) {
    many.drop({.at = {10.0F * static_cast<float>(crate_number), 6.0F, 0.0F}}, frame / 60.0);
    for (int wait = 0; wait < 120; ++wait) {
      many.move_to(++frame / 60.0, {}, 0.0F);
    }
  }
  REQUIRE(many.splashes().size() == demo::splashes_kept);
  CHECK(many.splashes().front().at.x == Approx(40.0F));
  CHECK(many.splashes().back().at.x == Approx(110.0F));
}

TEST_CASE("A frame is told how old each splash is, the newest first", "[demo][dropped]") {
  const std::array splashes{
      demo::Splash{.at = {1.0F, 2.0F}, .seconds = 90000.0, .size = 3.0F},
      demo::Splash{.at = {5.0F, 6.0F}, .seconds = 90003.0, .size = 2.0F},
      demo::Splash{.at = {7.0F, 8.0F}, .seconds = 90004.5, .size = 1.0F},
  };
  // At 90004: the first is four seconds old, the second one, and the third
  // is still to come.
  const std::vector<gfx::SeaSplash> drawn = demo::splashes_drawn(splashes, 90004.0);
  REQUIRE(drawn.size() == 2);
  CHECK(drawn[0].at == glm::vec2{5.0F, 6.0F});
  CHECK(drawn[0].age == Approx(1.0F));
  CHECK(drawn[0].size == 2.0F);
  CHECK(drawn[1].age == Approx(4.0F));
  // Once one has had its time it is left out.
  STATIC_CHECK(gfx::sea_splash_lasts == 6.0F);
  CHECK(demo::splashes_drawn(splashes, 90006.5).size() == 2);
  CHECK(demo::splashes_drawn(splashes, 90100.0).empty());
}
