#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.sim;

using namespace airship::sim;
using Catch::Approx;

namespace {

constexpr double turn = 2.0 * std::numbers::pi;

// One train going east: 40 m long, rising 1 m, with a crest at the origin
// at the start.
constexpr Wave eastward{.towards = {1.0F, 0.0F}, .length = 40.0F, .rise = 1.0F, .phase = 0.0F};

// How far above the sea's level the middle of a train's circles is: what
// makes its surface average that level.
double lift_of(const Wave &wave) {
  return 0.5 * steepness_of(wave) * static_cast<double>(wave.rise);
}

// The same angle, counted from -pi up to pi: how far apart two places in a
// cycle are, whichever side of a whole turn each is written on.
double wrapped(double angle) {
  return std::remainder(angle, turn);
}

// A rough sea, near the steepest that can be made.
std::vector<Wave> rough(std::uint32_t seed = 3) {
  return make_waves({.seed = seed, .steepness = 0.85F});
}

// Numbers from 0 up to 1, the same on every machine for the same seed: a
// test that fails must fail the same way the next time.
struct Dice {
  explicit Dice(std::uint32_t seed) : numbers{seed} {}
  std::mt19937 numbers;
  float roll() { return static_cast<float>(numbers() >> 8U) / 16'777'216.0F; }
  // A place within `reach` metres of the origin each way.
  glm::vec2 place(float reach) {
    return {(2.0F * roll() - 1.0F) * reach, (2.0F * roll() - 1.0F) * reach};
  }
};

} // namespace

TEST_CASE("A wave's speed and period are deep water's", "[sim][waves]") {
  // A 100 m wave: 12.5 m a second, a crest every 8 seconds.
  CHECK(speed_of(100.0F) == Approx(std::sqrt(9.81 * 100.0 / turn)));
  CHECK(speed_of(100.0F) == Approx(12.495).epsilon(1e-3));
  CHECK(period_of(100.0F) == Approx(8.003).epsilon(1e-3));
  // Four times as long is twice as fast.
  CHECK(speed_of(400.0F) == Approx(2.0 * speed_of(100.0F)));
  CHECK(speed_of(10.0F) < speed_of(11.0F));
}

TEST_CASE("Steepness is rise over length, added up over a sea", "[sim][waves]") {
  CHECK(steepness_of(eastward) == Approx(turn / 40.0));
  CHECK(steepness_of(Wave{.length = 10.0F, .rise = -0.5F}) == Approx(turn * 0.05));
  const std::array two{eastward, Wave{.length = 20.0F, .rise = 0.25F}};
  CHECK(steepness_of(std::span<const Wave>{two}) == Approx(turn / 40.0 + turn / 80.0));
  CHECK(steepness_of(std::span<const Wave>{}) == 0.0);
}

TEST_CASE("One train has its crests a length apart and its troughs between", "[sim][waves]") {
  const std::array sea{eastward};
  const auto lift = static_cast<float>(lift_of(eastward));
  // A crest at the origin, the next 40 m east, a trough half way.
  CHECK(water_at(sea, {0.0F, 0.0F}, 0.0).height == Approx(1.0F + lift));
  CHECK(water_at(sea, {40.0F, 0.0F}, 0.0).height == Approx(1.0F + lift));
  CHECK(water_at(sea, {20.0F, 0.0F}, 0.0).height == Approx(-1.0F + lift));
  CHECK(water_at(sea, {-60.0F, 0.0F}, 0.0).height == Approx(-1.0F + lift));
  // The same all the way along a crest, which lies north to south.
  CHECK(water_at(sea, {0.0F, 123.0F}, 0.0).height == Approx(1.0F + lift));
  CHECK(water_at(sea, {20.0F, -77.0F}, 0.0).height == Approx(-1.0F + lift));
  // On a crest and in a trough the water is level.
  CHECK(water_at(sea, {0.0F, 0.0F}, 0.0).normal.y == Approx(1.0F));
  CHECK(water_at(sea, {20.0F, 0.0F}, 0.0).normal.y == Approx(1.0F));
  // A phase of a quarter turn puts the crest a quarter of a length back.
  Wave late = eastward;
  late.phase = static_cast<float>(turn / 4.0);
  const std::array later{late};
  CHECK(water_at(later, {-10.0F, 0.0F}, 0.0).height == Approx(1.0F + lift));
}

