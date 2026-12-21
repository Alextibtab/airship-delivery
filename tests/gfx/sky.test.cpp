#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

// A 16-bit "half" float, as the tables hold them, as a float: one bit of
// sign, five of exponent and ten of fraction.
float from_half(std::uint16_t half) {
  const auto exponent = static_cast<int>((std::uint32_t{half} >> 10U) & 0x1FU);
  const auto fraction = static_cast<float>(half & 0x3FF);
  const float sign = (half & 0x8000) != 0 ? -1.0F : 1.0F;
  if (exponent == 0) {
    return sign * std::ldexp(fraction, -24);
  }
  if (exponent == 31) {
    return fraction != 0.0F ? std::numeric_limits<float>::quiet_NaN()
                            : sign * std::numeric_limits<float>::infinity();
  }
  return sign * std::ldexp(fraction + 1024.0F, exponent - 25);
}

// A table as the GPU filled it, copied back: red, green and blue of each
// pixel, row by row.
struct Table {
  vk::Extent2D extent;
  std::vector<glm::vec3> pixels;

  [[nodiscard]] glm::vec3 at(std::uint32_t across, std::uint32_t down) const {
    return pixels.at((std::size_t{down} * extent.width) + across);
  }
};

// Fills the tables for an atmosphere and copies the transmittance table back.
Table transmittance_drawn(const Device &device, const Atmosphere &atmosphere) {
  const std::vector<std::uint32_t> code =
      load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "transmittance.spv");
  const SkyTables tables{device, {.transmittance_code = code}};
  const Image &table = tables.transmittance();
  const vk::Extent2D extent = table.extent();
  const std::size_t count = std::size_t{extent.width} * extent.height;
  const Buffer copy{device, count * 4 * sizeof(std::uint16_t),
                    vk::BufferUsageFlagBits::eTransferDst};
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    tables.draw(commands, atmosphere);
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
        .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
        .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
        .newLayout = vk::ImageLayout::eTransferSrcOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = table.handle(),
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .levelCount = 1,
                             .layerCount = 1},
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    commands.copyImageToBuffer(
        table.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
        vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
            .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
        });
  });
  std::vector<std::uint16_t> halves(count * 4);
  std::memcpy(halves.data(), copy.bytes().data(), halves.size() * sizeof(std::uint16_t));
  Table result{.extent = extent, .pixels = std::vector<glm::vec3>(count)};
  for (std::size_t pixel = 0; pixel < count; ++pixel) {
    result.pixels.at(pixel) = {from_half(halves.at(pixel * 4)), from_half(halves.at(pixel * 4 + 1)),
                               from_half(halves.at(pixel * 4 + 2))};
  }
  return result;
}

// The spot in the table a pixel stands for: the first and last pixels'
// middles are 0 and 1 (transmittance_table_extent).
glm::vec2 spot_of(std::uint32_t across, std::uint32_t down) {
  return {static_cast<float>(across) / static_cast<float>(transmittance_table_extent.width - 1),
          static_cast<float>(down) / static_cast<float>(transmittance_table_extent.height - 1)};
}

} // namespace

TEST_CASE("The atmosphere is sent to the shaders as it is", "[gfx][sky]") {
  Atmosphere air{};
  air.mie_height = 2.0F;
  air.ozone_absorption = {1.0F, 2.0F, 3.0F};
  const AtmosphereConstants constants = atmosphere_constants(air);
  CHECK(constants.mie_height == 2.0F);
  CHECK(constants.ozone_absorption == glm::vec3{1.0F, 2.0F, 3.0F});
  CHECK(constants.rayleigh_scattering == air.rayleigh_scattering);
  CHECK(constants.top_radius == air.top_radius);
}

TEST_CASE("The transmittance table holds what the CPU works out", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const Table table = transmittance_drawn(*device, earth);
  REQUIRE(table.extent == transmittance_table_extent);

  // Every 17th direction and every 7th height, which takes in all four
  // corners: 255 is 15 times 17, and 63 is 9 times 7.
  for (std::uint32_t down = 0; down < table.extent.height; down += 7) {
    for (std::uint32_t across = 0; across < table.extent.width; across += 17) {
      const TablePlace place = transmittance_table_place(earth, spot_of(across, down));
      const glm::vec3 expected = transmittance_to_top(earth, place.height, place.cos_zenith);
      const glm::vec3 drawn = table.at(across, down);
      CAPTURE(across, down, place.height, place.cos_zenith);
      // The GPU adds the air up in 40 steps, in floats, and keeps the result
      // in half floats. Over every pixel of the table, the most it differs
      // from the CPU is about 0.003 (measured on an RTX 4090), so half a
      // hundredth leaves room for another GPU. A pixel standing for the
      // wrong place or direction would be further out than that anywhere
      // but straight up near the top.
      for (int part = 0; part < 3; ++part) {
        CHECK_THAT(drawn[part], WithinAbs(static_cast<double>(expected[part]), 0.005));
      }
    }
  }
  // The table's corners as docs/notes/sky.md describes them: straight up
  // from the top of the air, nothing is in the way, and level from the
  // ground the blue is mostly gone.
  CHECK_THAT(table.at(0, table.extent.height - 1).b, WithinAbs(1.0, 0.001));
  CHECK(table.at(table.extent.width - 1, 0).b < 0.1F * table.at(table.extent.width - 1, 0).r);
}

TEST_CASE("The tables refuse an atmosphere that cannot be worked out", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Atmosphere upside_down{};
  upside_down.top_radius = 0.0F;
  CHECK_THROWS_WITH(transmittance_drawn(*device, upside_down), ContainsSubstring("top above"));
}
