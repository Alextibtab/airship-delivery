#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.terrain;

using namespace airship::terrain;
using Catch::Approx;

namespace {

// Places spread over a patch of ground, none of them on a whole number: the
// same ones every run.
std::vector<glm::vec2> places(int count) {
  std::vector<glm::vec2> all;
  for (int which = 0; which < count; ++which) {
    const auto number = static_cast<float>(which);
    all.emplace_back(-40.0F + 80.0F * glm::fract(0.6180339F * number + 0.11F),
                     -40.0F + 80.0F * glm::fract(0.7548776F * number + 0.37F));
  }
  return all;
}

} // namespace

TEST_CASE("Scrambling gives the same number every time and on every machine", "[terrain][noise]") {
  CHECK(scrambled(3, -7, 42) == scrambled(3, -7, 42));
  // Worked out a second way, by hand in another language: a compiler or a
  // machine that got another answer would make another island from the
  // same seed.
  CHECK(scrambled(0, 0, 0) == 0U);
  CHECK(scrambled(1, 0, 0) == 0x11FD02EBU);
  CHECK(scrambled(3, -7, 42) == 0x7996A65CU);
  CHECK(scrambled(-2'000'000, 1'999'999, 0xFFFFFFFFU) == 0xDE3BD986U);
}

TEST_CASE("Scrambled numbers are nothing alike for inputs that are", "[terrain][noise]") {
  // Each of the 32 bits is set about half the time over a run of
  // neighbours, and a neighbour's number shares about half its bits.
  std::array<int, 32> set{};
  int shared = 0;
  constexpr int count = 4000;
  for (int x = 0; x < count; ++x) {
    const std::uint32_t here = scrambled(x, 5, 9);
    const std::uint32_t next = scrambled(x + 1, 5, 9);
    for (std::size_t bit = 0; bit < 32; ++bit) {
      set[bit] += static_cast<int>((here >> bit) & 1U);
    }
    shared += std::popcount(~(here ^ next));
  }
  for (std::size_t bit = 0; bit < 32; ++bit) {
    CAPTURE(bit);
    CHECK(set[bit] > count * 45 / 100);
    CHECK(set[bit] < count * 55 / 100);
  }
  CHECK(shared > count * 32 * 48 / 100);
  CHECK(shared < count * 32 * 52 / 100);
  // The other number and the seed each change the answer too.
  CHECK(scrambled(8, 5, 9) != scrambled(8, 6, 9));
  CHECK(scrambled(8, 5, 9) != scrambled(8, 5, 10));
}

