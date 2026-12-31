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

// Which of the tables a test reads back.
enum class Which : std::uint8_t { Transmittance, MultipleScattering, SkyView };

// Where the sky view is seen from: km above the ground, and the cosine of
// the sun from straight up.
struct Seen {
  float height = 0.0F;
  float cos_sun = 1.0F;
};

// Fills the tables for an atmosphere and copies one of them back.
Table table_drawn(const Device &device, const Atmosphere &atmosphere, Which which, Seen seen = {}) {
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const SkyTables tables{device,
                         {.transmittance_code = transmittance,
                          .multiple_scattering_code = multiple,
                          .sky_view_code = sky_view}};
  const Image &table = which == Which::Transmittance        ? tables.transmittance()
                       : which == Which::MultipleScattering ? tables.multiple_scattering()
                                                            : tables.sky_view();
  const vk::Extent2D extent = table.extent();
  const std::size_t count = std::size_t{extent.width} * extent.height;
  const Buffer copy{device, count * 4 * sizeof(std::uint16_t),
                    vk::BufferUsageFlagBits::eTransferDst};
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    tables.draw(commands, atmosphere);
    if (which == Which::SkyView) {
      tables.draw_view(commands, atmosphere, seen.height, seen.cos_sun);
    }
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

Table transmittance_drawn(const Device &device, const Atmosphere &atmosphere) {
  return table_drawn(device, atmosphere, Which::Transmittance);
}

// The spot in the table a pixel stands for: the first and last pixels'
// middles are 0 and 1 (transmittance_table_extent).
glm::vec2 spot_of(std::uint32_t across, std::uint32_t down) {
  return {static_cast<float>(across) / static_cast<float>(transmittance_table_extent.width - 1),
          static_cast<float>(down) / static_cast<float>(transmittance_table_extent.height - 1)};
}

// How far along a ray it meets a sphere round the planet's centre, or -1 if
// it does not ahead of it.
double to_sphere(glm::dvec3 start, glm::dvec3 direction, double radius) {
  const double b = glm::dot(start, direction);
  const double c = glm::dot(start, start) - (radius * radius);
  const double inside = (b * b) - c;
  if (inside < 0.0) {
    return -1.0;
  }
  const double root = std::sqrt(inside);
  if (-b - root >= 0.0) {
    return -b - root;
  }
  return -b + root >= 0.0 ? -b + root : -1.0;
}

// How far a ray from inside the air, or on its top, goes before it leaves:
// the far place it meets the top's sphere.
double to_top(glm::dvec3 start, glm::dvec3 direction, double top) {
  const double b = glm::dot(start, direction);
  const double c = glm::dot(start, start) - (top * top);
  return -b + std::sqrt(std::max((b * b) - c, 0.0));
}

// Hillaire's sum for the multiple-scattering table, worked out on the CPU in
// doubles for one height and one height of the sun, with the sun's light
// through the air from transmittance_to_top rather than the table. The same
// 64 directions and 20 steps as the shader, so that what is compared is the
// working-out and not how finely it is sampled.
glm::dvec3 multiple_scattering_on_cpu(const Atmosphere &air, double height, double cos_sun) {
  constexpr double pi = std::numbers::pi;
  const auto ground = static_cast<double>(air.ground_radius);
  const glm::dvec3 place{0.0, 0.0, ground + std::max(height, 0.001)};
  const glm::dvec3 sun{std::sqrt(std::max(1.0 - (cos_sun * cos_sun), 0.0)), 0.0, cos_sun};
  const auto sunlight = [&](glm::dvec3 at) {
    if (to_sphere(at, sun, ground - 0.001) >= 0.0) {
      return glm::dvec3{0.0};
    }
    const double radius = glm::length(at);
    return glm::dvec3{transmittance_to_top(air, static_cast<float>(radius - ground),
                                           static_cast<float>(glm::dot(at / radius, sun)))};
  };
  glm::dvec3 second_order{0.0};
  glm::dvec3 share{0.0};
  for (int row = 0; row < 8; ++row) {
    for (int column = 0; column < 8; ++column) {
      const double around = 2.0 * pi * (column + 0.5) / 8.0;
      const double cos_down = 1.0 - (2.0 * (row + 0.5) / 8.0);
      const double sin_down = std::sqrt(1.0 - (cos_down * cos_down));
      const glm::dvec3 direction{std::cos(around) * sin_down, std::sin(around) * sin_down,
                                 cos_down};
      const double to_ground = to_sphere(place, direction, ground);
      const bool meets_ground = to_ground >= 0.0;
      const double out =
          meets_ground ? to_ground : to_top(place, direction, double{air.top_radius});
      const double step = out / 20.0;
      glm::dvec3 light{0.0};
      glm::dvec3 sent_back{0.0};
      glm::dvec3 left{1.0};
      for (int index = 0; index < 20; ++index) {
        const glm::dvec3 here = place + (direction * ((index + 0.5) * step));
        const double above = glm::length(here) - ground;
        const glm::dvec3 scattering =
            (glm::dvec3{air.rayleigh_scattering} *
             std::exp(-above / static_cast<double>(air.rayleigh_height))) +
            (double{air.mie_scattering} * std::exp(-above / static_cast<double>(air.mie_height)));
        const glm::dvec3 taken{extinction(air, static_cast<float>(above))};
        const glm::dvec3 through = glm::exp(-taken * step);
        glm::dvec3 over_step{step};
        for (int part = 0; part < 3; ++part) {
          if (taken[part] > 0.0) {
            over_step[part] = (1.0 - through[part]) / taken[part];
          }
        }
        light += left * scattering * (1.0 / (4.0 * pi)) * sunlight(here) * over_step;
        sent_back += left * scattering * over_step;
        left *= through;
      }
      if (meets_ground) {
        const glm::dvec3 at = place + (direction * out);
        const double lit = std::clamp(glm::dot(glm::normalize(at), sun), 0.0, 1.0);
        light += left * sunlight(at) * lit * double{air.ground_albedo} / pi;
      }
      second_order += light;
      share += sent_back;
    }
  }
  second_order /= 64.0;
  share /= 64.0;
  return second_order / glm::max(1.0 - share, glm::dvec3{0.01});
}

// Air with nothing in it.
Atmosphere empty_air() {
  Atmosphere air{};
  air.rayleigh_scattering = glm::vec3{0.0F};
  air.mie_scattering = 0.0F;
  air.mie_absorption = 0.0F;
  air.ozone_absorption = glm::vec3{0.0F};
  return air;
}

// A view and projection whose pixels look along `forward` from `eye`: the
// middle exactly, and the rest spread a hundredth of a radian for each unit
// of the screen's -1 to 1. The sky pass turns it back to directions, so it
// need be like a camera's in one thing only: the smaller the depth the
// further off, and a depth of 0 infinitely far, which is where the passes
// look to find a direction.
glm::mat4 looking(glm::vec3 eye, glm::vec3 forward, float spread = 0.01F) {
  const glm::vec3 ahead = glm::normalize(forward);
  const glm::vec3 side = glm::normalize(glm::cross(
      ahead, std::abs(ahead.y) < 0.9F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F}));
  const glm::vec3 other = glm::cross(side, ahead);
  // From the screen, across and down and a depth, to a place ahead of the
  // eye: the eye, and one over the depth times the way the pixel looks. It
  // is turned round in 64-bit numbers, so that an eye far from the world's
  // middle is rounded once, as a camera's matrix would have it, and not
  // again in every sum on the way.
  const glm::dmat4 from_screen{glm::dvec4{spread * side, 0.0}, glm::dvec4{spread * other, 0.0},
                               glm::dvec4{eye, 1.0}, glm::dvec4{ahead, 0.0}};
  return glm::mat4{glm::inverse(from_screen)};
}

