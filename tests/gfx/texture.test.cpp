#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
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
  CHECK(texture.read_back(1).size() == 20UZ * 6 * 4);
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

TEST_CASE("A number is kept in half the room, to the nearest it can hold", "[gfx][texture]") {
  // The bit patterns are from the IEEE 754 standard's 16-bit format.
  CHECK(half_float(0.0F) == 0x0000);
  CHECK(half_float(-0.0F) == 0x8000);
  CHECK(half_float(1.0F) == 0x3C00);
  CHECK(half_float(-2.0F) == 0xC000);
  CHECK(half_float(0.5F) == 0x3800);
  CHECK(half_float(65504.0F) == 0x7BFF);                    // the largest
  CHECK(half_float(0.00006103515625F) == 0x0400);           // the smallest ordinary one, 2^-14
  CHECK(half_float(0.000000059604644775390625F) == 0x0001); // the smallest of all, 2^-24
  CHECK(half_float(1.0F / 3.0F) == 0x3555);

  SECTION("every half comes back as itself") {
    for (std::uint32_t half = 0; half <= 0xFFFF; ++half) {
      const float value = from_half_float(static_cast<std::uint16_t>(half));
      if (std::isfinite(value)) {
        CHECK(half_float(value) == half);
      }
    }
    CHECK(from_half_float(0x3C00) == 1.0F);
    CHECK(from_half_float(0xC000) == -2.0F);
    CHECK(from_half_float(0x7BFF) == 65504.0F);
    CHECK(from_half_float(0x0001) == 0.000000059604644775390625F);
    CHECK(std::isinf(from_half_float(0x7C00)));
    CHECK(std::isnan(from_half_float(0x7E00)));
  }
  SECTION("a number between two halves goes to the nearer, and on a tie to the even one") {
    // The halves next above 1 are 1 + 1/1024 (0x3C01) and 1 + 2/1024 (0x3C02).
    CHECK(half_float(1.0F + 0.4F / 1024.0F) == 0x3C00);
    CHECK(half_float(1.0F + 0.6F / 1024.0F) == 0x3C01);
    CHECK(half_float(1.0F + 0.5F / 1024.0F) == 0x3C00);
    CHECK(half_float(1.0F + 1.5F / 1024.0F) == 0x3C02);
    // Rounding up past the last digit carries into the next power of two.
    CHECK(half_float(2.0F - 0.1F / 1024.0F) == 0x4000);
    // And among the smallest: half of the smallest goes to nothing, a little
    // more to the smallest, one and a half of it to two.
    CHECK(half_float(0.0000000298023223876953125F) == 0x0000);
    CHECK(half_float(0.00000003F) == 0x0001);
    CHECK(half_float(0.0000000894069671630859375F) == 0x0002);
  }
  SECTION("too big is the largest half, never infinity") {
    CHECK(half_float(65519.0F) == 0x7BFF);
    CHECK(half_float(65520.0F) == 0x7BFF);
    CHECK(half_float(1.0e30F) == 0x7BFF);
    CHECK(half_float(std::numeric_limits<float>::infinity()) == 0x7BFF);
    CHECK(half_float(-std::numeric_limits<float>::infinity()) == 0xFBFF);
    CHECK(std::isnan(from_half_float(half_float(std::numeric_limits<float>::quiet_NaN()))));
  }
}

TEST_CASE("A cube texture holds every face and level it was given", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});

  // Every value different, and all of them numbers a half-float holds
  // exactly, so that a copy that mixes up levels, faces, rows, columns or
  // channels cannot pass. Some are brighter than white.
  std::vector<CubeImage> levels;
  float next = 0.0F;
  for (const std::uint32_t size : {4U, 2U, 1U}) {
    CubeImage level{.size = size, .pixels = {}};
    for (std::uint32_t pixel = 0; pixel < 6 * size * size; ++pixel) {
      level.pixels.emplace_back(next, next + 0.25F, next + 0.5F);
      next += 0.75F;
    }
    levels.push_back(std::move(level));
  }

  {
    const CubeTexture texture{*device, levels};

    CHECK(texture.size() == 4);
    CHECK(texture.mip_levels() == 3);
    CHECK(texture.format() == vk::Format::eR16G16B16A16Sfloat);
    CHECK(texture.view() != nullptr);
    for (std::uint32_t level = 0; level < 3; ++level) {
      const CubeImage back = texture.read_back(level);
      CHECK(back.size == levels[level].size);
      CHECK(back.pixels == levels[level].pixels);
    }
    // Reading it leaves it readable.
    CHECK(texture.read_back(1).pixels == levels[1].pixels);
    CHECK_THROWS_AS(texture.read_back(3), Error);
    // The staging buffer has gone; only the cube is left.
    CHECK(memory_usage(*device).allocations == 1);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cube texture takes the blurred copies of some surroundings", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const Surroundings sky{.overhead = {0.10F, 0.25F, 0.70F},
                         .horizon = {0.60F, 0.65F, 0.70F},
                         .below = {0.12F, 0.10F, 0.08F}};
  const std::vector<CubeImage> levels =
      blurred_by_roughness(make_cube(16, [&](glm::vec3 from) { return sky.towards(from); }), 5);

  const CubeTexture texture{*device, levels};

  // Straight up, as the roughest level has it: the same on the GPU as it was
  // worked out, to the three or four digits a half-float keeps.
  const glm::vec3 worked_out = levels[4].at(2, 0, 0);
  const glm::vec3 held = texture.read_back(4).at(2, 0, 0);
  CHECK(std::abs(held.x - worked_out.x) < 0.001F);
  CHECK(std::abs(held.y - worked_out.y) < 0.001F);
  CHECK(std::abs(held.z - worked_out.z) < 0.001F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cube texture refuses levels that do not fit together", "[gfx][texture]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto plain = [](std::uint32_t size) {
    return make_cube(size, [](glm::vec3) { return glm::vec3{0.5F}; });
  };

  CHECK_THROWS_AS((CubeTexture{*device, std::span<const CubeImage>{}}), Error);
  // The second level is not half the first.
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{plain(8), plain(8)}}), Error);
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{plain(8), plain(2)}}), Error);
  // More levels than the first can be halved into.
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{plain(2), plain(1), plain(1)}}), Error);
  // The right size, but pixels missing.
  CubeImage short_of_pixels = plain(4);
  short_of_pixels.pixels.pop_back();
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{short_of_pixels}}), Error);
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{CubeImage{}}}), Error);
  // The right number of pixels for its place, but it says it is another size.
  CubeImage wrong_about_its_size = plain(4);
  wrong_about_its_size.size = 2;
  CHECK_THROWS_AS((CubeTexture{*device, std::vector{plain(8), wrong_about_its_size}}), Error);

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
