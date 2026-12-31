#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.sim;

using namespace airship::sim;
using Catch::Approx;

namespace {

// The game's fixed step.
constexpr float step = 1.0F / 60.0F;

// A sea with no waves.
constexpr std::span<const Wave> calm{};

// A raft: wide and low, a quarter the weight of the water it would push
// aside wholly under. A shape like this floats flat. (A cube between a fifth
// and four fifths of water's weight does not: it settles corner up, as a
// real one does.)
constexpr Box raft{.size = {2.0F, 0.4F, 2.0F}, .mass = 400.0F};

// Moves a box on through `seconds` of the sea's time, a step at a time, and
// says when it ended.
double run(Box &box, std::span<const Wave> waves, float level, double from, double seconds) {
  const int steps = static_cast<int>(std::lround(seconds / static_cast<double>(step)));
  for (int taken = 0; taken < steps; ++taken) {
    move(box, waves, level, from + static_cast<double>(taken) * static_cast<double>(step), step);
  }
  return from + static_cast<double>(steps) * static_cast<double>(step);
}

// Which way the box's own top faces, in the world.
glm::vec3 top_of(const Box &box) {
  return box.turned * glm::vec3{0.0F, 1.0F, 0.0F};
}

bool all_numbers(const Box &box) {
  const auto finite = [](glm::vec3 numbers) {
    return std::isfinite(numbers.x) && std::isfinite(numbers.y) && std::isfinite(numbers.z);
  };
  return finite(box.at) && finite(box.velocity) && finite(box.spin) &&
         std::isfinite(box.turned.w) && finite({box.turned.x, box.turned.y, box.turned.z});
}

} // namespace

TEST_CASE("Clear of the sea a box falls as anything does", "[sim][floating]") {
  Box box = raft;
  box.at = {3.0F, 100.0F, -2.0F};
  run(box, calm, 0.0F, 0.0, 1.0);
  // A second of falling: 9.81 m/s, and half that many metres.
  CHECK(box.velocity.y == Approx(-9.81).margin(1e-3));
  CHECK(box.velocity.x == 0.0F);
  CHECK(box.velocity.z == 0.0F);
  // Sixty steps and not endlessly many small ones, which puts it a twelfth
  // of a metre lower than the formula.
  CHECK(box.at.y == Approx(100.0 - 0.5 * 9.81).margin(0.1));
  CHECK(box.at.x == 3.0F);
  CHECK(box.at.z == -2.0F);
  CHECK(glm::length(box.spin) == 0.0F);
  CHECK(share_under(box, calm, 0.0F, 1.0) == 0.0F);
}

TEST_CASE("At rest on a calm sea a box has pushed aside its own weight of water",
          "[sim][floating]") {
  // Wherever the calm sea lies.
  for (const float level : {0.0F, -3.0F, 250.0F}) {
    CAPTURE(level);
    Box box = raft;
    box.at = {0.0F, level + 0.5F, 0.0F};
    run(box, calm, level, 0.0, 30.0);
    CHECK(glm::length(box.velocity) < 1e-3F);
    CHECK(glm::length(box.spin) < 1e-3F);
    // 400 kg is 0.4 cubic metres of water, a quarter of the raft: with 4
    // square metres of bottom, it sits 10 cm deep.
    CHECK(share_under(box, calm, level, 30.0) == Approx(0.25).margin(0.002));
    CHECK(box.at.y - 0.2F == Approx(level - 0.1F).margin(0.002));
    CHECK(top_of(box).y > 0.9999F);
  }
}

TEST_CASE("A box heavier than its size of water sinks, and no faster than the water lets it",
          "[sim][floating]") {
  // A cubic metre weighing a tonne and a half.
  Box box{.size = glm::vec3{1.0F}, .mass = 1500.0F, .at = {0.0F, -2.0F, 0.0F}};
  run(box, calm, 0.0F, 0.0, 10.0);
  CHECK(share_under(box, calm, 0.0F, 10.0) == 1.0F);
  CHECK(box.at.y < -15.0F);
  // Half a tonne more than the water holds up pulls it down. Two things
  // hold it back: the water's steady grip on a tonne of water pushed aside,
  // lost in `water_slows_in` seconds, and the shove of a front of one
  // square metre through water, which grows with the square of the speed.
  // They are even with the pull at the speed that solves
  //   blunt * speed^2 + steady * speed = pull.
  const double pull = 500.0 * gravity;
  const double steady = 1000.0 / static_cast<double>(water_slows_in);
  const double blunt = 0.5 * 1000.0 * static_cast<double>(bluntness) * 1.0;
  const double sinking =
      (-steady + std::sqrt(steady * steady + 4.0 * blunt * pull)) / (2.0 * blunt);
  CHECK(sinking == Approx(1.88).margin(0.01));
  CHECK(box.velocity.y == Approx(-sinking).epsilon(0.001));
}

