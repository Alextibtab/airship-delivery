#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import vulkan;
import airship.core;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// Whether two bytes are the same to within one step: a GPU may round a
// colour that falls between two bytes either way.
bool about(std::uint8_t byte, int wanted) {
  return std::abs(static_cast<int>(byte) - wanted) <= 1;
}

} // namespace

TEST_CASE("The four usual formats of a window's images can be kept, and no other",
          "[gfx][capture]") {
  CHECK(can_capture(vk::Format::eB8G8R8A8Srgb));
  CHECK(can_capture(vk::Format::eB8G8R8A8Unorm));
  CHECK(can_capture(vk::Format::eR8G8B8A8Srgb));
  CHECK(can_capture(vk::Format::eR8G8B8A8Unorm));
  CHECK_FALSE(can_capture(vk::Format::eA2B10G10R10UnormPack32));
  CHECK_FALSE(can_capture(vk::Format::eR16G16B16A16Sfloat));
  CHECK_FALSE(can_capture(vk::Format::eUndefined));
}

TEST_CASE("A kept frame comes back as red, green, blue, whatever order the image keeps them in",
          "[gfx][capture][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::Format format = GENERATE(vk::Format::eR8G8B8A8Unorm, vk::Format::eB8G8R8A8Unorm);
  CAPTURE(vk::to_string(format));
  Capture capture{*device, {.width = 5, .height = 3}, format};
  CHECK(capture.extent() == vk::Extent2D{.width = 5, .height = 3});
  CHECK(capture.format() == format);

  // Cleared to a colour with a different amount of each, and half see-through.
  bool drew = false;
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    capture.record(commands, {1.0F, 0.5F, 0.25F, 0.5F}, [&] { drew = true; });
  });
  CHECK(drew);

  const Pixels pixels = capture.pixels();
  CHECK(pixels.size == airship::core::Extent{.width = 5, .height = 3});
  REQUIRE(pixels.rgba.size() == std::size_t{5} * 3 * 4);
  for (std::size_t i = 0; i < pixels.rgba.size(); i += 4) {
    CHECK(pixels.rgba[i] == 255);
    CHECK(about(pixels.rgba[i + 1], 128));
    CHECK(about(pixels.rgba[i + 2], 64));
    // A picture of a frame is never see-through, whatever was drawn.
    CHECK(pixels.rgba[i + 3] == 255);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A frame kept in an sRGB image comes back as a screen is sent it",
          "[gfx][capture][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Capture capture{*device, {.width = 2, .height = 2}, vk::Format::eB8G8R8A8Srgb};
  // Half as much light as white is 188 of 255 once encoded, not 128.
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    capture.record(commands, {0.5F, 0.0F, 1.0F, 1.0F}, {});
  });
  const Pixels pixels = capture.pixels();
  REQUIRE(pixels.rgba.size() == 16);
  CHECK(about(pixels.rgba[0], 188));
  CHECK(pixels.rgba[1] == 0);
  CHECK(pixels.rgba[2] == 255);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A capture can be kept in again, and holds the later frame", "[gfx][capture][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Capture capture{*device, {.width = 4, .height = 4}, vk::Format::eR8G8B8A8Unorm};
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    capture.record(commands, {1.0F, 0.0F, 0.0F, 1.0F}, {});
  });
  CHECK(capture.pixels().rgba[0] == 255);
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    capture.record(commands, {0.0F, 1.0F, 0.0F, 1.0F}, {});
  });
  const Pixels later = capture.pixels();
  CHECK(later.rgba[0] == 0);
  CHECK(later.rgba[1] == 255);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A capture says what it cannot do", "[gfx][capture][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  CHECK_THROWS_WITH((Capture{*device, {.width = 4, .height = 4}, vk::Format::eR16G16B16A16Sfloat}),
                    ContainsSubstring("cannot be kept"));
  CHECK_THROWS_WITH((Capture{*device, {.width = 0, .height = 4}, vk::Format::eR8G8B8A8Unorm}),
                    ContainsSubstring("no area"));
  const Capture capture{*device, {.width = 4, .height = 4}, vk::Format::eR8G8B8A8Unorm};
  CHECK_THROWS_WITH(capture.pixels(), ContainsSubstring("No frame has been kept"));
  CHECK(device->validation_message_count() == 0);
}
