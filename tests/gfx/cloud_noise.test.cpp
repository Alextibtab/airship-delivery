#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

namespace {

constexpr int size = static_cast<int>(CloudNoise::size);

// The biggest difference in any of the four numbers.
float furthest_apart(glm::vec4 a, glm::vec4 b) {
  const glm::vec4 apart = glm::abs(a - b);
  return std::max({apart.x, apart.y, apart.z, apart.w});
}

} // namespace

TEST_CASE("The cloud noise repeats, with no seam where it meets itself", "[gfx][cloud_noise]") {
  // A block further along any way holds the same.
  for (const glm::ivec3 place :
       {glm::ivec3{0, 0, 0}, glm::ivec3{17, 40, 95}, glm::ivec3{95, 3, 60}}) {
    CAPTURE(place.x, place.y, place.z);
    CHECK(cloud_noise_at(place + glm::ivec3{size, 0, 0}) == cloud_noise_at(place));
    CHECK(cloud_noise_at(place + glm::ivec3{0, -size, 0}) == cloud_noise_at(place));
    CHECK(cloud_noise_at(place + glm::ivec3{0, 0, 2 * size}) == cloud_noise_at(place));
  }
  // And the step from the block's last pixel to its first is no bigger than
  // the steps between neighbours inside it, along a line through it each
  // way.
  for (int axis = 0; axis < 3; ++axis) {
    const auto along = [&](int step) {
      glm::ivec3 place{31, 52, 77};
      place[axis] = step;
      return cloud_noise_at(place);
    };
    float biggest_inside = 0.0F;
    for (int step = 0; step + 1 < size; ++step) {
      biggest_inside = std::max(biggest_inside, furthest_apart(along(step), along(step + 1)));
    }
    CAPTURE(axis, biggest_inside);
    CHECK(furthest_apart(along(size - 1), along(size)) <= biggest_inside);
  }
}

TEST_CASE("Each of the cloud noise's four numbers is the lumpiness it is meant to be",
          "[gfx][cloud_noise]") {
  // Looked at along three lines through the block, each way.
  glm::vec4 least{1.0F};
  glm::vec4 most{0.0F};
  glm::vec4 total{0.0F};
  glm::vec4 changes{0.0F};
  int count = 0;
  for (int axis = 0; axis < 3; ++axis) {
    for (const glm::ivec3 through :
         {glm::ivec3{5, 5, 5}, glm::ivec3{40, 71, 22}, glm::ivec3{88, 30, 63}}) {
      glm::vec4 before = cloud_noise_at(through);
      for (int step = 1; step <= size; ++step) {
        glm::ivec3 place = through;
        place[axis] += step;
        const glm::vec4 here = cloud_noise_at(place);
        least = glm::min(least, here);
        most = glm::max(most, here);
        total += here;
        changes += glm::abs(here - before);
        before = here;
        ++count;
      }
    }
  }
  const glm::vec4 mean = total / static_cast<float>(count);
  for (int number = 0; number < 4; ++number) {
    CAPTURE(number, least[number], most[number], mean[number], changes[number]);
    // Every number stays from 0 to 1, and uses a good part of that.
    CHECK(least[number] >= 0.0F);
    CHECK(most[number] <= 1.0F);
    CHECK(most[number] - least[number] > 0.4F);
  }
  // The value noise sits about the middle.
  CHECK(mean.x > 0.4F);
  CHECK(mean.x < 0.6F);
  // And each is finer than the one before it: it changes more from one pixel
  // to the next.
  CHECK(changes.y > changes.x);
  CHECK(changes.z > 1.5F * changes.y);
  CHECK(changes.w > 1.5F * changes.z);
}

TEST_CASE("The GPU fills the cloud noise as the CPU works it out", "[gfx][cloud_noise][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::uint32_t> code =
      load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "cloud-noise.spv");
  {
    const CloudNoise noise{*device, code};
    CHECK(noise.picture().depth() == CloudNoise::size);
    const std::vector<std::array<std::uint8_t, 4>> block = noise.read_back();
    REQUIRE(block.size() == std::size_t{CloudNoise::size} * CloudNoise::size * CloudNoise::size);
    // Every seventh place each way, corners and edges among them: within
    // one part in 255 of the CPU's, which is the rounding to a byte (0.6 of
    // a part at most, when this was written).
    int checked = 0;
    float worst = 0.0F;
    for (int in = 0; in < size; in += 7) {
      for (int down = 0; down < size; down += 7) {
        for (int across = 0; across < size; across += 7) {
          const auto &held = block[(static_cast<std::size_t>(in) * CloudNoise::size +
                                    static_cast<std::size_t>(down)) *
                                       CloudNoise::size +
                                   static_cast<std::size_t>(across)];
          const glm::vec4 on_gpu = glm::vec4{held[0], held[1], held[2], held[3]} / 255.0F;
          worst = std::max(worst, furthest_apart(on_gpu, cloud_noise_at({across, down, in})));
          ++checked;
        }
      }
    }
    CAPTURE(checked, worst);
    CHECK(checked == 14 * 14 * 14);
    CHECK(worst <= 1.0F / 255.0F);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