TEST_CASE("Dropped from a height, a box goes under, comes up and floats", "[sim][floating]") {
  Box box = raft;
  box.at = {0.0F, 20.0F, 0.0F};
  float deepest = 100.0F;
  float most_under = 0.0F;
  float highest_after = -100.0F;
  bool wet = false;
  double now = 0.0;
  for (int taken = 0; taken < 60 * 40; ++taken) {
    move(box, calm, 0.0F, now, step);
    now += static_cast<double>(step);
    REQUIRE(all_numbers(box));
    const float under = share_under(box, calm, 0.0F, now);
    most_under = std::max(most_under, under);
    deepest = std::min(deepest, box.at.y);
    if (wet && under == 0.0F) {
      highest_after = std::max(highest_after, box.at.y);
    }
    wet = wet || under > 0.0F;
  }
  // It hit the water at nearly 20 m/s and went right under.
  CHECK(most_under == 1.0F);
  CHECK(deepest < -0.5F);
  // It came right back out, as a light thing pushed under does (its middle
  // 20 cm up is its bottom at the water), but no higher than a tenth of
  // what it fell.
  CHECK(highest_after > 0.2F);
  CHECK(highest_after < 2.0F);
  // And ended as a raft set down gently does.
  CHECK(glm::length(box.velocity) < 1e-3F);
  CHECK(share_under(box, calm, 0.0F, now) == Approx(0.25).margin(0.002));
  CHECK(top_of(box).y > 0.9999F);
}

TEST_CASE("A box turned on its side is as far under as the same box made that way round",
          "[sim][floating]") {
  // The raft stood on its edge by a quarter turn, and a box made tall and
  // thin to begin with: the same shape in the same place, so the same share
  // of each is under water at every height.
  Box turned = raft;
  turned.turned = glm::angleAxis(glm::radians(90.0F), glm::vec3{0.0F, 0.0F, 1.0F});
  Box made{.size = {0.4F, 2.0F, 2.0F}, .mass = 400.0F};
  for (int tenths = -13; tenths <= 13; ++tenths) {
    const float height = 0.1F * static_cast<float>(tenths);
    CAPTURE(height);
    turned.at.y = height;
    made.at.y = height;
    const float under = share_under(made, calm, 0.0F, 0.0);
    CHECK(share_under(turned, calm, 0.0F, 0.0) == Approx(under).margin(1e-4));
    // 2 m tall, so half of it is under with its middle at the water, and
    // a tenth more for every 20 cm lower.
    CHECK(under == Approx(std::clamp(0.5F - height / 2.0F, 0.0F, 1.0F)).margin(1e-4));
  }
  // However a box is turned, the lower it is the more of it is under, from
  // none to all.
  Box box{.size = {1.2F, 0.8F, 0.6F}, .mass = 200.0F};
  box.turned = glm::angleAxis(1.1F, glm::normalize(glm::vec3{0.3F, 0.5F, 1.0F}));
  float before = 0.0F;
  for (int twentieths = 24; twentieths >= -24; --twentieths) {
    const float height = 0.05F * static_cast<float>(twentieths);
    box.at.y = height;
    const float under = share_under(box, calm, 0.0F, 0.0);
    CAPTURE(height, under, before);
    CHECK(under >= before);
    before = under;
  }
  box.at.y = 1.2F;
  CHECK(share_under(box, calm, 0.0F, 0.0) == 0.0F);
  CHECK(before == 1.0F);
}

TEST_CASE("A raft set down tilted comes level", "[sim][floating]") {
  Box box = raft;
  box.at = {0.0F, 0.2F, 0.0F};
  box.turned = glm::angleAxis(glm::radians(35.0F), glm::normalize(glm::vec3{1.0F, 0.0F, 0.4F}));
  REQUIRE(top_of(box).y < 0.85F);
  run(box, calm, 0.0F, 0.0, 30.0);
  CHECK(top_of(box).y > 0.9999F);
  CHECK(glm::length(box.spin) < 1e-3F);
  CHECK(share_under(box, calm, 0.0F, 30.0) == Approx(0.25).margin(0.002));
}

