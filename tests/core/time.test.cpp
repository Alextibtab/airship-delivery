#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

import std;
import airship.core;

using airship::core::Duration;
using airship::core::FixedTimestep;
using Catch::Matchers::WithinAbs;
using namespace std::chrono_literals;

TEST_CASE("FixedTimestep runs one step per step-length of frame time", "[core][time]") {
  FixedTimestep clock{10ms};

  CHECK(clock.advance(10ms) == 1);
  CHECK(clock.advance(30ms) == 3);
  CHECK_THAT(clock.alpha(), WithinAbs(0.0, 1e-12));
}

TEST_CASE("FixedTimestep banks leftover time for later frames", "[core][time]") {
  FixedTimestep clock{10ms};

  CHECK(clock.advance(4ms) == 0);
  CHECK_THAT(clock.alpha(), WithinAbs(0.4, 1e-12));

  CHECK(clock.advance(4ms) == 0);
  CHECK(clock.advance(4ms) == 1);
  CHECK_THAT(clock.alpha(), WithinAbs(0.2, 1e-12));
}

TEST_CASE("FixedTimestep does not drift over many uneven frames", "[core][time]") {
  // One sixtieth of a second is not a whole number of nanoseconds, and 7 ms frames
  // never line up with it, so any accumulated rounding would show up here.
  const Duration step{16'666'667};
  FixedTimestep clock{step};

  std::int64_t steps = 0;
  const int frames = 100'000;
  for (int i = 0; i < frames; ++i) {
    steps += clock.advance(7ms);
  }

  const Duration total = frames * Duration{7ms};
  CHECK(steps == total / step);
}

TEST_CASE("FixedTimestep caps the steps after a stall and drops the backlog", "[core][time]") {
  FixedTimestep clock{10ms, 4};

  CHECK(clock.advance(5s) == 4);
  CHECK_THAT(clock.alpha(), WithinAbs(0.0, 1e-12));
  CHECK(clock.advance(10ms) == 1);
}

TEST_CASE("FixedTimestep runs exactly the cap without dropping time", "[core][time]") {
  FixedTimestep clock{10ms, 4};

  CHECK(clock.advance(45ms) == 4);
  CHECK_THAT(clock.alpha(), WithinAbs(0.5, 1e-12));
}

TEST_CASE("FixedTimestep survives the longest possible frame time", "[core][time]") {
  // Adding Duration::max() to the banked time would overflow a signed integer.
  FixedTimestep clock{10ns, 4};

  CHECK(clock.advance(1ns) == 0);
  CHECK(clock.advance(Duration::max()) == 4);
  CHECK_THAT(clock.alpha(), WithinAbs(0.0, 1e-12));
  CHECK(clock.advance(10ns) == 1);
}

TEST_CASE("FixedTimestep survives the longest possible step", "[core][time]") {
  FixedTimestep clock{Duration::max()};

  CHECK(clock.advance(Duration::max() - 1ns) == 0);
  // One nanosecond short of a full step: both counts round to the same double.
  CHECK(clock.alpha() < 1.0);
  CHECK(clock.advance(Duration::max() - 1ns) == 1);
  CHECK(clock.advance(2ns) == 1);
  CHECK(clock.advance(Duration::zero()) == 0);
}

TEST_CASE("FixedTimestep ignores negative frame times", "[core][time]") {
  FixedTimestep clock{10ms};

  CHECK(clock.advance(6ms) == 0);
  CHECK(clock.advance(-1s) == 0);
  CHECK_THAT(clock.alpha(), WithinAbs(0.6, 1e-12));
}

TEST_CASE("FixedTimestep reports its step length", "[core][time]") {
  const FixedTimestep clock{20ms};

  CHECK(clock.step() == 20ms);
  CHECK_THAT(clock.step_seconds(), WithinAbs(0.02, 1e-12));
}

TEST_CASE("FixedTimestep rejects a non-positive step or step limit", "[core][time]") {
  CHECK_THROWS_AS(FixedTimestep{0ms}, std::invalid_argument);
  CHECK_THROWS_AS(FixedTimestep{-10ms}, std::invalid_argument);
  CHECK_THROWS_AS((FixedTimestep{10ms, 0}), std::invalid_argument);
}

// The class is constexpr, so it can also be checked at compile time.
static_assert([] {
  FixedTimestep clock{10ms};
  return clock.advance(25ms) == 2 && clock.alpha() == 0.5;
}());

// Undefined behaviour is not allowed in a constant expression, so this would fail
// to compile if any step of advance() overflowed.
static_assert([] {
  FixedTimestep clock{10ns, 4};
  return clock.advance(1ns) == 0 && clock.advance(Duration::max()) == 4 && clock.alpha() == 0.0;
}());
