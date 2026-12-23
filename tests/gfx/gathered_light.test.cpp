#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Approx;
using Catch::Matchers::ContainsSubstring;

namespace {

// The compiled shaders of the two passes.
struct Code {
  std::vector<std::uint32_t> gather =
      load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "gather-light.spv");
  std::vector<std::uint32_t> sum =
      load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "sum-light.spv");
};

// A sky that is not the same all the way round: three colours by height, and
// a warm glow low on one side, as a sky has round a low sun.
glm::vec3 lopsided_sky(glm::vec3 direction) {
  const Surroundings colours{.overhead = {0.10F, 0.25F, 0.70F},
                             .horizon = {0.60F, 0.65F, 0.70F},
                             .below = {0.12F, 0.10F, 0.08F}};
  const float towards_glow =
      std::max(0.0F, glm::dot(direction, glm::normalize(glm::vec3{1.0F, 0.2F, 0.3F})));
  return colours.towards(direction) + glm::vec3{1.6F, 0.9F, 0.3F} * std::pow(towards_glow, 6.0F);
}

// The picture as the GPU holds it: each number rounded to a half-float.
CubeImage as_held(CubeImage picture) {
  for (glm::vec3 &pixel : picture.pixels) {
    pixel = {from_half_float(half_float(pixel.x)), from_half_float(half_float(pixel.y)),
             from_half_float(half_float(pixel.z))};
  }
  return picture;
}

// Gathers the matt light of `picture` on the GPU and brings it back by way of
// a buffer, `offset` bytes into it.
MattLight gathered_on_gpu(const Device &device, const GatheredLight &light,
                          const CubeImage &picture, std::size_t offset = 0) {
  const CubeTexture given{device, std::span{&picture, 1}};
  const ScreenSource source = light.source_from(given.view());
  const Buffer buffer{device, offset + GatheredLight::byte_count,
                      vk::BufferUsageFlagBits::eTransferDst};
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    light.gather(commands, source);
    light.copy_into(commands, buffer.handle(), offset);
  });
  return matt_light_from(buffer.bytes().subspan(offset));
}

void check_close(glm::vec3 actual, glm::vec3 expected, float margin) {
  CAPTURE(actual.x, actual.y, actual.z, expected.x, expected.y, expected.z);
  CHECK(actual.x == Approx(expected.x).margin(margin));
  CHECK(actual.y == Approx(expected.y).margin(margin));
  CHECK(actual.z == Approx(expected.z).margin(margin));
}

} // namespace