// Draws the sky to a small picture and copies it back.
Table sky_drawn(const Device &device, const Atmosphere &air, glm::vec3 eye, glm::vec3 forward,
                const Sun &sun, float time = 0.0F, float spread = 0.01F) {
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> sky_code = load_spirv(shaders / "sky.spv");
  Sky sky{device,
          {.transmittance_code = transmittance,
           .multiple_scattering_code = multiple,
           .sky_view_code = sky_view,
           .sky_code = sky_code,
           .target_format = sky_table_format}};
  constexpr vk::Extent2D extent{.width = 16, .height = 16};
  const Image target{
      device,
      {.extent = extent,
       .format = sky_table_format,
       .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc}};
  const std::size_t count = std::size_t{extent.width} * extent.height;
  const Buffer copy{device, count * 4 * sizeof(std::uint16_t),
                    vk::BufferUsageFlagBits::eTransferDst};
  const auto barrier = [&](const vk::raii::CommandBuffer &commands, vk::ImageLayout from,
                           vk::ImageLayout to, vk::PipelineStageFlags2 stage_before,
                           vk::AccessFlags2 access_before, vk::PipelineStageFlags2 stage_after,
                           vk::AccessFlags2 access_after) {
    const vk::ImageMemoryBarrier2 change{
        .srcStageMask = stage_before,
        .srcAccessMask = access_before,
        .dstStageMask = stage_after,
        .dstAccessMask = access_after,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = target.handle(),
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .levelCount = 1,
                             .layerCount = 1},
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &change});
  };
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    sky.prepare(commands, air, eye, sun.towards,
                sun.moon ? std::optional{sun.moon->towards} : std::nullopt);
    barrier(commands, vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal,
            vk::PipelineStageFlagBits2::eNone, {},
            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            vk::AccessFlagBits2::eColorAttachmentWrite);
    const vk::RenderingAttachmentInfo attachment{
        .imageView = target.view(),
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = extent},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &attachment,
    });
    commands.setViewport(
        0, vk::Viewport{.width = 16.0F, .height = 16.0F, .minDepth = 0.0F, .maxDepth = 1.0F});
    commands.setScissor(0, vk::Rect2D{.extent = extent});
    sky.draw(commands, 0, looking(eye, forward, spread), eye, sun, time);
    commands.endRendering();
    barrier(commands, vk::ImageLayout::eColorAttachmentOptimal,
            vk::ImageLayout::eTransferSrcOptimal,
            vk::PipelineStageFlagBits2::eColorAttachmentOutput,
            vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eCopy,
            vk::AccessFlagBits2::eTransferRead);
    commands.copyImageToBuffer(
        target.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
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

// Draws the sky all round `eye` into a cube and copies it back. Given a sun
// to draw under `before`, the same picture is first drawn under that one with
// the first frame's values, and then under `sun` with the second frame's.
CubeImage sky_all_round(const Device &device, const Atmosphere &air, glm::vec3 eye, const Sun &sun,
                        const std::optional<Sun> &before = std::nullopt) {
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> sky_code = load_spirv(shaders / "sky.spv");
  const std::vector<std::uint32_t> cube_code = load_spirv(shaders / "sky-cube.spv");
  Sky sky{device,
          {.transmittance_code = transmittance,
           .multiple_scattering_code = multiple,
           .sky_view_code = sky_view,
           .sky_code = sky_code,
           .target_format = sky_table_format}};
  SkyPicture picture{device, sky.tables(), {.code = cube_code}};
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    const auto draw_under = [&](const Sun &light, std::size_t slot) {
      sky.prepare(commands, air, eye, light.towards,
                  light.moon ? std::optional{light.moon->towards} : std::nullopt);
      picture.draw(commands, slot, air, eye, light);
    };
    if (before) {
      draw_under(*before, 0);
    }
    draw_under(sun, before ? 1 : 0);
  });
  return picture.picture().read_back(0);
}

// The air in front of a camera at `eye` looking along `forward`, brought
// back from the GPU. The camera's view is narrow, so that every row of the
// table looks very nearly the same way.
struct AirSeen {
  std::vector<glm::vec4> places;

  // The row in the middle of the view, `in` slices from the camera.
  [[nodiscard]] glm::vec4 middle(std::uint32_t in) const {
    const std::size_t half = AirInFront::side / 2;
    return places.at(((std::size_t{in} * AirInFront::side) + half) * AirInFront::side + half);
  }
};

AirSeen air_in_front(const Device &device, const Atmosphere &air, glm::vec3 eye, glm::vec3 forward,
                     const Sun &sun, float reach) {
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> sky_code = load_spirv(shaders / "sky.spv");
  const std::vector<std::uint32_t> air_code = load_spirv(shaders / "air-in-front.spv");
  Sky sky{device,
          {.transmittance_code = transmittance,
           .multiple_scattering_code = multiple,
           .sky_view_code = sky_view,
           .sky_code = sky_code,
           .target_format = sky_table_format}};
  AirInFront table{device, sky.tables(), {.code = air_code}};
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    sky.prepare(commands, air, eye, sun.towards,
                sun.moon ? std::optional{sun.moon->towards} : std::nullopt);
    table.fill(commands, 0, air,
               {.view_projection = looking(eye, forward), .eye = eye, .reach = reach}, sun);
  });
  return {.places = table.read_back()};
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