TEST_CASE("Crests are narrower than troughs", "[sim][waves]") {
  const std::array sea{eastward};
  int above = 0;
  constexpr int places = 400;
  for (int step = 0; step < places; ++step) {
    const float east = 40.0F * static_cast<float>(step) / places;
    // Above half way between trough and crest.
    above +=
        water_at(sea, {east, 0.0F}, 0.0).height > static_cast<float>(lift_of(eastward)) ? 1 : 0;
  }
  CAPTURE(above);
  CHECK(above < 190);
  CHECK(above > 150);
  // A gentle wave is nearly even.
  const std::array gentle{Wave{.length = 40.0F, .rise = 0.02F}};
  int gently = 0;
  for (int step = 0; step < places; ++step) {
    const float east = 40.0F * static_cast<float>(step) / places;
    gently +=
        water_at(gentle, {east, 0.0F}, 0.0).height > static_cast<float>(lift_of(gentle[0])) ? 1 : 0;
  }
  CHECK(gently > 195);
}

TEST_CASE("The sea's level is the middle of its waves", "[sim][waves]") {
  // One train, over exactly one length.
  const std::array sea{eastward};
  double total = 0.0;
  constexpr int places = 2000;
  for (int step = 0; step < places; ++step) {
    total += static_cast<double>(
        water_at(sea, {40.0F * (static_cast<float>(step) + 0.5F) / places, 5.0F}, 0.0).height);
  }
  CHECK(total / places == Approx(0.0).margin(1e-4));
  // A rough sea, over a square much larger than its longest wave.
  const std::vector<Wave> waves = rough();
  double all = 0.0;
  double squares = 0.0;
  constexpr int side = 240;
  for (int south = 0; south < side; ++south) {
    for (int east = 0; east < side; ++east) {
      const double height = static_cast<double>(
          water_at(waves, {7.3F * static_cast<float>(east), 7.3F * static_cast<float>(south)}, 31.0)
              .height);
      all += height;
      squares += height * height;
    }
  }
  const double mean = all / (side * side);
  const double spread = std::sqrt(squares / (side * side));
  CAPTURE(mean, spread);
  CHECK(spread > 0.3);
  CHECK(std::abs(mean) < 0.03 * spread);
}

TEST_CASE("A train travels at its speed without changing shape", "[sim][waves]") {
  const Wave slanted{.towards = {0.6F, 0.8F}, .length = 25.0F, .rise = 0.8F, .phase = 1.0F};
  const std::array sea{slanted};
  const double speed = speed_of(25.0F);
  Dice dice{7};
  for (int trial = 0; trial < 50; ++trial) {
    const glm::vec2 place = dice.place(100.0F);
    const double seconds = 20.0 * static_cast<double>(dice.roll());
    const glm::vec2 moved = place + glm::vec2{0.6F, 0.8F} * static_cast<float>(speed * seconds);
    const Water before = water_at(sea, place, 0.0);
    const Water after = water_at(sea, moved, seconds);
    CHECK(after.height == Approx(before.height).margin(2e-4));
    CHECK(glm::distance(after.normal, before.normal) < 2e-4F);
    CHECK(glm::distance(after.velocity, before.velocity) < 2e-3F);
  }
  // And a crest passes a place once a period.
  const Water now = water_at(sea, {3.0F, -8.0F}, 4.0);
  const Water next = water_at(sea, {3.0F, -8.0F}, 4.0 + period_of(25.0F));
  CHECK(next.height == Approx(now.height).margin(1e-5));
}

TEST_CASE("The water over a place is the water that was carried there", "[sim][waves]") {
  const std::vector<Wave> waves = rough();
  REQUIRE(steepness_of(waves) == Approx(0.85).epsilon(1e-4));
  Dice dice{7};
  for (int trial = 0; trial < 500; ++trial) {
    const glm::vec2 rest = dice.place(800.0F);
    const double seconds = 600.0 * static_cast<double>(dice.roll());
    const glm::vec3 offset = carried(waves, rest, seconds);
    const Water found = water_at(waves, {rest.x + offset.x, rest.y + offset.z}, seconds);
    // To a millimetre: the place asked about is itself only as exact as a
    // float 800 m from the origin, a twentieth of that.
    CHECK(found.height == Approx(offset.y).margin(1e-3));
  }
}

