#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// Pixels of one colour each, for a picture two pixels wide and two high.
std::vector<std::byte> two_by_two(std::array<std::uint8_t, 4> top_left,
                                  std::array<std::uint8_t, 4> top_right,
                                  std::array<std::uint8_t, 4> bottom_left,
                                  std::array<std::uint8_t, 4> bottom_right) {
  std::vector<std::byte> pixels;
  for (const auto &pixel : {top_left, top_right, bottom_left, bottom_right}) {
    for (const std::uint8_t channel : pixel) {
      pixels.push_back(std::byte{channel});
    }
  }
  return pixels;
}

// Every byte different, so that a copy that mixes up rows, columns or channels
// cannot pass.
std::vector<std::byte> counting_pixels(vk::Extent2D extent) {
  std::vector<std::byte> pixels(static_cast<std::size_t>(extent.width) * extent.height * 4);
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    pixels[index] = static_cast<std::byte>(index * 7 % 251);
  }
  return pixels;
}

int channel(std::span<const std::byte> pixels, std::size_t index) {
  return std::to_integer<int>(pixels[index]);
}

constexpr std::array<std::uint8_t, 4> black{0, 0, 0, 255};
constexpr std::array<std::uint8_t, 4> white{255, 255, 255, 255};

} // namespace

TEST_CASE("A picture is halved until it is one pixel", "[gfx][texture]") {
  CHECK(full_mip_levels({.width = 1, .height = 1}) == 1);
  CHECK(full_mip_levels({.width = 2, .height = 1}) == 2);
  CHECK(full_mip_levels({.width = 256, .height = 256}) == 9);
  // The longer side decides, and odd sizes round down: 300, 150, 75, 37, ...
  CHECK(full_mip_levels({.width = 300, .height = 100}) == 9);
}

TEST_CASE("A texture holds exactly the pixels it was given", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto colour_space = GENERATE(ColourSpace::Srgb, ColourSpace::Linear);
  const vk::Extent2D extent{.width = 5, .height = 3};
  const std::vector<std::byte> pixels = counting_pixels(extent);

  {
    const Texture texture{
        *device, pixels, {.extent = extent, .colour_space = colour_space, .mipmaps = false}};

    CHECK(texture.extent() == extent);
    CHECK(texture.mip_levels() == 1);
    CHECK(texture.format() == (colour_space == ColourSpace::Srgb ? vk::Format::eR8G8B8A8Srgb
                                                                 : vk::Format::eR8G8B8A8Unorm));
    CHECK(texture.view() != nullptr);
    // Copying in and out converts nothing, whichever way the numbers are read.
    CHECK(texture.read_back() == pixels);
    // The staging buffer used for the upload is gone again.
    CHECK(memory_usage(*device).allocations == 1);
  }

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A texture's smaller copies go down to one pixel", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::Extent2D extent{.width = 40, .height = 12};

  const Texture texture{*device, counting_pixels(extent), {.extent = extent}};

  REQUIRE(texture.mip_levels() == 6);
  CHECK(texture.extent(1) == vk::Extent2D{.width = 20, .height = 6});
  CHECK(texture.extent(4) == vk::Extent2D{.width = 2, .height = 1});
  CHECK(texture.extent(5) == vk::Extent2D{.width = 1, .height = 1});
  CHECK(texture.read_back(1).size() == 20U * 6U * 4U);
  CHECK(texture.read_back(5).size() == 4U);
  CHECK_THROWS_AS(texture.extent(6), Error);
  CHECK_THROWS_AS(texture.read_back(6), Error);
  // Reading back leaves the texture usable: the full picture is still there.
  CHECK(texture.read_back() == counting_pixels(extent));
  CHECK(device->validation_message_count() == 0);
}

// Half black and half white. As plain numbers the average is 127 or 128. As
// light it is also half, but sRGB stores half the light as 188: the smaller
// copy of an sRGB texture has to be the brightness you would see from far
// away, not the average of the stored numbers.
TEST_CASE("Smaller copies are averaged as light", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::byte> pixels = two_by_two(black, white, white, black);

  SECTION("a linear texture averages the numbers") {
    const Texture texture{
        *device,
        pixels,
        {.extent = {.width = 2, .height = 2}, .colour_space = ColourSpace::Linear}};
    const std::vector<std::byte> smallest = texture.read_back(1);

    REQUIRE(smallest.size() == 4);
    CHECK(std::abs(channel(smallest, 0) - 128) <= 1);
    CHECK(std::abs(channel(smallest, 1) - 128) <= 1);
    CHECK(std::abs(channel(smallest, 2) - 128) <= 1);
    CHECK(channel(smallest, 3) == 255);
  }
  SECTION("an sRGB texture averages the brightness") {
    const Texture texture{*device, pixels, {.extent = {.width = 2, .height = 2}}};
    const std::vector<std::byte> smallest = texture.read_back(1);

    REQUIRE(smallest.size() == 4);
    CHECK(std::abs(channel(smallest, 0) - 188) <= 2);
    CHECK(std::abs(channel(smallest, 1) - 188) <= 2);
    CHECK(std::abs(channel(smallest, 2) - 188) <= 2);
    // Alpha is never sRGB.
    CHECK(channel(smallest, 3) == 255);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A texture refuses pixels that do not match its size", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::byte> pixels = two_by_two(black, white, white, black);

  CHECK_THROWS_AS((Texture{*device, pixels, {.extent = {.width = 2, .height = 3}}}), Error);
  CHECK_THROWS_AS((Texture{*device, pixels, {.extent = {.width = 0, .height = 2}}}), Error);
  CHECK_THROWS_AS((Texture{*device, {}, {.extent = {.width = 2, .height = 2}}}), Error);
  // The pixels are checked before the GPU is asked for anything. An image this
  // large is more than any GPU allows, and asking for it would be reported by
  // the validation layers, which the last line checks.
  CHECK_THROWS_WITH(
      (Texture{*device, pixels, {.extent = {.width = 1'000'000, .height = 1'000'000}}}),
      ContainsSubstring("bytes of pixels"));
  // A size whose count of bytes does not fit in 64 bits: 2^31 pixels each way
  // is 2^64 bytes, which wraps round to none.
  CHECK_THROWS_WITH((Texture{*device, {}, {.extent = {.width = 1U << 31, .height = 1U << 31}}}),
                    ContainsSubstring("bytes of pixels"));
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
