#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A shade that is the same everywhere holds the share it was given",
          "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    const auto held = [&](const PlainShade &shade) {
      const std::vector<std::byte> pixel = shade.picture().read_back();
      REQUIRE(pixel.size() == 4);
      return std::to_integer<int>(pixel[0]);
    };
    // With nothing said, all of the sun gets through.
    CHECK(held(PlainShade{*device}) == 255);
    CHECK(held(PlainShade{*device, 0.2F}) == 51);
    // Held to what a share can be.
    CHECK(held(PlainShade{*device, -3.0F}) == 0);
    CHECK(held(PlainShade{*device, 7.0F}) == 255);
    CHECK_THROWS_AS((PlainShade{*device, std::numeric_limits<float>::quiet_NaN()}), Error);
    CHECK_THROWS_AS((PlainShade{*device, std::numeric_limits<float>::infinity()}), Error);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