TEST_CASE("With no air and a white ground, the ground's light is all there is", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Atmosphere air = empty_air();
  air.ground_albedo = 1.0F;
  const Table table = table_drawn(*device, air, Which::MultipleScattering);
  REQUIRE(table.extent == multiple_scattering_table_extent);
  // On the ground with the sun straight overhead (the last column, the
  // first row), half the directions round a place see the ground, lit
  // fully, sending back 1 / pi of it in every direction. Arriving from that
  // half of the sphere, 2 pi steradians, and scattered on alike into all
  // 4 pi: 2 pi / pi / (4 pi) = 1 / (2 pi). With no air there is nothing to
  // scatter it again, so that is all.
  const double expected = 1.0 / (2.0 * std::numbers::pi);
  const glm::vec3 overhead = table.at(table.extent.width - 1, 0);
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(overhead[part], WithinAbs(expected, 0.002));
  }
  // With the sun straight below the ground is dark.
  CHECK(table.at(0, 0) == glm::vec3{0.0F});
}

TEST_CASE("Air that only absorbs scatters nothing", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Atmosphere air = empty_air();
  air.ozone_absorption = Atmosphere{}.ozone_absorption;
  air.mie_absorption = 1e-3F;
  air.ground_albedo = 0.0F;
  const Table table = table_drawn(*device, air, Which::MultipleScattering);
  CHECK(
      std::ranges::all_of(table.pixels, [](glm::vec3 pixel) { return pixel == glm::vec3{0.0F}; }));
}

TEST_CASE("The multiple-scattering table holds what the CPU works out", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const Table table = table_drawn(*device, earth, Which::MultipleScattering);
  const vk::Extent2D extent = multiple_scattering_table_extent;
  const double top = double{earth.top_radius} - double{earth.ground_radius};
  // The sun overhead, low and just under the horizon, at the ground, in the
  // haze, high up and at the top.
  const std::array pixels{
      glm::uvec2{31, 0}, glm::uvec2{18, 0},  glm::uvec2{15, 0},
      glm::uvec2{24, 2}, glm::uvec2{20, 16}, glm::uvec2{28, 31},
  };
  for (const glm::uvec2 pixel : pixels) {
    const double cos_sun = (2.0 * pixel.x / (extent.width - 1)) - 1.0;
    const double height = top * pixel.y / (extent.height - 1);
    const glm::dvec3 expected = multiple_scattering_on_cpu(earth, height, cos_sun);
    const glm::vec3 drawn = table.at(pixel.x, pixel.y);
    CAPTURE(pixel.x, pixel.y, cos_sun, height);
    for (int part = 0; part < 3; ++part) {
      CAPTURE(part, expected[part]);
      // The GPU reads the sun's light from the transmittance table, which is
      // within 0.003 of the CPU's, in floats, and keeps the result in half
      // floats. Measured on an RTX 4090 it is within 0.2% at each of these
      // pixels; 1% leaves room for another GPU, with a floor of 1e-5 where
      // there is next to nothing (the sun below the horizon).
      CHECK_THAT(drawn[part], WithinAbs(expected[part], std::max(0.01 * expected[part], 1e-5)));
    }
  }
}

TEST_CASE("At the top of the air, light still comes up through it", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  // The top row is a place on the top of the air, and the row below one
  // 3 km lower: the light there differs little. A direction from the top
  // that goes down through the air and out again has to be followed to
  // where it leaves, and not stopped where it starts, which is also on the
  // top's sphere. Stopped there, with the sun on the horizon (the middle
  // column), the top row lost a sixth of its light (84% of the row below,
  // measured on an RTX 4090); followed, it has 95%.
  const Atmosphere earth{};
  const Table table = table_drawn(*device, earth, Which::MultipleScattering);
  const std::uint32_t top = table.extent.height - 1;
  CHECK(table.at(16, top).b > 0.9F * table.at(16, top - 1).b);
}

TEST_CASE("Air far thicker than the Earth's gives a finite table", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  // Air that scatters a kilometre's worth of light every kilometre, with no
  // thinning: nearly all of it comes back, and 1 / (1 - f) would be endless.
  Atmosphere thick = empty_air();
  thick.rayleigh_scattering = glm::vec3{1.0F};
  thick.rayleigh_height = 1e8F;
  const Table table = table_drawn(*device, thick, Which::MultipleScattering);
  CHECK(std::ranges::all_of(table.pixels, [](glm::vec3 pixel) {
    return std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b);
  }));
}

TEST_CASE("A brighter ground lights the air above it more", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  Atmosphere dark{};
  dark.ground_albedo = 0.0F;
  Atmosphere bright{};
  bright.ground_albedo = 0.8F;
  const Table darker = table_drawn(*device, dark, Which::MultipleScattering);
  const Table brighter = table_drawn(*device, bright, Which::MultipleScattering);
  // Near the ground with the sun high.
  CHECK(brighter.at(28, 1).g > darker.at(28, 1).g);
  CHECK(darker.at(28, 1).g > 0.0F);
}

TEST_CASE("In thin, even air the sky overhead is the light scattered once along the way",
          "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  // Air of the same density everywhere, so thin that light scattered more
  // than once is a thousandth of that scattered once.
  Atmosphere thin = empty_air();
  thin.rayleigh_scattering = glm::vec3{1e-5F};
  thin.rayleigh_height = 1e9F;
  thin.mie_scattering = 1e-5F;
  thin.mie_height = 1e9F;
  thin.ground_albedo = 0.0F;
  const float height = 0.001F;
  const Table table =
      table_drawn(*device, thin, Which::SkyView, {.height = height, .cos_sun = 1.0F});
  REQUIRE(table.extent == sky_view_table_extent);

  // Looking straight up (the top row) with the sun straight overhead: the
  // light scattered at x along the ray came from the sun through the air
  // above x, L - x of it, and goes on to the camera through x of it. Both
  // together are always the whole length L, so every step sees e^(-t L) of
  // it, where t is the extinction, and the light is the scattering at an
  // angle of 0 over the whole length:
  //
  //   (s_R p_R(1) + s_M p_M(1)) L e^(-t L)
  //
  // with p_R(1) = 3 / (16 pi) * 2, and Cornette and Shanks' p_M(1) =
  // 3 / (8 pi) (1 - g^2) / (2 + g^2) * 2 / (1 - g)^3.
  const double pi = std::numbers::pi;
  const auto g = static_cast<double>(thin.mie_asymmetry);
  const double rayleigh = 3.0 / (16.0 * pi) * 2.0;
  const double mie =
      3.0 / (8.0 * pi) * (1.0 - (g * g)) / (2.0 + (g * g)) * 2.0 / std::pow(1.0 - g, 3.0);
  const double length = double{thin.top_radius} - double{thin.ground_radius} - double{height};
  const double extinction_per_km = 2e-5;
  const double expected =
      ((1e-5 * rayleigh) + (1e-5 * mie)) * length * std::exp(-extinction_per_km * length);
  // The top row, in the middle: round from the sun means nothing straight up.
  // Measured on an RTX 4090 it is within 0.1%; the rest of the 1% is room
  // for the light scattered more than once, and for another GPU.
  const glm::vec3 overhead = table.at(table.extent.width / 2, 0);
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(overhead[part], WithinAbs(expected, 0.01 * expected));
  }
}