TEST_CASE("A raft set rocking rocks as fast as its size and weight say", "[sim][floating]") {
  // Floating level and at rest, then tipped 4 degrees about the line running
  // south through its middle, and let go.
  Box box = raft;
  box.at = {0.0F, 0.1F, 0.0F};
  run(box, calm, 0.0F, 0.0, 20.0);
  box.turned = glm::angleAxis(glm::radians(4.0F), glm::vec3{0.0F, 0.0F, 1.0F});
  // Its top leans east or west of straight up, and each time it passes
  // through level the lean changes side. Two such passes are one whole rock.
  std::vector<double> level_at;
  double now = 0.0;
  float lean = top_of(box).x;
  for (int taken = 0; taken < 60 * 4 && level_at.size() < 5; ++taken) {
    move(box, calm, 0.0F, now, step);
    now += static_cast<double>(step);
    const float leans = top_of(box).x;
    if ((leans < 0.0F) != (lean < 0.0F)) {
      // Where between the two steps it was level.
      const double part = static_cast<double>(lean) / static_cast<double>(lean - leans);
      level_at.push_back(now - static_cast<double>(step) * (1.0 - part));
    }
    lean = leans;
  }
  REQUIRE(level_at.size() == 5);
  const double rock = 0.5 * (level_at[4] - level_at[0]);
  // What tips a raft back is the water under its low side: a push for every
  // radian of tip of the water's weight times g times its bottom's
  // "second moment" (its width cubed times its length, over 12), less a
  // little for its weight sitting above the middle of the water it pushes
  // aside (0.15 m here). What resists is how hard it is to turn: a twelfth
  // of its weight times the squares of the two sides that swing.
  const double tips_back =
      1000.0 * gravity * (2.0 * 2.0 * 2.0 * 2.0 / 12.0) - 400.0 * gravity * 0.15;
  const double hard_to_turn = 400.0 / 12.0 * (2.0 * 2.0 + 0.4 * 0.4);
  const double worked_out = 2.0 * std::numbers::pi / std::sqrt(tips_back / hard_to_turn);
  CHECK(worked_out == Approx(0.66).margin(0.01));
  // Within a tenth of that: the box is worked out in 64 pieces, which see
  // a tipped raft's shape under the water a little coarsely.
  CHECK(rock == Approx(worked_out).epsilon(0.1));
}

TEST_CASE("A box rides a swell: up and down with it, tilted as it slopes, and carried by it",
          "[sim][floating]") {
  // A swell 60 m long and 3 m from trough to crest, going east and a little
  // south, on a sea whose calm level is 3 m under the world's.
  constexpr std::array swell{Wave{.towards = {1.0F, 0.3F}, .length = 60.0F, .rise = 1.5F}};
  const float level = -3.0F;
  Box box = raft;
  box.at = {10.0F, level, 5.0F};
  // Let it settle into the swell, then watch it through three waves.
  double now = run(box, swell, level, 0.0, 20.0);
  const glm::vec3 began = box.at;
  float highest = -100.0F;
  float lowest = 100.0F;
  for (int taken = 0; taken < 60 * 20; ++taken) {
    move(box, swell, level, now, step);
    now += static_cast<double>(step);
    const Water water = water_at(swell, {box.at.x, box.at.z}, now);
    CAPTURE(now, box.at.y, water.height);
    // Its bottom is 10 cm under the water wherever the water is, as on a
    // calm sea, give or take the little it lags behind.
    CHECK(box.at.y - 0.2F == Approx(level + water.height - 0.1F).margin(0.05));
    // Its top faces the way the water's surface does.
    CHECK(glm::dot(top_of(box), water.normal) > 0.998F);
    // And it moves as the water under it moves.
    CHECK(glm::length(box.velocity - water.velocity) < 0.15F);
    highest = std::max(highest, box.at.y);
    lowest = std::min(lowest, box.at.y);
  }
  // That was a real ride.
  CHECK(highest - lowest > 2.8F);
  // The water of such a wave goes round in circles and ends where it began,
  // and so does what floats in it: it has not been swept off.
  CHECK(glm::length(glm::vec2{box.at.x - began.x, box.at.z - began.z}) < 4.0F);
}