TEST_CASE("The surface faces the way its heights slope", "[sim][waves]") {
  const std::vector<Wave> waves = rough(5);
  Dice dice{7};
  double worst = 0.0;
  for (int trial = 0; trial < 300; ++trial) {
    // Near the origin, where a float can hold a place to a hundredth of a
    // millimetre, so that heights a few centimetres apart can be compared.
    const glm::vec2 place = dice.place(60.0F);
    const double seconds = 40.0 * static_cast<double>(dice.roll());
    constexpr float step = 0.03125F;
    const auto height = [&](float east, float south) {
      return static_cast<double>(water_at(waves, place + glm::vec2{east, south}, seconds).height);
    };
    const double east =
        (height(step, 0.0F) - height(-step, 0.0F)) / (2.0 * static_cast<double>(step));
    const double south =
        (height(0.0F, step) - height(0.0F, -step)) / (2.0 * static_cast<double>(step));
    const glm::dvec3 sloped = glm::normalize(glm::dvec3{-east, 1.0, -south});
    const Water found = water_at(waves, place, seconds);
    CHECK(glm::length(found.normal) == Approx(1.0F).epsilon(1e-5));
    worst = std::max(worst, glm::distance(glm::dvec3{found.normal}, sloped));
  }
  CAPTURE(worst);
  CHECK(worst < 5e-3);
}

TEST_CASE("The water moves as the waves carry it", "[sim][waves]") {
  // On a crest the water goes the wave's way, at its rise times its
  // radians a second, and in a trough it comes back as fast.
  const std::array sea{eastward};
  const double quickness = turn / period_of(40.0F);
  const Water crest = water_at(sea, {0.0F, 0.0F}, 0.0);
  CHECK(crest.velocity.x == Approx(quickness));
  CHECK(crest.velocity.y == Approx(0.0F).margin(1e-6));
  CHECK(crest.velocity.z == Approx(0.0F).margin(1e-6));
  CHECK(water_at(sea, {20.0F, 0.0F}, 0.0).velocity.x == Approx(-quickness));

  // In a rough sea: where a bit of water was a moment before and a moment
  // after says how fast it is going.
  const std::vector<Wave> waves = rough();
  Dice dice{7};
  for (int trial = 0; trial < 200; ++trial) {
    const glm::vec2 rest = dice.place(50.0F);
    const double seconds = 100.0 * static_cast<double>(dice.roll());
    constexpr double moment = 1.0 / 64.0;
    const glm::dvec3 before{carried(waves, rest, seconds - moment)};
    const glm::dvec3 now{carried(waves, rest, seconds)};
    const glm::dvec3 after{carried(waves, rest, seconds + moment)};
    const glm::dvec3 speed = (after - before) / (2.0 * moment);
    const Water found = water_at(
        waves, {rest.x + static_cast<float>(now.x), rest.y + static_cast<float>(now.z)}, seconds);
    CHECK(glm::distance(glm::dvec3{found.velocity}, speed) < 5e-3);
  }
}