TEST_CASE("The GPU gathers the matt light of the surroundings as the CPU does",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  // As many pixels a side as the GPU gathers directions, so that the two
  // sums are over the same pixels.
  const CubeImage picture = as_held(make_cube(GatheredLight::side, lopsided_sky));

  {
    const GatheredLight light{*device, code.gather, code.sum};
    const MattLight on_gpu = gathered_on_gpu(*device, light, picture);
    const MattLight on_cpu = matt_light(picture);

    // The same sum over the same pixels: the nine numbers agree to a
    // thousandth, in light that runs from 0.1 to 2.
    for (std::size_t i = 0; i < on_cpu.size(); ++i) {
      CAPTURE(i);
      check_close(on_gpu[i], on_cpu[i], 0.001F);
    }
    // And so does what a surface makes of them, whichever way it faces.
    for (const glm::vec3 normal : {glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{0.0F, -1.0F, 0.0F},
                                   glm::normalize(glm::vec3{1.0F, 0.2F, 0.3F}),
                                   glm::normalize(glm::vec3{-1.0F, 0.5F, -2.0F})}) {
      check_close(matt_light_on(on_gpu, normal), matt_light_on(on_cpu, normal), 0.002F);
    }
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A bigger picture's matt light is gathered from every pixel, four at a time",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  // Four times as many pixels a side: the GPU reads where four pixels meet,
  // and the CPU every pixel.
  const CubeImage picture = as_held(make_cube(4 * GatheredLight::side, lopsided_sky));

  {
    const GatheredLight light{*device, code.gather, code.sum};
    const MattLight on_gpu = gathered_on_gpu(*device, light, picture);
    const MattLight on_cpu = matt_light(picture);
    // Within a five-hundredth, in light that runs from 0.1 to 2, whichever
    // way a surface faces: every pixel is in both sums, weighed four at a
    // time in the one and singly in the other.
    for (const glm::vec3 normal : {glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{0.0F, -1.0F, 0.0F},
                                   glm::normalize(glm::vec3{1.0F, 0.2F, 0.3F}),
                                   glm::normalize(glm::vec3{-1.0F, 0.5F, -2.0F})}) {
      check_close(matt_light_on(on_gpu, normal), matt_light_on(on_cpu, normal), 0.002F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("No pixel's light is skipped, however sharp the picture", "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  // Stripes two pixels wide, white and black, set so that reading one place
  // in every four by four pixels would land on black every time and find no
  // light at all. At the biggest size whose every pixel is counted, and at
  // half of it.
  for (const std::uint32_t size : {GatheredLight::whole_up_to / 2, GatheredLight::whole_up_to}) {
    CubeImage picture{.size = size, .pixels = std::vector<glm::vec3>(std::size_t{6} * size * size)};
    for (std::size_t pixel = 0; pixel < picture.pixels.size(); ++pixel) {
      const std::size_t across = pixel % size;
      picture.pixels[pixel] = glm::vec3{across % 4 == 0 || across % 4 == 3 ? 1.0F : 0.0F};
    }
    const GatheredLight light{*device, code.gather, code.sum};
    const MattLight on_gpu = gathered_on_gpu(*device, light, picture);
    const MattLight on_cpu = matt_light(picture);
    CAPTURE(size);
    // Half the pixels are white: half the light of a white sky, which is 1
    // on a surface facing any way.
    CHECK(matt_light_on(on_cpu, {0.0F, 1.0F, 0.0F}).x == Approx(0.5F).margin(0.01F));
    for (std::size_t i = 0; i < on_cpu.size(); ++i) {
      CAPTURE(i);
      check_close(on_gpu[i], on_cpu[i], 0.002F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("No pixel is left out of a picture whose side is not a multiple of 16",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  const GatheredLight light{*device, code.gather, code.sum};
  // One pixel lit and the rest black, the pixel in several places: near a
  // corner, in the middle, at an edge. Reading at a whole number of places
  // rounded down would leave some of these between two reads and find no
  // light at all.
  for (const std::uint32_t size : {40U, 47U, 100U}) {
    for (const auto [across, down] :
         {std::pair{2U, 5U}, std::pair{17U, 30U}, std::pair{size - 1, 0U}, std::pair{22U, 23U}}) {
      CubeImage picture{.size = size,
                        .pixels = std::vector<glm::vec3>(std::size_t{6} * size * size)};
      picture.pixels[std::size_t{down} * size + across] = glm::vec3{1000.0F};
      const float on_gpu = gathered_on_gpu(*device, light, picture)[0].x;
      const float on_cpu = matt_light(picture)[0].x;
      CAPTURE(size, across, down, on_gpu, on_cpu);
      // The first of the nine numbers is the light from every side, added
      // up. The pixel is in it, but not at the weight the CPU gives it: the
      // reads do not fall evenly on such a picture's pixels, and a pixel
      // midway between two counts for little (a seventh, at the least
      // here). Only a side that is a multiple of 16 is counted evenly.
      REQUIRE(on_cpu > 0.0F);
      CHECK(on_gpu > 0.05F * on_cpu);
      CHECK(on_gpu < 4.0F * on_cpu);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Light that is the same from everywhere lights a matt surface the same on the GPU",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  // Each a number a half-float holds exactly.
  const glm::vec3 colour{0.25F, 0.5F, 0.75F};

  {
    const GatheredLight light{*device, code.gather, code.sum};
    const MattLight gathered =
        gathered_on_gpu(*device, light, make_cube(8, [&](glm::vec3) { return colour; }));
    check_close(matt_light_on(gathered, {0.0F, 1.0F, 0.0F}), colour, 0.002F);
    check_close(matt_light_on(gathered, glm::normalize(glm::vec3{1.0F, -2.0F, 0.5F})), colour,
                0.002F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The gathered light can be worked out again and copied part-way into a buffer",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  const CubeImage first = as_held(make_cube(GatheredLight::side, lopsided_sky));
  const CubeImage second = as_held(
      make_cube(GatheredLight::side, [](glm::vec3 direction) { return lopsided_sky(-direction); }));

  {
    const GatheredLight light{*device, code.gather, code.sum};
    // A frame's numbers sit part-way into the buffer its shaders read.
    constexpr std::size_t offset = 64;
    const MattLight one = gathered_on_gpu(*device, light, first, offset);
    const MattLight two = gathered_on_gpu(*device, light, second, offset);
    const MattLight expected_one = matt_light(first);
    const MattLight expected_two = matt_light(second);
    for (std::size_t i = 0; i < one.size(); ++i) {
      CAPTURE(i);
      check_close(one[i], expected_one[i], 0.001F);
      check_close(two[i], expected_two[i], 0.001F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The gathered light is copied to a whole number of pixels into a buffer",
          "[gfx][gathered_light]") {
  const auto device = open_device({.validation = Validation::Required});
  const Code code;
  const GatheredLight light{*device, code.gather, code.sum};
  const Buffer buffer{*device, 4 + GatheredLight::byte_count,
                      vk::BufferUsageFlagBits::eTransferDst};
  // Refused before anything is recorded: nothing has been gathered here,
  // and nothing needs to have been.
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(light.copy_into(commands, buffer.handle(), 4),
                      ContainsSubstring("a multiple of 16 bytes"));
  });
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The nine numbers are read from bytes enough to hold them", "[gfx][gathered_light]") {
  const std::array<std::byte, GatheredLight::byte_count - 1> too_few{};
  CHECK_THROWS_WITH(matt_light_from(too_few), ContainsSubstring("take 144 bytes"));
  const std::array<std::byte, GatheredLight::byte_count> nothing{};
  CHECK(matt_light_from(nothing) == MattLight{});
}