TEST_CASE("Noise is nothing at whole numbers and between -1 and 1 everywhere", "[terrain][noise]") {
  for (int y = -3; y <= 3; ++y) {
    for (int x = -3; x <= 3; ++x) {
      CHECK(noise_at({static_cast<float>(x), static_cast<float>(y)}, 7) == 0.0F);
    }
  }
  float least = 1.0F;
  float most = -1.0F;
  double total = 0.0;
  const std::vector<glm::vec2> all = places(20'000);
  for (const glm::vec2 place : all) {
    const float value = noise_at(place, 7);
    least = std::min(least, value);
    most = std::max(most, value);
    total += static_cast<double>(value);
  }
  CHECK(least >= -1.0F);
  CHECK(most <= 1.0F);
  // It uses most of that room, and is as often above nothing as below.
  CHECK(least < -0.7F);
  CHECK(most > 0.7F);
  CHECK(total / static_cast<double>(all.size()) == Approx(0.0).margin(0.02));
}

TEST_CASE("Noise is the same for the same seed and another for another", "[terrain][noise]") {
  int differing = 0;
  for (const glm::vec2 place : places(200)) {
    CHECK(noise_at(place, 3) == noise_at(place, 3));
    differing += noise_at(place, 3) != noise_at(place, 4) ? 1 : 0;
  }
  CHECK(differing > 190);
}

TEST_CASE("Noise changes gently, with no crease where one square meets the next",
          "[terrain][noise]") {
  // A small step changes it by a small amount: nowhere is it steeper than
  // about 3 a unit.
  constexpr float step = 1e-3F;
  for (const glm::vec2 place : places(2000)) {
    const float here = noise_at(place, 11);
    CHECK(std::abs(noise_at(place + glm::vec2{step, 0.0F}, 11) - here) < 4.0F * step);
    CHECK(std::abs(noise_at(place + glm::vec2{0.0F, step}, 11) - here) < 4.0F * step);
  }
  // Its slope just before a line of whole numbers is its slope just after.
  constexpr float small = 1e-2F;
  for (int which = 0; which < 200; ++which) {
    const float along = -20.0F + 0.2031F * static_cast<float>(which);
    const auto slope_across = [&](float from) {
      return (noise_at({from + small, along}, 11) - noise_at({from, along}, 11)) / small;
    };
    CAPTURE(along);
    CHECK(slope_across(3.0F - small) == Approx(slope_across(3.0F)).margin(0.05));
  }
}

TEST_CASE("Layered noise stays between -1 and 1 and has finer shapes the more layers it has",
          "[terrain][noise]") {
  for (const int count : {1, 3, 6}) {
    for (const glm::vec2 place : places(4000)) {
      const float value = layered_noise(place, 5, {.count = count});
      REQUIRE(value >= -1.0F);
      REQUIRE(value <= 1.0F);
    }
  }
  // How many times it turns from rising to falling, or back, along a line
  // 40 units long: its bumps and hollows, however small.
  const auto turns = [](const Layers &layers) {
    int count = 0;
    float before = layered_noise({-20.0F, 0.37F}, 5, layers);
    bool rising = true;
    constexpr int steps = 8000;
    for (int step = 1; step <= steps; ++step) {
      const float along = -20.0F + 40.0F * static_cast<float>(step) / static_cast<float>(steps);
      const float here = layered_noise({along, 0.37F}, 5, layers);
      const bool now_rising = here > before;
      count += step > 1 && now_rising != rising ? 1 : 0;
      rising = now_rising;
      before = here;
    }
    return count;
  };
  const int one = turns({.count = 1});
  const int three = turns({.count = 3});
  const int six = turns({.count = 6});
  CAPTURE(one, three, six);
  // One layer has a bump or a hollow about every unit.
  CHECK(one > 20);
  CHECK(one < 80);
  CHECK(three > 2 * one);
  CHECK(six > 2 * three);
  // Layers that keep more of their strength change it more over a short
  // step.
  const auto roughness = [](const Layers &layers) {
    double total = 0.0;
    const std::vector<glm::vec2> all = places(4000);
    for (const glm::vec2 place : all) {
      total +=
          static_cast<double>(std::abs(layered_noise(place + glm::vec2{0.02F, 0.0F}, 5, layers) -
                                       layered_noise(place, 5, layers)));
    }
    return total / static_cast<double>(all.size());
  };
  CHECK(roughness({.count = 6, .weaker = 0.7F}) > 1.5 * roughness({.count = 6}));
}

TEST_CASE("Ridged noise runs from 0 to 1 and has crests", "[terrain][noise]") {
  float least = 1.0F;
  float most = 0.0F;
  for (const glm::vec2 place : places(20'000)) {
    const float value = ridged_noise(place, 5);
    least = std::min(least, value);
    most = std::max(most, value);
  }
  CHECK(least >= 0.0F);
  CHECK(most <= 1.0F);
  CHECK(most > 0.85F);
  CHECK(least < 0.35F);
  // One layer has a crest, 1, wherever plain noise crosses nothing: at
  // every whole number, for one.
  CHECK(ridged_noise({4.0F, -9.0F}, 5, {.count = 1}) == 1.0F);
}

TEST_CASE("Layers that are none, or no finer or weaker than nothing, are refused",
          "[terrain][noise]") {
  CHECK_THROWS_AS(layered_noise({0.5F, 0.5F}, 1, {.count = 0}), std::invalid_argument);
  CHECK_THROWS_AS(layered_noise({0.5F, 0.5F}, 1, {.finer = 0.0F}), std::invalid_argument);
  CHECK_THROWS_AS(ridged_noise({0.5F, 0.5F}, 1, {.weaker = -1.0F}), std::invalid_argument);
  CHECK_THROWS_AS(ridged_noise({0.5F, 0.5F}, 1, {.weaker = std::nanf("")}), std::invalid_argument);
}

TEST_CASE("Noise at ordinary places is what it has always been", "[terrain][noise]") {
  // What these gave when the test was written. A change that moves them
  // makes another island from the same seed. Not to the last digit, which
  // compilers may round differently.
  struct Known {
    glm::vec2 place;
    float plain;
    float layered;
    float ridged;
  };
  constexpr std::array<Known, 5> all{{
      {.place = {0.5F, 0.5F},
       .plain = 0.176776692F,
       .layered = -0.140618101F,
       .ridged = 0.757074833F},
      {.place = {3.25F, -7.75F},
       .plain = -0.159159005F,
       .layered = -0.0339547247F,
       .ridged = 0.862973571F},
      {.place = {-0.3F, 12.6F},
       .plain = 0.268307626F,
       .layered = 0.287319034F,
       .ridged = 0.372229367F},
      {.place = {1234.56F, -987.65F},
       .plain = -0.187773228F,
       .layered = 0.316285014F,
       .ridged = 0.449720412F},
      {.place = {-200000.25F, 300000.5F},
       .plain = -0.429015636F,
       .layered = -0.0462939516F,
       .ridged = 0.420013189F},
  }};
  for (const Known &known : all) {
    CAPTURE(known.place.x, known.place.y);
    CHECK(noise_at(known.place, 7) == Approx(known.plain).margin(1e-5));
    CHECK(layered_noise(known.place, 7) == Approx(known.layered).margin(1e-5));
    CHECK(ridged_noise(known.place, 7) == Approx(known.ridged).margin(1e-5));
  }
}

TEST_CASE("Noise is a number from -1 to 1 however far out the place is", "[terrain][noise]") {
  // From just inside what a 32-bit whole number holds to the largest float.
  constexpr float largest = std::numeric_limits<float>::max();
  for (const float far :
       {2147483520.0F, 2147483648.0F, 3e9F, 4294967296.0F, 1e10F, 1e30F, largest}) {
    for (const glm::vec2 place : {glm::vec2{far, 0.5F}, glm::vec2{-far, 0.5F}, glm::vec2{0.5F, far},
                                  glm::vec2{0.5F, -far}, glm::vec2{far, -far}}) {
      CAPTURE(place.x, place.y);
      const float value = noise_at(place, 7);
      CHECK(std::isfinite(value));
      CHECK(std::abs(value) <= 1.0F);
    }
  }
  // Each layer doubles the place, so many layers reach as far, and past
  // the largest float.
  for (const int count : {33, 200}) {
    CAPTURE(count);
    const float layered = layered_noise({0.5F, 0.5F}, 7, {.count = count});
    CHECK(std::isfinite(layered));
    CHECK(std::abs(layered) <= 1.0F);
    const float ridged = ridged_noise({0.5F, 0.5F}, 7, {.count = count});
    CHECK(std::isfinite(ridged));
    CHECK(std::abs(ridged) <= 1.0F);
  }
}

TEST_CASE("Noise at a place that is not a number, or is without end, is nothing",
          "[terrain][noise]") {
  constexpr float endless = std::numeric_limits<float>::infinity();
  for (const float bad : {std::numeric_limits<float>::quiet_NaN(), endless, -endless}) {
    CHECK(noise_at({bad, 0.5F}, 7) == 0.0F);
    CHECK(noise_at({0.5F, bad}, 7) == 0.0F);
    CHECK(noise_at({bad, bad}, 7) == 0.0F);
  }
}