TEST_CASE("The sky is blue overhead at noon, and redder towards the setting sun",
          "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const Table noon = table_drawn(*device, earth, Which::SkyView, {.height = 0.1F, .cos_sun = 1.0F});
  const glm::vec3 up = noon.at(noon.extent.width / 2, 0);
  CHECK(up.b > up.g);
  CHECK(up.g > up.r);

  // The sun on the horizon: towards it, along the horizon (the first
  // column, the middle row), the light has come through far more air than
  // the light from straight up, and lost far more of its blue.
  const Table sunset =
      table_drawn(*device, earth, Which::SkyView, {.height = 0.1F, .cos_sun = 0.0F});
  const glm::vec3 towards_sun = sunset.at(0, sunset.extent.height / 2);
  const glm::vec3 overhead = sunset.at(sunset.extent.width / 2, 0);
  CHECK(towards_sun.r / towards_sun.b > 2.0F * (overhead.r / overhead.b));
}

TEST_CASE("Haze that sends nearly all its light onwards still gives a finite sky",
          "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  // Looking straight at an overhead sun through haze of asymmetry 0.9999:
  // the phase function's 1 + g^2 - 2g rounds to nothing in floats if it is
  // worked out that way.
  Atmosphere forward{};
  forward.mie_asymmetry = 0.9999F;
  const Table table =
      table_drawn(*device, forward, Which::SkyView, {.height = 0.1F, .cos_sun = 1.0F});
  CHECK(std::ranges::all_of(table.pixels, [](glm::vec3 pixel) {
    return std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b);
  }));
}

TEST_CASE("The sky pass shows the sky-view table, times the sun's light", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  // 100 m up, the sun halfway up the sky to the north, looking straight up.
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 sun = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F});
  const glm::vec3 sun_light{2.0F, 1.0F, 0.5F};
  const Table drawn =
      sky_drawn(*device, earth, eye, {0.0F, 1.0F, 0.0F}, {.towards = sun, .colour = sun_light});
  // Straight up is the sky-view table's top row, whatever the direction
  // round from the sun.
  const Table view =
      table_drawn(*device, earth, Which::SkyView, {.height = 0.1F, .cos_sun = sun.y});
  // The light arriving is pi times the sun's colour, which is its light on a
  // white surface.
  const glm::vec3 overhead =
      view.at(view.extent.width / 2, 0) * sun_light * std::numbers::pi_v<float>;
  const glm::vec3 middle = drawn.at(8, 8);
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(middle[part], WithinAbs(static_cast<double>(overhead[part]),
                                       0.02 * static_cast<double>(overhead[part])));
  }
}

TEST_CASE("The sun's disc is its light spread over the sky it covers", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 sun = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F});
  const glm::vec3 sun_light{1.0F};
  // Looking straight at the sun, which covers far more than the middle
  // pixels: its radius is 0.0047 radians, and a pixel a hundredth of one.
  const Table drawn = sky_drawn(*device, earth, eye, sun, {.towards = sun, .colour = sun_light});
  // Its light arriving, which is pi times its colour, after the air between
  // it and the camera, spread over the patch of sky it covers:
  // 2 pi (1 - cos radius) steradians. The sky behind it adds a few tenths,
  // nothing beside some forty thousand.
  const double patch = 2.0 * std::numbers::pi * (1.0 - std::cos(double{sun_angular_radius}));
  const glm::vec3 through = transmittance_to_top(earth, 0.1F, sun.y);
  const glm::vec3 middle = drawn.at(8, 8);
  for (int part = 0; part < 3; ++part) {
    const double expected = std::numbers::pi * static_cast<double>(through[part]) / patch;
    CHECK_THAT(middle[part], WithinAbs(expected, 0.01 * expected));
  }
  // Away from the sun, the corners are only sky.
  CHECK(drawn.at(0, 0).g < 1.0F);
}

TEST_CASE("The sun and the sky are drawn the same far from the world's middle as at it",
          "[gfx][sky][gpu]") {
  // Issue #381: from a camera high up or far out the sun was drawn as a
  // slab, because each pixel's line of sight was found from two places too
  // alike for 32-bit numbers to tell apart. The sky depends on the camera's
  // height and on nothing else about where it stands, so 100 km out at the
  // same height the picture must be the one drawn at the middle. The sun is
  // in view, seven pixels across: it is what shows a line of sight a pixel
  // out.
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 towards = glm::normalize(glm::vec3{0.3F, 1.0F, -1.0F});
  const Sun sun{.towards = towards, .colour = glm::vec3{2.0F, 1.0F, 0.5F}};
  const Table at_the_middle = sky_drawn(*device, earth, {0.0F, 5000.0F, 0.0F}, towards, sun);
  const Table far_out = sky_drawn(*device, earth, {100'000.0F, 5000.0F, -100'000.0F}, towards, sun);
  // The sun is there to be compared: the middle of the picture is its disc,
  // and the corners are sky, far dimmer.
  REQUIRE(at_the_middle.at(8, 8).g > 1000.0F * at_the_middle.at(0, 0).g);
  for (std::uint32_t down = 0; down < 16; ++down) {
    for (std::uint32_t across = 0; across < 16; ++across) {
      CAPTURE(across, down);
      const glm::vec3 here = at_the_middle.at(across, down);
      const glm::vec3 there = far_out.at(across, down);
      CHECK(glm::distance(here, there) <= 0.01F * glm::length(here));
    }
  }
}

TEST_CASE("The sky's tint and brightness change the sky and not the sun's disc",
          "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 towards = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F});
  const Sun plain{.towards = towards, .colour = glm::vec3{1.0F}};
  Sun styled = plain;
  styled.style.sky_brightness = 2.0F;
  styled.style.sky_tint = {1.0F, 0.5F, 0.25F};
  const glm::vec3 up{0.0F, 1.0F, 0.0F};
  const glm::vec3 sky = sky_drawn(*device, earth, eye, up, plain).at(8, 8);
  const glm::vec3 tinted = sky_drawn(*device, earth, eye, up, styled).at(8, 8);
  // Twice as bright, times the tint.
  const glm::vec3 expected = sky * glm::vec3{2.0F, 1.0F, 0.5F};
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(tinted[part], WithinAbs(double{expected[part]}, 0.01 * double{expected[part]}));
  }
  // The disc is as it was.
  const glm::vec3 disc = sky_drawn(*device, earth, eye, towards, plain).at(8, 8);
  const glm::vec3 styled_disc = sky_drawn(*device, earth, eye, towards, styled).at(8, 8);
  // All three colours: the tint and brightness give red 2 and blue 0.5, so
  // a disc wrongly styled with the sky would differ in both.
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(styled_disc[part], WithinAbs(double{disc[part]}, 0.01 * double{disc[part]}));
  }
}