TEST_CASE("The lightest box does not bounce out of the sea", "[sim][floating]") {
  // A block of foam a hand across, a fiftieth of water's weight: the water
  // pushes it fifty times harder than its weight pulls, which is what a step
  // of a sixtieth of a second is worst at.
  Box box{.size = glm::vec3{0.2F}, .mass = 0.16F, .at = {0.0F, 2.0F, 0.0F}};
  bool wet = false;
  float highest_after = -100.0F;
  double now = 0.0;
  for (int taken = 0; taken < 60 * 30; ++taken) {
    move(box, calm, 0.0F, now, step);
    now += static_cast<double>(step);
    REQUIRE(all_numbers(box));
    wet = wet || share_under(box, calm, 0.0F, now) > 0.0F;
    if (wet) {
      highest_after = std::max(highest_after, box.at.y);
    }
  }
  REQUIRE(wet);
  // Its bottom is at the water when its middle is 10 cm up. Having fallen
  // 2 m it does hop back out, by less than its own height, and no more.
  CHECK(highest_after < 0.3F);
  CHECK(glm::length(box.velocity) < 1e-2F);
  CHECK(share_under(box, calm, 0.0F, now) == Approx(0.02).margin(0.005));
}

TEST_CASE("A sheet of foam floats as a crate does", "[sim][floating]") {
  // A metre square and 2 cm thick, a fortieth of water's weight: it bobs
  // over twenty times a second, quicker than steps of a sixtieth of a
  // second can follow. Taken at that step and no shorter it would gain
  // height at every bob.
  Box box{.size = {1.0F, 0.02F, 1.0F}, .mass = 0.5F, .at = {0.0F, 0.3F, 0.0F}};
  box.turned = glm::angleAxis(glm::radians(3.0F), glm::vec3{0.0F, 0.0F, 1.0F});
  bool wet = false;
  float highest_after = -100.0F;
  double now = 0.0;
  for (int taken = 0; taken < 60 * 20; ++taken) {
    move(box, calm, 0.0F, now, step);
    now += static_cast<double>(step);
    REQUIRE(all_numbers(box));
    wet = wet || share_under(box, calm, 0.0F, now) > 0.0F;
    if (wet) {
      highest_after = std::max(highest_after, box.at.y);
    }
  }
  REQUIRE(wet);
  // It never left the water again by more than a few centimetres.
  CHECK(highest_after < 0.1F);
  CHECK(glm::length(box.velocity) < 1e-2F);
  CHECK(glm::length(box.spin) < 1e-2F);
  CHECK(top_of(box).y > 0.9999F);
  // Half a kilogram is half a litre of water: half a millimetre deep.
  CHECK(share_under(box, calm, 0.0F, now) == Approx(0.025).margin(0.005));
}

TEST_CASE("A box sunk deep under a swell is not thrown about by it", "[sim][floating]") {
  // The swell of the raft's ride, and a cubic metre of a tonne and a half
  // going down under it. The water of a wave moves less the deeper it is:
  // 35 m under a wave 60 m long there is a fortieth of the surface's
  // movement left, and the cube sinks as it would in still water.
  constexpr std::array swell{Wave{.towards = {1.0F, 0.3F}, .length = 60.0F, .rise = 1.5F}};
  Box box{.size = glm::vec3{1.0F}, .mass = 1500.0F, .at = {0.0F, -2.0F, 0.0F}};
  // At the surface the water goes up and down at 1.5 m a second and
  // carries the cube with it.
  double now = 0.0;
  float fastest = 0.0F;
  float slowest = 100.0F;
  for (int taken = 0; taken < 60 * 8; ++taken) {
    move(box, swell, 0.0F, now, step);
    now += static_cast<double>(step);
    if (taken > 60) {
      fastest = std::max(fastest, -box.velocity.y);
      slowest = std::min(slowest, -box.velocity.y);
    }
  }
  CAPTURE(fastest, slowest);
  CHECK(fastest - slowest > 0.5F);
  // Twenty seconds on it is 35 m down and more.
  now = run(box, swell, 0.0F, now, 14.0);
  REQUIRE(box.at.y < -35.0F);
  for (int taken = 0; taken < 60 * 8; ++taken) {
    move(box, swell, 0.0F, now, step);
    now += static_cast<double>(step);
    CAPTURE(now, box.at.y);
    CHECK(box.velocity.y == Approx(-1.88).margin(0.06));
    CHECK(glm::length(glm::vec2{box.velocity.x, box.velocity.z}) < 0.05F);
  }
}

