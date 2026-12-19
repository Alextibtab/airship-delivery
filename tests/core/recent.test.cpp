#include <catch2/catch_test_macros.hpp>

import std;
import airship.core;

using airship::core::Recent;

namespace {

std::vector<int> listed(Recent<int, 3> &recent) {
  const std::span<const int> values = recent.in_order();
  return {values.begin(), values.end()};
}

} // namespace

TEST_CASE("Recent numbers are kept oldest first, and the oldest go", "[core][recent]") {
  Recent<int, 3> recent;
  CHECK(recent.size() == 0);
  CHECK(listed(recent).empty());
  CHECK(recent.largest() == 0);

  recent.put(5);
  recent.put(9);
  CHECK(recent.size() == 2);
  CHECK(listed(recent) == std::vector{5, 9});

  recent.put(2);
  CHECK(listed(recent) == std::vector{5, 9, 2});
  // Full: the next lets the oldest go, and so on round.
  recent.put(7);
  CHECK(recent.size() == 3);
  CHECK(listed(recent) == std::vector{9, 2, 7});
  recent.put(1);
  recent.put(4);
  CHECK(listed(recent) == std::vector{7, 1, 4});
  recent.put(8);
  CHECK(listed(recent) == std::vector{1, 4, 8});
  CHECK(recent.largest() == 8);
  recent.put(0);
  recent.put(0);
  CHECK(recent.largest() == 8);
  recent.put(0);
  CHECK(recent.largest() == 0);
}

TEST_CASE("A record of one keeps the last", "[core][recent]") {
  Recent<float, 1> recent;
  recent.put(1.5F);
  recent.put(2.5F);
  const std::span<const float> values = recent.in_order();
  REQUIRE(values.size() == 1);
  CHECK(values.front() == 2.5F);
}