TEST_CASE("Far from the origin and long after the start, a wave is as exact as at them",
          "[sim][waves]") {
  // 200 km east is 25,000 of these waves, and a float holds it exactly.
  const Wave short_one{.towards = {1.0F, 0.0F}, .length = 8.0F, .rise = 0.3F};
  const std::array sea{short_one};
  const Water here = water_at(sea, {1.0F, 0.0F}, 0.0);
  const Water far = water_at(sea, {200'001.0F, 0.0F}, 0.0);
  CHECK(far.height == Approx(here.height).margin(1e-5));
  CHECK(glm::distance(far.normal, here.normal) < 1e-5F);
  // A million periods on is a month.
  const double month = 1e6 * period_of(8.0F);
  CHECK(month > 25.0 * 86'400.0);
  const Water late = water_at(sea, {1.0F, 0.0F}, month);
  CHECK(late.height == Approx(here.height).margin(1e-5));
  CHECK(glm::distance(late.velocity, here.velocity) < 1e-5F);
}

TEST_CASE("No waves, or waves of nothing, leave the sea flat", "[sim][waves]") {
  const auto flat = [](std::span<const Wave> waves) {
    const Water water = water_at(waves, {12.0F, -30.0F}, 9.0);
    return water.height == 0.0F && water.normal == glm::vec3{0.0F, 1.0F, 0.0F} &&
           water.velocity == glm::vec3{0.0F} &&
           carried(waves, {12.0F, -30.0F}, 9.0) == glm::vec3{0.0F};
  };
  CHECK(flat({}));
  CHECK(flat(std::array{Wave{.rise = 0.0F}}));
  CHECK(flat(std::array{Wave{.length = 0.0F}}));
  CHECK(flat(std::array{Wave{.towards = {0.0F, 0.0F}}}));
  CHECK(flat(make_waves({.steepness = 0.0F})));
  // A direction of any length is the same wave.
  Wave long_way = eastward;
  long_way.towards = {250.0F, 0.0F};
  CHECK(water_at(std::array{long_way}, {7.0F, 0.0F}, 2.0).height ==
        water_at(std::array{eastward}, {7.0F, 0.0F}, 2.0).height);
}

TEST_CASE("A made sea is as steep as asked and runs with the wind", "[sim][waves]") {
  const WaveSettings settings{.seed = 9,
                              .count = 10,
                              .towards = 2.0F,
                              .spread = 0.5F,
                              .longest = 80.0F,
                              .shorter = 0.7F,
                              .steepness = 0.5F};
  const std::vector<Wave> waves = make_waves(settings);
  REQUIRE(waves.size() == 10);
  CHECK(steepness_of(waves) == Approx(0.5).epsilon(1e-4));
  CHECK(waves.front().length == 80.0F);
  const glm::vec2 wind{std::sin(2.0F), -std::cos(2.0F)};
  for (std::size_t train = 0; train < waves.size(); ++train) {
    CAPTURE(train);
    CHECK(glm::length(waves[train].towards) == Approx(1.0F).epsilon(1e-5));
    // Within the spread of the wind, and the longest within a tenth of it.
    CHECK(glm::dot(waves[train].towards, wind) >= std::cos(0.5F) - 1e-5F);
    // Every train has the same share of the steepness.
    CHECK(steepness_of(waves[train]) == Approx(0.05).epsilon(1e-4));
    CHECK(waves[train].phase >= 0.0F);
    CHECK(waves[train].phase < static_cast<float>(turn));
    if (train > 0) {
      // Each is shorter than the last, by the share asked give or take a
      // twentieth.
      const float share = waves[train].length / waves[train - 1].length;
      CHECK(share >= 0.7F * 0.95F - 1e-5F);
      CHECK(share <= 0.7F * 1.05F + 1e-5F);
    }
  }
  CHECK(glm::dot(waves.front().towards, wind) >= std::cos(0.05F) - 1e-5F);
  // North is -Z and east is +X.
  CHECK(make_waves({.count = 1, .towards = 0.0F, .spread = 0.0F}).front().towards.y ==
        Approx(-1.0F));
  CHECK(make_waves({.count = 1, .towards = static_cast<float>(turn / 4.0), .spread = 0.0F})
            .front()
            .towards.x == Approx(1.0F));
}

TEST_CASE("The same seed makes the same sea, and another seed another", "[sim][waves]") {
  const auto same = [](const std::vector<Wave> &one, const std::vector<Wave> &other) {
    return std::ranges::equal(one, other, [](const Wave &a, const Wave &b) {
      return a.towards == b.towards && a.length == b.length && a.rise == b.rise &&
             a.phase == b.phase;
    });
  };
  CHECK(same(make_waves({.seed = 4}), make_waves({.seed = 4})));
  CHECK(!same(make_waves({.seed = 4}), make_waves({.seed = 5})));
  // The first train of seed 1 and the second's length, worked out apart
  // from this code from the generator's published steps: its first three
  // numbers for that seed are 1791095845, 4282876139 and 3093770124. The
  // same on every machine, or a sea would differ from one to the next.
  const std::vector<Wave> sea = make_waves({});
  CHECK(sea[0].length == 60.0F);
  CHECK(sea[0].towards.x == Approx(0.927457F).epsilon(1e-5));
  CHECK(sea[0].towards.y == Approx(-0.373930F).epsilon(1e-5));
  CHECK(sea[0].phase == Approx(6.265497F).epsilon(1e-5));
  CHECK(sea[1].length == Approx(44.15180F).epsilon(1e-5));
}

TEST_CASE("Settings that cannot make a sea are refused", "[sim][waves]") {
  const auto refused = [](auto change) {
    WaveSettings settings;
    change(settings);
    try {
      (void)make_waves(settings);
    } catch (const std::invalid_argument &) {
      return true;
    }
    return false;
  };
  CHECK(!refused([](WaveSettings &) {}));
  CHECK(refused([](WaveSettings &settings) { settings.count = 0; }));
  CHECK(refused([](WaveSettings &settings) { settings.longest = 0.0F; }));
  CHECK(refused([](WaveSettings &settings) { settings.shorter = 0.0F; }));
  CHECK(refused([](WaveSettings &settings) { settings.shorter = 1.0F; }));
  CHECK(refused([](WaveSettings &settings) { settings.steepness = -0.1F; }));
  CHECK(refused([](WaveSettings &settings) { settings.steepness = steepest + 0.01F; }));
  CHECK(!refused([](WaveSettings &settings) { settings.steepness = steepest; }));
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK(refused([=](WaveSettings &settings) { settings.towards = not_a_number; }));
  CHECK(refused([=](WaveSettings &settings) { settings.spread = not_a_number; }));
  CHECK(refused(
      [=](WaveSettings &settings) { settings.longest = std::numeric_limits<float>::infinity(); }));
  CHECK(refused([=](WaveSettings &settings) { settings.steepness = not_a_number; }));
}

TEST_CASE("A train's place in its cycle is what puts the water where it is", "[sim][waves]") {
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  // A crest at the origin at the start, a trough half a length on, and a
  // crest again a whole period later.
  CHECK(place_in_cycle(eastward, {0.0F, 0.0F}, 0.0) == Approx(0.0).margin(1e-12));
  CHECK(place_in_cycle(eastward, {20.0F, 0.0F}, 0.0) == Approx(0.5 * turn));
  CHECK(wrapped(place_in_cycle(eastward, {0.0F, 0.0F}, period_of(eastward.length))) ==
        Approx(0.0).margin(1e-9));
  // Across its way nothing changes, and behind the origin the angle has
  // come round from below nothing to just under a whole turn.
  CHECK(place_in_cycle(eastward, {10.0F, 300.0F}, 0.0) == Approx(0.25 * turn));
  CHECK(place_in_cycle(eastward, {-10.0F, 0.0F}, 0.0) == Approx(0.75 * turn));
  CHECK(tightness_of(40.0F) == Approx(turn / 40.0));

  // For any train, place and moment it is from 0 up to a whole turn, and
  // the water's height is the rise times its cosine, above the middle of
  // the train's circles: the same angle the sums use. Far out and late on
  // as well, where a float would have lost it.
  Dice dice{11};
  for (int go = 0; go < 200; ++go) {
    const Wave wave{.towards = dice.place(1.0F),
                    .length = 2.0F + 80.0F * dice.roll(),
                    .rise = 0.05F + dice.roll(),
                    .phase = static_cast<float>(turn) * dice.roll()};
    const glm::vec2 place = dice.place(go % 2 == 0 ? 100.0F : 200'000.0F);
    const double seconds = (go % 3 == 0 ? 60.0 : 2'600'000.0) * static_cast<double>(dice.roll());
    const double angle = place_in_cycle(wave, place, seconds);
    CAPTURE(go, angle);
    CHECK(angle >= 0.0);
    CHECK(angle < turn);
    const double height = static_cast<double>(carried(std::span{&wave, 1}, place, seconds).y);
    CHECK(height ==
          Approx(static_cast<double>(wave.rise) * std::cos(angle) + lift_of(wave)).margin(1e-5));
  }

  // An angle a hair below nothing: a turn added to it rounds to the turn
  // itself, which is the same place as 0, and 0 is what is given. The dice
  // above never land there.
  const double hair_below = place_in_cycle(eastward, {0.0F, 0.0F}, 3.0e-16);
  CHECK(hair_below == 0.0);
  // The same hair above nothing is left as it is.
  const double hair_above = place_in_cycle(eastward, {0.0F, 0.0F}, -3.0e-16);
  CHECK(hair_above > 0.0);
  CHECK(hair_above < 1e-15);

  // A train that is no wave is nowhere in a cycle: no length or one below
  // nothing, no way or one that is not a number.
  CHECK(place_in_cycle({.length = 0.0F}, {3.0F, 4.0F}, 5.0) == 0.0);
  CHECK(place_in_cycle({.length = -40.0F}, {3.0F, 4.0F}, 5.0) == 0.0);
  CHECK(place_in_cycle({.towards = {0.0F, 0.0F}}, {3.0F, 4.0F}, 5.0) == 0.0);
  CHECK(place_in_cycle({.towards = {not_a_number, 0.0F}}, {3.0F, 4.0F}, 5.0) == 0.0);
}