TEST_CASE("A raft lying along a wave's slope is under by how far it is pushed into it",
          "[sim][floating]") {
  constexpr std::array swell{Wave{.towards = {1.0F, 0.0F}, .length = 60.0F, .rise = 1.5F}};
  // Where the swell is steepest: about 9 degrees.
  glm::vec2 sloping{0.0F};
  float least_up = 1.0F;
  for (int metres = 0; metres < 60; ++metres) {
    const glm::vec2 place{static_cast<float>(metres), 0.0F};
    const float up = water_at(swell, place, 0.0).normal.y;
    if (up < least_up) {
      least_up = up;
      sloping = place;
    }
  }
  REQUIRE(least_up < 0.99F);
  const Water water = water_at(swell, sloping, 0.0);
  const glm::vec3 on_the_water{sloping.x, water.height, sloping.y};
  // A raft 10 cm thick turned to lie along the water there.
  constexpr glm::vec3 up{0.0F, 1.0F, 0.0F};
  Box box{.size = {4.0F, 0.1F, 4.0F}, .mass = 100.0F};
  box.turned =
      glm::angleAxis(std::acos(water.normal.y), glm::normalize(glm::cross(up, water.normal)));
  REQUIRE(glm::dot(top_of(box), water.normal) > 0.9999F);

  // Its underside 2 cm clear of the water all over: none of it is under.
  // (Its lower end is below the water's height at its middle, which is not
  // the same thing.)
  box.at = on_the_water + 0.07F * water.normal;
  CHECK(share_under(box, swell, 0.0F, 0.0) == 0.0F);
  // Pushed 3 cm into the water all over, three tenths of it is under.
  box.at = on_the_water + 0.02F * water.normal;
  CHECK(share_under(box, swell, 0.0F, 0.0) == Approx(0.3).margin(0.04));
  // And wholly under, all of it.
  box.at = on_the_water - 0.07F * water.normal;
  CHECK(share_under(box, swell, 0.0F, 0.0) == 1.0F);
}

TEST_CASE("A light box spinning fast under water slows and never spins back", "[sim][floating]") {
  // The block of foam, held 2 m under and set spinning sixteen times a
  // second. The water grips it hundreds of times harder than it weighs.
  Box box{.size = glm::vec3{0.2F}, .mass = 0.16F, .at = {0.0F, -2.0F, 0.0F}};
  box.spin = {0.0F, 0.0F, 100.0F};
  float before = box.spin.z;
  double now = 0.0;
  for (int taken = 0; taken < 30; ++taken) {
    move(box, calm, 0.0F, now, step);
    now += static_cast<double>(step);
    CAPTURE(taken, box.spin.z);
    // Slower at every step until it has as good as stopped, and never the
    // other way round.
    REQUIRE(box.spin.z > -1e-4F);
    if (before > 1e-3F) {
      REQUIRE(box.spin.z > 0.0F);
      REQUIRE(box.spin.z < before);
    }
    CHECK(glm::length(glm::vec2{box.spin.x, box.spin.y}) < 1e-2F);
    before = box.spin.z;
  }
  // Stopped well within half a second.
  CHECK(box.spin.z < 1e-2F);
}

TEST_CASE("A plank's slow spin under water dies away the same whichever way it lies",
          "[sim][floating]") {
  // A plank as heavy as its size of water, so that it neither sinks nor
  // rises, deep under and turning slowly: slowly enough that the water's
  // steady grip is all there is. That grip takes 0.6 of a second
  // (water_slows_in) to stop a thing moving through it, and on a box worked
  // out as four pieces a side it grips turning 15/16 as hard as it would
  // every grain of the box, about any line. So the spin shrinks to
  // 1 / (1 + (15/16) / 0.6 / 60) of itself at every step, 0.2137 after
  // sixty, and keeps its line: the plank lying askew to the line it spins
  // about must make no difference.
  for (const float askew : {0.0F, 30.0F, 70.0F}) {
    Box box{.size = {2.0F, 0.2F, 0.5F}, .mass = 200.0F, .at = {0.0F, -5.0F, 0.0F}};
    box.turned = glm::angleAxis(glm::radians(askew), glm::normalize(glm::vec3{0.3F, 0.5F, 1.0F}));
    box.spin = {0.01F, 0.0F, 0.0F};
    run(box, calm, 0.0F, 0.0, 1.0);
    CAPTURE(askew, box.spin.x, box.spin.y, box.spin.z);
    CHECK(box.spin.x == Approx(0.002137).epsilon(0.01));
    CHECK(glm::length(glm::vec2{box.spin.y, box.spin.z}) < 0.01F * box.spin.x);
  }
}