TEST_CASE("A bigger sun is as bright, only bigger", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 towards = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F});
  const Sun real{.towards = towards, .colour = glm::vec3{1.0F}};
  Sun big = real;
  big.style.disc_size = 4.0F;
  // Looking a little to one side of the sun: 0.01 radians off, twice the
  // real sun's radius and half the big one's. The corner pixel of the test
  // picture is 0.0075 radians across and 0.0075 down from the middle,
  // 0.0106 off, about the same.
  const Table real_drawn = sky_drawn(*device, earth, eye, towards, real);
  const Table big_drawn = sky_drawn(*device, earth, eye, towards, big);
  CHECK(real_drawn.at(0, 0).g < 1.0F);
  CHECK(big_drawn.at(0, 0).g > 1000.0F);
  // In the middle both are the same brightness.
  CHECK_THAT(big_drawn.at(8, 8).g,
             WithinAbs(double{real_drawn.at(8, 8).g}, 0.01 * double{real_drawn.at(8, 8).g}));
}

TEST_CASE("The sky has values for each frame in flight, and no more", "[gfx][sky][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> sky_code = load_spirv(shaders / "sky.spv");
  const SkyOptions options{.transmittance_code = transmittance,
                           .multiple_scattering_code = multiple,
                           .sky_view_code = sky_view,
                           .sky_code = sky_code,
                           .target_format = sky_table_format,
                           .slots = 2};
  Sky sky{*device, options};
  CHECK_THROWS_WITH(run_commands(*device,
                                 [&](const vk::raii::CommandBuffer &commands) {
                                   sky.prepare(commands, Atmosphere{}, {}, {0.0F, 1.0F, 0.0F});
                                   sky.draw(commands, 2, glm::mat4{1.0F}, {}, Sun{});
                                 }),
                    ContainsSubstring("slot 2"));
  SkyOptions none = options;
  none.slots = 0;
  CHECK_THROWS_WITH((Sky{*device, none}), ContainsSubstring("at least one"));
}

TEST_CASE("A full moon's disc is its light spread over the sky it covers",
          "[gfx][sky][gpu][night]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  // The sun well below the horizon, opposite the moon: a full moon.
  const glm::vec3 moon_towards = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F});
  Sun sun{.towards = glm::normalize(glm::vec3{0.0F, -1.0F, 1.0F}), .colour = glm::vec3{1.0F}};
  Moon moon{};
  moon.towards = moon_towards;
  moon.colour = glm::vec3{0.05F};
  sun.moon = moon;
  const Table full = sky_drawn(*device, earth, eye, moon_towards, sun);
  // As the sun's disc: its light arriving, pi times its colour, over the
  // real moon's patch of sky, after the air. The moon's own sky behind it
  // adds next to nothing.
  const double patch = 2.0 * std::numbers::pi * (1.0 - std::cos(double{moon_angular_radius}));
  const glm::vec3 through = transmittance_to_top(earth, 0.1F, moon_towards.y);
  for (int part = 0; part < 3; ++part) {
    const double expected = 0.05 * std::numbers::pi * static_cast<double>(through[part]) / patch;
    CHECK_THAT(full.at(8, 8)[part], WithinAbs(expected, 0.02 * expected));
  }
  // With the sun straight behind it, a new moon: only the faint light on
  // its dark side, a hundredth. The sun is given no light, or its own disc,
  // in the same place, would be all there is to see.
  sun.towards = moon_towards;
  sun.colour = glm::vec3{0.0F};
  const Table new_moon = sky_drawn(*device, earth, eye, moon_towards, sun);
  CHECK(new_moon.at(8, 8).g < 0.02F * full.at(8, 8).g);
  // And with its phase not shown it is full again, whatever the sun.
  sun.moon->phase = 0.0F;
  const Table always_full = sky_drawn(*device, earth, eye, moon_towards, sun);
  CHECK_THAT(always_full.at(8, 8).g,
             WithinAbs(double{full.at(8, 8).g}, 0.02 * double{full.at(8, 8).g}));
}

TEST_CASE("The stars show at night, and twinkle only if asked to", "[gfx][sky][gpu][night]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 up{0.0F, 1.0F, 0.0F};
  // Night: the sun far below the horizon. A wide picture, half a radian
  // each way, with stars as many as there can be, so that it holds many.
  Sun night{.towards = glm::normalize(glm::vec3{0.0F, -1.0F, 0.3F}), .colour = glm::vec3{1.0F}};
  const auto total = [](const Table &table) {
    double sum = 0.0;
    for (const glm::vec3 pixel : table.pixels) {
      sum += static_cast<double>(pixel.g);
    }
    return sum;
  };
  const double dark = total(sky_drawn(*device, earth, eye, up, night, 0.0F, 0.5F));
  Stars steady{};
  steady.density = 8.0F;
  steady.twinkle = 0.0F;
  night.stars = steady;
  const double with_stars = total(sky_drawn(*device, earth, eye, up, night, 0.0F, 0.5F));
  CHECK(with_stars > dark + 1e-3);
  // Steady stars are the same a moment later.
  const double later = total(sky_drawn(*device, earth, eye, up, night, 0.37F, 0.5F));
  CHECK_THAT(later, WithinAbs(with_stars, 1e-4 * with_stars));
  // Twinkling ones are not.
  night.stars->twinkle = 1.0F;
  const double twinkled = total(sky_drawn(*device, earth, eye, up, night, 0.0F, 0.5F));
  const double moment = total(sky_drawn(*device, earth, eye, up, night, 0.37F, 0.5F));
  CHECK(std::abs(twinkled - moment) > 1e-3 * with_stars);
  // With no brightness, none.
  night.stars->brightness = 0.0F;
  CHECK_THAT(total(sky_drawn(*device, earth, eye, up, night, 0.0F, 0.5F)),
             WithinAbs(dark, 1e-6 + 1e-4 * dark));
  // By day, none: they have faded out (Stars::gone_above).
  Sun day{.towards = glm::normalize(glm::vec3{0.0F, 1.0F, 0.3F}), .colour = glm::vec3{1.0F}};
  const double sky_by_day = total(sky_drawn(*device, earth, eye, up, day, 0.0F, 0.5F));
  day.stars = steady;
  CHECK_THAT(total(sky_drawn(*device, earth, eye, up, day, 0.0F, 0.5F)),
             WithinAbs(sky_by_day, 1e-4 * sky_by_day));
}

