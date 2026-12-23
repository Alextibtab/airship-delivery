#include <catch2/catch_test_macros.hpp>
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

std::vector<std::uint32_t> blur_code() {
  return load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "blur-cube.spv");
}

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

// Blurs `picture` on the GPU and copies every level back.
std::vector<CubeImage> blurred_on_gpu(const Device &device, const LightCube &cube,
                                      const CubeImage &picture) {
  const CubeTexture given{device, std::span{&picture, 1}};
  const ScreenSource source = cube.source_from(given.view());
  run_commands(device,
               [&](const vk::raii::CommandBuffer &commands) { cube.blur(commands, source); });
  std::vector<CubeImage> levels;
  levels.reserve(cube.reflections().mip_levels());
  for (std::uint32_t level = 0; level < cube.reflections().mip_levels(); ++level) {
    levels.push_back(cube.reflections().read_back(level));
  }
  return levels;
}

// The largest difference between two pictures, in any of red, green and blue.
// A difference that is not a number counts as endlessly far: std::max never
// picks one, so without the check a picture full of them would pass for the
// same as any other.
float furthest_apart(const CubeImage &a, const CubeImage &b) {
  REQUIRE(a.size == b.size);
  REQUIRE(a.pixels.size() == b.pixels.size());
  float furthest = 0.0F;
  for (std::size_t i = 0; i < a.pixels.size(); ++i) {
    const glm::vec3 apart = glm::abs(a.pixels[i] - b.pixels[i]);
    for (const float part : {apart.x, apart.y, apart.z}) {
      if (!std::isfinite(part)) {
        return std::numeric_limits<float>::infinity();
      }
      furthest = std::max(furthest, part);
    }
  }
  return furthest;
}

} // namespace

TEST_CASE("The GPU blurs a picture of the surroundings as the CPU does", "[gfx][light_cube]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code = blur_code();
  const CubeImage picture = as_held(make_cube(32, lopsided_sky));
  constexpr std::uint32_t levels = 5;

  {
    // As many samples as the CPU takes, so that the two sums are the same sum.
    const LightCube cube{*device,
                         {.blur_code = code, .size = 32, .levels = levels, .samples = 256}};
    const std::vector<CubeImage> on_gpu = blurred_on_gpu(*device, cube, picture);
    const std::vector<CubeImage> on_cpu = blurred_by_roughness(picture, levels);

    REQUIRE(on_gpu.size() == levels);
    // The first level is the picture itself.
    CHECK(furthest_apart(on_gpu[0], picture) < 0.002F);
    // The others are the CPU's to within a few thousandths, in light that
    // runs from 0.1 to 2 (0.002 apart at most, when this was written). They
    // are not the same to the last digit: the GPU blends across the edge
    // between two faces where the CPU's reading stops at it, and it holds its
    // answers as half-floats.
    for (std::uint32_t level = 1; level < levels; ++level) {
      CAPTURE(level);
      CHECK(on_gpu[level].size == 32U >> level);
      CHECK(furthest_apart(on_gpu[level], on_cpu[level]) < 0.006F);
    }
    // And the blur is a blur: the glow's brightest pixel is dimmer at each
    // level than at the one before.
    const auto brightest = [](const CubeImage &image) {
      return std::ranges::max(image.pixels, {}, [](glm::vec3 pixel) { return pixel.x; }).x;
    };
    for (std::uint32_t level = 1; level < levels; ++level) {
      CAPTURE(level);
      CHECK(brightest(on_gpu[level]) < brightest(on_gpu[level - 1]));
    }
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A quarter of the CPU's samples blur a sky nearly as well", "[gfx][light_cube]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code = blur_code();
  const CubeImage picture = as_held(make_cube(64, lopsided_sky));
  constexpr std::uint32_t levels = 5;

  {
    // The sizes and the number of samples a LightCube has unless told
    // otherwise: what the game will use.
    const LightCube cube{*device, {.blur_code = code}};
    const std::vector<CubeImage> on_gpu = blurred_on_gpu(*device, cube, picture);
    const std::vector<CubeImage> on_cpu = blurred_by_roughness(picture, levels);

    REQUIRE(on_gpu.size() == levels);
    float furthest = 0.0F;
    for (std::uint32_t level = 1; level < levels; ++level) {
      furthest = std::max(furthest, furthest_apart(on_gpu[level], on_cpu[level]));
    }
    // 0.047 when this was written, in light that runs from 0.1 to 2.
    CHECK(furthest < 0.06F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Light that is the same from everywhere is still one colour when blurred on the GPU",
          "[gfx][light_cube]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code = blur_code();
  // Each a number a half-float holds exactly.
  const glm::vec3 colour{0.25F, 0.5F, 0.75F};

  {
    const LightCube cube{*device, {.blur_code = code, .size = 16, .levels = 5}};
    for (const CubeImage &level :
         blurred_on_gpu(*device, cube, make_cube(8, [&](glm::vec3) { return colour; }))) {
      CAPTURE(level.size);
      CHECK(std::ranges::all_of(level.pixels, [&](glm::vec3 pixel) {
        return glm::all(glm::lessThan(glm::abs(pixel - colour), glm::vec3{0.001F}));
      }));
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cube blurred on the GPU can be filled again from another picture",
          "[gfx][light_cube]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code = blur_code();
  const CubeImage first = as_held(make_cube(16, lopsided_sky));
  const CubeImage second =
      as_held(make_cube(16, [](glm::vec3 direction) { return lopsided_sky(-direction); }));

  {
    const LightCube cube{*device, {.blur_code = code, .size = 16, .levels = 3, .samples = 256}};
    // The first filling is read back, which is a use of every level between
    // the two fillings, as a frame that drew with it would be.
    CHECK(furthest_apart(blurred_on_gpu(*device, cube, first)[0], first) < 0.002F);
    const std::vector<CubeImage> again = blurred_on_gpu(*device, cube, second);
    CHECK(furthest_apart(again[0], second) < 0.002F);
    CHECK(furthest_apart(again[2], blurred_by_roughness(second, 3)[2]) < 0.006F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cube to blur on the GPU needs a size, levels that fit it, and samples",
          "[gfx][light_cube]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code = blur_code();

  CHECK_THROWS_WITH((LightCube{*device, {.blur_code = code, .size = 0}}),
                    ContainsSubstring("cannot be given"));
  // 16 can be halved into 5 levels: 16, 8, 4, 2 and 1.
  CHECK_NOTHROW(LightCube{*device, {.blur_code = code, .size = 16, .levels = 5}});
  CHECK_THROWS_WITH((LightCube{*device, {.blur_code = code, .size = 16, .levels = 6}}),
                    ContainsSubstring("16 pixels a side cannot be given 6 levels"));
  CHECK_THROWS_WITH((LightCube{*device, {.blur_code = code, .size = 16, .samples = 0}}),
                    ContainsSubstring("at least one sample"));
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