TEST_CASE("The four numbers of a box's turn need not be one long together", "[sim][floating]") {
  Box box = raft;
  box.at = {0.0F, 0.3F, 0.0F};
  box.turned = glm::angleAxis(glm::radians(20.0F), glm::normalize(glm::vec3{1.0F, 0.0F, 0.5F}));
  Box doubled = box;
  doubled.turned = {2.0F * box.turned.w, 2.0F * box.turned.x, 2.0F * box.turned.y,
                    2.0F * box.turned.z};
  CHECK(share_under(doubled, calm, 0.0F, 0.0) == Approx(share_under(box, calm, 0.0F, 0.0)));
  run(box, calm, 0.0F, 0.0, 2.0);
  run(doubled, calm, 0.0F, 0.0, 2.0);
  CHECK(glm::length(doubled.at - box.at) < 1e-4F);
  CHECK(glm::length(top_of(doubled) - top_of(box)) < 1e-4F);
  CHECK(glm::length(doubled.turned) == Approx(1.0).margin(1e-5));
}

TEST_CASE("A box that cannot be is left as it is", "[sim][floating]") {
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  for (Box box : {Box{.mass = 0.0F}, Box{.mass = -5.0F}, Box{.mass = not_a_number},
                  Box{.size = {1.0F, 0.0F, 1.0F}}, Box{.size = {-1.0F, 1.0F, 1.0F}},
                  Box{.at = {0.0F, not_a_number, 0.0F}},
                  Box{.velocity = {std::numeric_limits<float>::infinity(), 0.0F, 0.0F}},
                  // Turned no way at all: four noughts.
                  Box{.turned = glm::quat{0.0F, 0.0F, 0.0F, 0.0F}}}) {
    box.at.x = 7.0F;
    const Box before = box;
    move(box, calm, 0.0F, 0.0, step);
    CHECK(box.at.x == before.at.x);
    CHECK(box.velocity.x == before.velocity.x);
    CHECK(box.velocity.z == before.velocity.z);
    CHECK(share_under(box, calm, 0.0F, 0.0) == 0.0F);
  }
  // Nor is a good box moved by a sea that cannot be: a level or a moment
  // that is not a number, or a train of waves with one in it. It is left as
  // it is, to be moved when the sea is put right, and not spoilt for good.
  const std::array broken{Wave{.length = 40.0F, .rise = 1.0F, .phase = not_a_number}};
  struct Sea {
    std::span<const Wave> waves;
    float level;
    double seconds;
  };
  for (const Sea &sea :
       {Sea{.waves = calm, .level = not_a_number, .seconds = 0.0},
        Sea{.waves = calm, .level = std::numeric_limits<float>::infinity(), .seconds = 0.0},
        Sea{.waves = calm, .level = 0.0F, .seconds = std::numeric_limits<double>::quiet_NaN()},
        Sea{.waves = broken, .level = 0.0F, .seconds = 0.0}}) {
    Box afloat = raft;
    afloat.at = {1.0F, 0.0F, 2.0F};
    move(afloat, sea.waves, sea.level, sea.seconds, step);
    CHECK(all_numbers(afloat));
    CHECK(afloat.at == glm::vec3{1.0F, 0.0F, 2.0F});
    CHECK(afloat.velocity == glm::vec3{0.0F});
    CHECK(share_under(afloat, sea.waves, sea.level, sea.seconds) == 0.0F);
  }
  // Nor is a box whose own numbers are all good but too much for the sums:
  // sides whose volume no number here can hold, sides whose squares come to
  // nothing, a weight that gravity makes endless.
  for (const Box &huge : {Box{.size = glm::vec3{1e13F}, .mass = 1.0F, .at = {0.0F, 5.0F, 0.0F}},
                          Box{.size = glm::vec3{1e-23F}, .mass = 1.0F, .at = {0.0F, 5.0F, 0.0F}},
                          Box{.size = glm::vec3{1.0F}, .mass = 1e38F, .at = {0.0F, 5.0F, 0.0F}}}) {
    Box left = huge;
    move(left, calm, 0.0F, 0.0, step);
    CAPTURE(huge.size.x, huge.mass);
    CHECK(all_numbers(left));
    CHECK(left.at == huge.at);
    CHECK(left.velocity == huge.velocity);
    CHECK(left.spin == huge.spin);
  }
  // Nor does a step of no time, or of time going backwards, move one.
  Box box = raft;
  box.at = {0.0F, 10.0F, 0.0F};
  for (const float bad : {0.0F, -step, not_a_number}) {
    move(box, calm, 0.0F, 0.0, bad);
    CHECK(box.at.y == 10.0F);
    CHECK(box.velocity.y == 0.0F);
  }
}