TEST_CASE("By moonlight the air's colours show only as much as asked", "[gfx][sky][gpu][night]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  // Deep night, a white moon two degrees up in the north, and the camera
  // looking five degrees above it: at the glow round a setting moon, with
  // its disc out of the picture.
  Sun night{.towards = glm::normalize(glm::vec3{0.0F, -1.0F, 0.3F}), .colour = glm::vec3{1.0F}};
  Moon moon{};
  moon.towards = direction_towards({.bearing = 0.0F, .elevation = glm::radians(2.0F)});
  moon.colour = glm::vec3{1.0F};
  moon.air_colour = 1.0F;
  night.moon = moon;
  const glm::vec3 forward = direction_towards({.bearing = 0.0F, .elevation = glm::radians(7.0F)});
  // As a camera has it: a second sunset, far more red than blue.
  const glm::vec3 camera = sky_drawn(*device, earth, eye, forward, night).at(8, 8);
  CHECK(camera.r > 1.5F * camera.b);
  // As the eye has it: no colour of the air's, only the moon's own, which
  // is white here, and as bright as the camera's looked.
  night.moon->air_colour = 0.0F;
  const glm::vec3 seen = sky_drawn(*device, earth, eye, forward, night).at(8, 8);
  const double bright =
      (0.2126 * double{camera.r}) + (0.7152 * double{camera.g}) + (0.0722 * double{camera.b});
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(seen[part], WithinAbs(bright, 0.02 * bright));
  }
  // Half the glow is half the light.
  night.moon->sky_glow *= 0.5F;
  const glm::vec3 dimmer = sky_drawn(*device, earth, eye, forward, night).at(8, 8);
  CHECK_THAT(dimmer.g, WithinAbs(double{seen.g} / 2.0, 0.02 * double{seen.g}));
}

TEST_CASE("The sky all round is the sky as it is drawn, without the sun's disc",
          "[gfx][sky][gpu][sky_picture]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 0.5F, -1.0F}),
                .colour = {2.0F, 1.0F, 0.5F}};
  const CubeImage all_round = sky_all_round(*device, earth, eye, sun);
  CHECK(all_round.size == 64);

  // Overhead, towards the horizon away from the sun, a third of the way up
  // beside it, and down at the planet's ground. Then the two faces of the
  // cube those miss, -x and -y, each off its middle: a little above the
  // horizon, and nearly straight down.
  for (const glm::vec3 direction :
       {glm::vec3{0.0F, 1.0F, 0.0F}, glm::normalize(glm::vec3{-0.4F, 0.15F, 1.0F}),
        glm::normalize(glm::vec3{1.0F, 0.6F, -0.2F}), glm::normalize(glm::vec3{0.5F, -0.5F, 0.7F}),
        glm::normalize(glm::vec3{-1.0F, 0.3F, 0.4F}),
        glm::normalize(glm::vec3{-0.3F, -1.0F, 0.2F})}) {
    CAPTURE(direction.x, direction.y, direction.z);
    const glm::vec3 drawn = sky_drawn(*device, earth, eye, direction, sun).at(8, 8);
    const glm::vec3 held = all_round.towards(direction);
    for (int part = 0; part < 3; ++part) {
      CHECK_THAT(held[part], WithinAbs(static_cast<double>(drawn[part]),
                                       0.03 * static_cast<double>(drawn[part])));
    }
  }
  // Straight at the sun the sky as drawn has its disc, thousands of times as
  // bright as the air round it. The picture has only the air.
  const glm::vec3 at_sun = all_round.towards(sun.towards);
  const glm::vec3 disc = sky_drawn(*device, earth, eye, sun.towards, sun, 0.0F, 0.001F).at(8, 8);
  CHECK(at_sun.x < disc.x / 100.0F);
  CHECK(at_sun.x > 0.0F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sky all round leaves out the sky's style and the moon's glow, and has its light",
          "[gfx][sky][gpu][sky_picture][night]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 2.0F, 0.0F};
  const glm::vec3 up{0.0F, 1.0F, 0.0F};

  // A sky made three times as bright and tinted lights the scene no more.
  const Sun plain{.towards = glm::normalize(glm::vec3{0.0F, 1.0F, -1.0F})};
  Sun styled = plain;
  styled.style.sky_brightness = 3.0F;
  styled.style.sky_tint = {1.0F, 0.5F, 0.5F};
  const glm::vec3 as_it_is = sky_all_round(*device, earth, eye, plain).towards(up);
  const glm::vec3 with_style = sky_all_round(*device, earth, eye, styled).towards(up);
  CHECK(as_it_is.z > 0.0F);
  CHECK(with_style == as_it_is);

  // With the sun well down, the sky overhead is next to nothing; a moon
  // gives it light. Its glow is a dial for how the moonlit sky looks, and
  // like the style changes nothing here.
  Sun night{.towards = glm::normalize(glm::vec3{0.0F, -1.0F, 0.2F})};
  const glm::vec3 dark = sky_all_round(*device, earth, eye, night).towards(up);
  night.moon = Moon{.towards = glm::normalize(glm::vec3{0.2F, 1.0F, 0.3F})};
  const glm::vec3 moonlit = sky_all_round(*device, earth, eye, night).towards(up);
  night.moon->sky_glow = 5.0F;
  const glm::vec3 glowing = sky_all_round(*device, earth, eye, night).towards(up);
  CHECK(moonlit.z > 10.0F * dark.z);
  CHECK(glowing == moonlit);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sky all round holds no light past a half-float's largest, however bright the sun",
          "[gfx][sky][gpu][sky_picture]") {
  const auto device = open_device({.validation = Validation::Required});
  const Sun blinding{.towards = glm::normalize(glm::vec3{0.3F, 0.5F, -1.0F}),
                     .colour = glm::vec3{1.0e9F}};
  const CubeImage all_round = sky_all_round(*device, Atmosphere{}, {0.0F, 100.0F, 0.0F}, blinding);
  CHECK(std::ranges::all_of(all_round.pixels, [](glm::vec3 pixel) {
    return std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b);
  }));
  CHECK(std::ranges::all_of(all_round.pixels, [](glm::vec3 pixel) {
    return std::max({pixel.r, pixel.g, pixel.b}) <= largest_half_float;
  }));
  // And the sun is bright enough to have gone past it: overhead, the light is
  // held at the limit.
  CHECK(all_round.towards({0.0F, 1.0F, 0.0F}).b > 0.99F * largest_half_float);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sky all round drawn again for the next frame is as if drawn once",
          "[gfx][sky][gpu][sky_picture]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 0.5F, -1.0F}),
                .colour = {2.0F, 1.0F, 0.5F}};
  // The frame before had another sun, lower, elsewhere and of another colour,
  // so anything left of its picture or its values would show.
  const Sun before{.towards = glm::normalize(glm::vec3{-1.0F, 0.2F, 0.4F}),
                   .colour = {0.5F, 1.0F, 3.0F}};
  const CubeImage once = sky_all_round(*device, earth, eye, sun);
  const CubeImage again = sky_all_round(*device, earth, eye, sun, before);
  REQUIRE(again.pixels.size() == once.pixels.size());
  // Every pixel of every face, each part within 3%.
  std::size_t different = 0;
  for (std::size_t pixel = 0; pixel < once.pixels.size(); ++pixel) {
    for (int part = 0; part < 3; ++part) {
      const float expected = once.pixels[pixel][part];
      if (!(std::abs(again.pixels[pixel][part] - expected) <= 0.03F * expected)) {
        ++different;
      }
    }
  }
  CHECK(different == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sky's picture has values for each frame in flight, and needs a sun with a direction",
          "[gfx][sky][gpu][sky_picture]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> cube_code = load_spirv(shaders / "sky-cube.spv");
  {
    const SkyTables tables{*device,
                           {.transmittance_code = transmittance,
                            .multiple_scattering_code = multiple,
                            .sky_view_code = sky_view}};
    CHECK_THROWS_WITH((SkyPicture{*device, tables, {.code = cube_code, .slots = 0}}),
                      ContainsSubstring("at least one frame in flight"));
    CHECK_THROWS_WITH((SkyPicture{*device, tables, {.code = cube_code, .size = 0}}),
                      ContainsSubstring("cannot be given"));
    SkyPicture picture{*device, tables, {.code = cube_code, .size = 16, .slots = 2}};
    const Atmosphere earth{};
    CHECK_THROWS_WITH(run_commands(*device,
                                   [&](const vk::raii::CommandBuffer &commands) {
                                     picture.draw(commands, 2, earth, {}, Sun{});
                                   }),
                      ContainsSubstring("asked for slot 2"));
    CHECK_THROWS_WITH(run_commands(*device,
                                   [&](const vk::raii::CommandBuffer &commands) {
                                     picture.draw(commands, 0, earth, {}, Sun{.towards = {}});
                                   }),
                      ContainsSubstring("has no length"));
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The air in front of something beyond the air is the sky itself",
          "[gfx][sky][gpu][air_in_front]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 1.0F, -0.8F})};
  // Looking up and away from the sun, and low and towards it. The table
  // reaches 1000 km, out of the top of the air either way, so its last slice
  // has all of the air in front of it: what the sky's own table holds for
  // that direction, worked out in other steps by another shader.
  for (const glm::vec3 towards : {glm::normalize(glm::vec3{-0.5F, 0.6F, 0.6F}),
                                  glm::normalize(glm::vec3{0.3F, 0.12F, -0.8F})}) {
    const AirSeen air = air_in_front(*device, earth, eye, towards, sun, 1'000'000.0F);
    const glm::vec4 beyond = air.middle(AirInFront::slices - 1);
    const glm::vec3 sky = sky_all_round(*device, earth, eye, sun).towards(towards);
    CAPTURE(towards.y, beyond.x, beyond.y, beyond.z, sky.x, sky.y, sky.z);
    // The table holds how bright the air is for each part it hides, colour
    // by colour: the sky is that, times what all of the air hides.
    const glm::vec3 through = transmittance_to_top(earth, 0.1F, towards.y);
    for (int part = 0; part < 3; ++part) {
      CHECK_THAT(beyond[part] * (1.0F - through[part]),
                 WithinAbs(double{sky[part]}, 0.05 * double{sky[part]}));
    }
    // And what gets through all of the air is what the CPU says does, to about
    // what a half float can hold: its steps here are up to 0.0005.
    CHECK_THAT(beyond.w, WithinAbs(double{(through.x + through.y + through.z) / 3.0F}, 0.001));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("However far the table reaches, the low air next to the camera is counted",
          "[gfx][sky][gpu][air_in_front]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 1.0F, -0.8F})};
  // With a reach of 100,000 km the first slice alone is 98 km thick: straight
  // up, nearly all the way to the top of the air, most of which is in its
  // first few kilometres. Added up in two steps, the air would be taken 24
  // and 73 km up, where there is next to none, and 0.92 of the light would
  // get through where 0.86 does.
  const glm::vec3 up{0.0F, 1.0F, 0.0F};
  const AirSeen air = air_in_front(*device, earth, eye, up, sun, 100'000'000.0F);
  const glm::vec3 through = transmittance_to_top(earth, 0.1F, up.y);
  const glm::vec3 sky = sky_all_round(*device, earth, eye, sun).towards(up);
  for (const std::uint32_t in : {0U, AirInFront::slices - 1}) {
    const glm::vec4 beyond = air.middle(in);
    CAPTURE(in, beyond.x, beyond.y, beyond.z, sky.x, sky.y, sky.z);
    CHECK_THAT(beyond.w, WithinAbs(double{(through.x + through.y + through.z) / 3.0F}, 0.001));
    for (int part = 0; part < 3; ++part) {
      CHECK_THAT(beyond[part] * (1.0F - through[part]),
                 WithinAbs(double{sky[part]}, 0.05 * double{sky[part]}));
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("There is more air in front of what is further away, and none past the ground",
          "[gfx][sky][gpu][air_in_front]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 1.0F, -0.8F})};

  SECTION("looking level, the light grows and less gets through, as the air's numbers say") {
    const glm::vec3 eye{0.0F, 100.0F, 0.0F};
    const float reach = 40'000.0F;
    const AirSeen air = air_in_front(*device, earth, eye, {1.0F, 0.0F, 0.0F}, sun, reach);
    // The table holds how bright the air is for each part it hides. Its
    // light is that, times what the air hides over the slice's distance:
    // here the blue.
    const auto blue_light = [&](std::uint32_t in) {
      const float share = static_cast<float>(in + 1) / static_cast<float>(AirInFront::slices);
      const glm::vec3 through = air_lets_through(earth, eye.y, eye.y, reach * share * share);
      return air.middle(in).z * (1.0F - through.z);
    };
    // The first slice ends 39 m away: next to nothing in front of it.
    CHECK(air.middle(0).w > 0.999F);
    CHECK(blue_light(0) < 0.01F * blue_light(AirInFront::slices - 1));
    for (std::uint32_t in = 1; in < AirInFront::slices; ++in) {
      CHECK(blue_light(in) > blue_light(in - 1));
      CHECK(air.middle(in).w < air.middle(in - 1).w);
    }
    // How bright the air is, though, is much the same 39 m off as 40 km off,
    // which is what lets the table be blended between its places.
    for (std::uint32_t in = 0; in < AirInFront::slices; ++in) {
      CAPTURE(in, air.middle(in).x, air.middle(in).y, air.middle(in).z);
      for (int part = 0; part < 3; ++part) {
        CHECK_THAT(air.middle(in)[part],
                   WithinAbs(double{air.middle(15)[part]}, 0.15 * double{air.middle(15)[part]}));
      }
    }
    // Slice 15 ends a quarter of the way out, 10 km, and a level look from
    // 100 m up is still within a few metres of that height there: what gets
    // through is e to the minus what the air takes out in a kilometre, ten
    // times over.
    const glm::vec3 through = glm::exp(-extinction(earth, 0.1F) * 10.0F);
    CHECK_THAT(air.middle(15).w,
               WithinAbs(double{(through.x + through.y + through.z) / 3.0F}, 0.01));
    // Which is read at the middle of that slice.
    CHECK_THAT(AirInFront::depth_of(10'000.0F, reach), WithinAbs(15.5 / 32.0, 1e-6));
  }

  SECTION("looking down, the air stops at the ground") {
    // From 1 km up and straight down, the ground is 1 km away; the table
    // reaches 16 km, and slice 7, a sixteenth of the way, ends there.
    const glm::vec3 eye{0.0F, 1000.0F, 0.0F};
    const AirSeen air = air_in_front(*device, earth, eye, {0.0F, -1.0F, 0.0F}, sun, 16'000.0F);
    // A quarter of a kilometre down there is less light in front than a
    // whole one down: the air's brightness, times what it hides.
    const float near =
        air.middle(3).z * (1.0F - air_lets_through(earth, 1000.0F, 750.0F, 250.0F).z);
    const float far = air.middle(7).z * (1.0F - air_lets_through(earth, 1000.0F, 0.0F, 1000.0F).z);
    CHECK(far > 3.0F * near);
    const glm::vec4 at_ground = air.middle(8);
    const glm::vec4 far_below = air.middle(AirInFront::slices - 1);
    for (int part = 0; part < 4; ++part) {
      CHECK(far_below[part] == at_ground[part]);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The air in front is lit by the sun and the moon, and dark without them",
          "[gfx][sky][gpu][air_in_front][night]") {
  const auto device = open_device({.validation = Validation::Required});
  const Atmosphere earth{};
  const glm::vec3 eye{0.0F, 100.0F, 0.0F};
  const glm::vec3 level{1.0F, 0.0F, 0.0F};
  const std::uint32_t last = AirInFront::slices - 1;

  // No light, no light in the air; the air still dims what is behind it.
  Sun sun{.towards = glm::normalize(glm::vec3{0.3F, 1.0F, -0.8F})};
  const glm::vec4 lit = air_in_front(*device, earth, eye, level, sun, 40'000.0F).middle(last);
  sun.colour = glm::vec3{0.0F};
  const glm::vec4 unlit = air_in_front(*device, earth, eye, level, sun, 40'000.0F).middle(last);
  CHECK(glm::vec3{unlit} == glm::vec3{0.0F});
  CHECK(unlit.w == lit.w);

  // As the sky is drawn, so is the air in front: twice as bright a sky is
  // twice the light in front of a far hill, which then fades into that sky.
  sun.colour = Sun{}.colour;
  sun.style.sky_brightness = 2.0F;
  const glm::vec4 styled = air_in_front(*device, earth, eye, level, sun, 40'000.0F).middle(last);
  CHECK_THAT(styled.z, WithinAbs(double{2.0F * lit.z}, 0.01 * double{lit.z}));

  // By night the moon lights it, and with none of the air's colouring shown
  // the light is the moon's own colour, here white.
  Sun night{.towards = glm::normalize(glm::vec3{0.0F, -1.0F, 0.2F})};
  const glm::vec4 dark = air_in_front(*device, earth, eye, level, night, 40'000.0F).middle(last);
  Moon moon{};
  moon.towards = glm::normalize(glm::vec3{0.2F, 1.0F, 0.3F});
  moon.colour = glm::vec3{0.05F};
  moon.air_colour = 0.0F;
  night.moon = moon;
  const glm::vec4 moonlit = air_in_front(*device, earth, eye, level, night, 40'000.0F).middle(last);
  CHECK(moonlit.y > 10.0F * dark.y);
  // The table's brightness times what the air hides, colour by colour, is
  // the light.
  const glm::vec3 moonlight =
      glm::vec3{moonlit} * (1.0F - air_lets_through(earth, eye.y, eye.y, 40'000.0F));
  CHECK_THAT(moonlight.x, WithinAbs(double{moonlight.z}, 0.01 * double{moonlight.z}));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The air in front has values for each frame in flight, and needs a sun with a direction",
          "[gfx][sky][gpu][air_in_front]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const std::vector<std::uint32_t> transmittance = load_spirv(shaders / "transmittance.spv");
  const std::vector<std::uint32_t> multiple = load_spirv(shaders / "multiple-scattering.spv");
  const std::vector<std::uint32_t> sky_view = load_spirv(shaders / "sky-view.spv");
  const std::vector<std::uint32_t> sky_code = load_spirv(shaders / "sky.spv");
  const std::vector<std::uint32_t> air_code = load_spirv(shaders / "air-in-front.spv");
  const Sky sky{*device,
                {.transmittance_code = transmittance,
                 .multiple_scattering_code = multiple,
                 .sky_view_code = sky_view,
                 .sky_code = sky_code,
                 .target_format = sky_table_format}};
  CHECK_THROWS_WITH((AirInFront{*device, sky.tables(), {.code = air_code, .slots = 0}}),
                    ContainsSubstring("at least one frame in flight"));
  AirInFront table{*device, sky.tables(), {.code = air_code}};
  CHECK(table.table().depth() == AirInFront::slices);
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(table.fill(commands, 2, Atmosphere{}, {}, Sun{}),
                      ContainsSubstring("asked for slot 2"));
    CHECK_THROWS_WITH(table.fill(commands, 0, Atmosphere{}, {}, Sun{.towards = glm::vec3{0.0F}}),
                      ContainsSubstring("needs a direction"));
  });
  // Nearer than the first slice's far end, the first slice is read.
  // Further than the reach is read as at the reach, the last slice's middle.
  const float reach = 1024.0F;
  CHECK_THAT(AirInFront::depth_of(-5.0F, reach), WithinAbs(0.5 / 32.0, 1e-6));
  CHECK_THAT(AirInFront::depth_of(0.5F, reach), WithinAbs(0.5 / 32.0, 1e-6));
  CHECK_THAT(AirInFront::depth_of(1.0F, reach), WithinAbs(0.5 / 32.0, 1e-6));
  CHECK_THAT(AirInFront::depth_of(4.0F, reach), WithinAbs(1.5 / 32.0, 1e-6));
  CHECK_THAT(AirInFront::depth_of(5000.0F, reach), WithinAbs(31.5 / 32.0, 1e-6));
  CHECK(device->validation_message_count() == 0);
}
