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

std::vector<std::uint32_t> shader(std::string_view name) {
  return load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / name);
}

// The clouds' shade as it was drawn: one number from 0 to 1 for each pixel.
struct Shaded {
  std::vector<std::byte> bytes;
  // How many metres of ground the picture is across.
  float ground = cloud_shade_across;

  [[nodiscard]] float at(std::uint32_t across, std::uint32_t down) const {
    return static_cast<float>(std::to_integer<std::uint8_t>(
               bytes[std::size_t{down} * cloud_shade_size + across])) /
           255.0F;
  }
  // The pixel for a place on the ground, east and south in metres. The
  // picture is laid over the ground like a tile, so what counts is how far
  // across its own tile the place is.
  [[nodiscard]] float over(glm::vec2 place) const {
    const glm::vec2 pixel = glm::fract(place / ground) * static_cast<float>(cloud_shade_size);
    return at(std::min(static_cast<std::uint32_t>(pixel.x), cloud_shade_size - 1),
              std::min(static_cast<std::uint32_t>(pixel.y), cloud_shade_size - 1));
  }
  [[nodiscard]] float mean() const {
    double sum = 0.0;
    for (const std::byte byte : bytes) {
      sum += std::to_integer<std::uint8_t>(byte);
    }
    return static_cast<float>(sum / (255.0 * static_cast<double>(bytes.size())));
  }
};

// Everything drawing the clouds' shade needs.
struct Shade {
  const Device *device;
  vk::raii::DescriptorSetLayout frame_layout;
  vk::raii::DescriptorSetLayout material_layout;
  SunMap shadows;
  PlainAir no_air;
  PlainShade no_shade;
  Clouds clouds;
  CloudShade shade;
  float ground;
  Buffer copy;

  // `across` metres of ground wide: the wide picture, unless told the fine
  // one's width.
  explicit Shade(const Device &gpu, float across = cloud_shade_across)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)},
        shadows{gpu,
                {.code = shader("shadow.spv"),
                 .pixels = 16,
                 .frame_layout = *frame_layout,
                 .material_layout = *material_layout}},
        no_air{gpu}, no_shade{gpu}, clouds{gpu,
                                           {.code = shader("clouds.spv"),
                                            .noise_code = shader("cloud-noise.spv"),
                                            .upsample_code = shader("cloud-upsample.spv"),
                                            .target_format = vk::Format::eR8G8B8A8Unorm,
                                            .frame_layout = *frame_layout}},
        shade{gpu,
              clouds,
              {.code = shader("cloud-shade.spv"), .frame_layout = *frame_layout, .across = across}},
        ground{across}, copy{gpu, std::size_t{cloud_shade_size} * cloud_shade_size,
                             vk::BufferUsageFlagBits::eTransferDst} {}

  // Changes the picture's layout between two uses.
  void change(const vk::raii::CommandBuffer &commands, vk::ImageLayout from,
              vk::ImageLayout to) const {
    // Every stage and every access on both sides: slower than naming them,
    // and nothing here is timed.
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = shade.picture().handle(),
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .levelCount = 1,
                             .layerCount = 1},
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
  }

  // The shade of a sun's clouds, for a camera at `eye`: drawn whole, or only
  // one strip of it (CloudShade::draw), `seconds` after the scene began.
  [[nodiscard]] Shaded draw(const Sun &sun, glm::vec3 eye = glm::vec3{0.0F},
                            std::optional<std::uint32_t> part = std::nullopt,
                            float seconds = 0.0F) {
    const SkyLight sky{*device, Surroundings{}};
    // The values point at a stand-in for the shade, not at the picture being
    // drawn: nothing here reads it.
    FrameUniforms uniforms{*device,          *frame_layout,   sky,
                           shadows.source(), no_air.source(), no_shade.source()};
    uniforms.write(FrameConstants::from({.eye = eye, .time = seconds}, sun, sky.numbers()));
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      shade.draw(commands, uniforms, sun.clouds, sun.cloud, part);
      change(commands, vk::ImageLayout::eShaderReadOnlyOptimal,
             vk::ImageLayout::eTransferSrcOptimal);
      commands.copyImageToBuffer(
          shade.picture().handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
              .imageExtent = {.width = cloud_shade_size, .height = cloud_shade_size, .depth = 1},
          });
      // Back as a shader reads it, which is how drawing a strip finds it.
      change(commands, vk::ImageLayout::eTransferSrcOptimal,
             vk::ImageLayout::eShaderReadOnlyOptimal);
    });
    const std::span<const std::byte> arrived = copy.bytes();
    return {.bytes = {arrived.begin(), arrived.end()}, .ground = ground};
  }
};

// How wide a pixel is on the ground, in metres.
constexpr float pixel_across = cloud_shade_across / static_cast<float>(cloud_shade_size);

constexpr glm::vec3 straight_up{0.0F, 1.0F, 0.0F};

} // namespace

TEST_CASE("A shade that is the same everywhere holds the share it was given",
          "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    const auto held = [&](const PlainShade &shade) {
      // Kept as plain numbers and not as a colour, which the GPU would
      // un-gamma as it read: 0.2 would come out as 0.03. Reading the bytes
      // back cannot tell the two apart, so the format is asked for.
      CHECK(shade.picture().format() == vk::Format::eR8G8B8A8Unorm);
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

TEST_CASE("A sky with no clouds lets all of the sun through", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    const auto all_through = [](const Shaded &made) {
      return std::ranges::all_of(made.bytes, [](std::byte byte) { return byte == std::byte{255}; });
    };
    // A sky of clouds first, so that what follows has something to clear.
    CHECK_FALSE(all_through(shade.draw({.towards = straight_up, .clouds = CloudLayer{}})));
    CHECK(all_through(shade.draw({.towards = straight_up})));
    // A layer with none of the sky covered is a clear sky too.
    CHECK(all_through(
        shade.draw({.towards = straight_up, .clouds = CloudLayer{.cover = 0.0F, .wisps = 0.0F}})));
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The more of the sky is cloud, the less of the sun gets through", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    float before = 1.0F;
    for (const float cover : {0.15F, 0.4F, 0.7F, 1.0F}) {
      const float now =
          shade.draw({.towards = straight_up, .clouds = CloudLayer{.cover = cover}}).mean();
      CAPTURE(cover, now, before);
      CHECK(now < before - 0.05F);
      before = now;
    }
    // A sky that is all cloud lets little through.
    CHECK(before < 0.2F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Under a high sun a cloud's shade is right under it", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    // Away from the world's middle both ways and by different amounts, so
    // that a picture turned over or on its side would not pass.
    const Cloud cloud{.centre = {3000.0F, 1700.0F, -7000.0F}};
    const Shaded made = shade.draw({.towards = straight_up, .cloud = cloud});
    const glm::vec2 under{cloud.centre.x, cloud.centre.z};
    CHECK(made.over(under) < 0.05F);
    // Past the box's sides, all of the sun.
    for (const glm::vec2 aside : {glm::vec2{1.0F, 0.0F}, glm::vec2{-1.0F, 0.0F},
                                  glm::vec2{0.0F, 1.0F}, glm::vec2{0.0F, -1.0F}}) {
      CAPTURE(aside.x, aside.y);
      CHECK(made.over(under + aside * (0.5F * cloud.size.x + 2.0F * pixel_across)) == 1.0F);
    }
    CHECK(made.over({-under.x, under.y}) == 1.0F);
    CHECK(made.over({under.x, -under.y}) == 1.0F);
    CHECK(made.over({under.y, under.x}) == 1.0F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The fine picture holds the same shade, of the ground nearest the camera",
          "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade fine{*device, cloud_shade_fine_across};
    constexpr float fine_pixel = cloud_shade_fine_across / static_cast<float>(cloud_shade_size);
    // A quarter of the wide picture's pixel: a shadow's edge is found four
    // times as closely.
    STATIC_CHECK(fine_pixel * 4.0F == pixel_across);
    // The wide picture's width is a whole number of the fine one's, which
    // is what lets the one drift serve both.
    STATIC_CHECK(cloud_shade_across == 4.0F * cloud_shade_fine_across);

    const Cloud cloud{.centre = {1000.0F, 1700.0F, -2000.0F}};
    const Shaded made = fine.draw({.towards = straight_up, .cloud = cloud});
    const glm::vec2 under{cloud.centre.x, cloud.centre.z};
    CHECK(made.over(under) < 0.05F);
    // Past the box's sides by two of its own pixels, 39 m, all of the sun:
    // the wide picture cannot say so nearer than 156 m.
    for (const glm::vec2 aside : {glm::vec2{1.0F, 0.0F}, glm::vec2{-1.0F, 0.0F},
                                  glm::vec2{0.0F, 1.0F}, glm::vec2{0.0F, -1.0F}}) {
      CAPTURE(aside.x, aside.y);
      CHECK(made.over(under + aside * (0.5F * cloud.size.x + 2.0F * fine_pixel)) == 1.0F);
    }
    CHECK(made.over({-under.x, under.y}) == 1.0F);
    CHECK(made.over({under.y, under.x}) == 1.0F);

    // It reaches 5 km each way from the camera and no further: a cloud 7 km
    // off is not in it, and the pixel that would be its is the clear ground
    // one width of the picture nearer.
    const Cloud beyond{.centre = {1000.0F, 1700.0F, -7000.0F}};
    const Shaded without = fine.draw({.towards = straight_up, .cloud = beyond});
    CHECK(without.over({beyond.centre.x, beyond.centre.z}) == 1.0F);
    CHECK(without.mean() == 1.0F);
    // Until the camera goes there.
    const Shaded there =
        fine.draw({.towards = straight_up, .cloud = beyond}, glm::vec3{0.0F, 0.0F, -6000.0F});
    CHECK(there.over({beyond.centre.x, beyond.centre.z}) < 0.05F);

    // A picture has to cover some ground.
    const auto no_ground = [&](float across) {
      return CloudShade{*device,
                        fine.clouds,
                        {.code = shader("cloud-shade.spv"),
                         .frame_layout = *fine.frame_layout,
                         .across = across}};
    };
    CHECK_THROWS_AS(no_ground(0.0F), Error);
    CHECK_THROWS_AS(no_ground(std::numeric_limits<float>::quiet_NaN()), Error);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Under a leaning sun a cloud's shade is where the line through it meets the ground",
          "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    const Cloud cloud{};
    const glm::vec2 under{cloud.centre.x, cloud.centre.z};
    // The sun to the east, two metres along for each one up, then to the
    // south: the shade lies as far the other way as the lean times the
    // cloud's height, 3400 m, and the cloud's box reaches 1600 m from its
    // middle.
    for (const glm::vec2 lean : {glm::vec2{2.0F, 0.0F}, glm::vec2{0.0F, 2.0F}}) {
      const Shaded made = shade.draw({.towards = {lean.x, 1.0F, lean.y}, .cloud = cloud});
      CAPTURE(lean.x, lean.y);
      CHECK(made.over(under - lean * cloud.centre.y) < 0.05F);
      CHECK(made.over(under) == 1.0F);
      CHECK(made.over(under + lean * cloud.centre.y) == 1.0F);
    }
    // The sun is never taken to stand lower than lowest_sun_for_shade: on the
    // horizon it shades as it does from there.
    const Shaded lowest = shade.draw({.towards = {1.0F, 0.0F, 0.0F}, .cloud = cloud});
    const glm::vec2 furthest{1.0F / lowest_sun_for_shade, 0.0F};
    CHECK(lowest.over(under - furthest * cloud.centre.y) < 0.05F);
    CHECK(lowest.over(under) == 1.0F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A piece of ground is shaded the same wherever the camera is", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    const Sun sun{.towards = {1.0F, 1.0F, 0.4F}, .clouds = CloudLayer{}};
    const Shaded here = shade.draw(sun);
    // Some kilometres off, and not by a whole number of pixels. The camera
    // has its height too, which changes nothing either.
    const glm::vec3 eye{3333.3F, 700.0F, -4711.1F};
    const Shaded there = shade.draw(sun, eye);
    float most = 0.0F;
    float least = 1.0F;
    float apart = 0.0F;
    // The ground within 14 km of the world's middle, which both pictures
    // cover, in the middle of each of their pixels.
    constexpr int out_to = 180;
    for (int east = -out_to; east < out_to; ++east) {
      for (int south = -out_to; south < out_to; ++south) {
        const glm::vec2 place =
            (glm::vec2{static_cast<float>(east), static_cast<float>(south)} + 0.5F) * pixel_across;
        most = std::max(most, here.over(place));
        least = std::min(least, here.over(place));
        apart = std::max(apart, std::abs(here.over(place) - there.over(place)));
      }
    }
    // There was something to tell apart.
    CHECK(least < 0.05F);
    CHECK(most == 1.0F);
    CAPTURE(apart);
    CHECK(apart < 4.0F / 255.0F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cloud put under the ground shades nothing", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    // The usual cloud is 1200 m tall. Wholly under the ground, nothing of
    // it is between any place and the sun.
    const Sun under{.towards = straight_up, .cloud = Cloud{.centre = {0.0F, -1700.0F, 0.0F}}};
    CHECK(shade.draw(under).mean() == 1.0F);
    // Standing on the ground it shades as much as ever, and half sunk, less
    // than that and more than nothing.
    const float standing =
        shade.draw({.towards = straight_up, .cloud = Cloud{.centre = {0.0F, 600.0F, 0.0F}}}).mean();
    const float half_sunk =
        shade.draw({.towards = straight_up, .cloud = Cloud{.centre = {0.0F, 0.0F, 0.0F}}}).mean();
    CHECK(standing < 0.999F);
    CHECK(half_sunk > standing);
    CHECK(half_sunk < 1.0F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The clouds' shade goes with the clouds as the wind carries them", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    const Sun sun{.towards = {1.0F, 1.0F, 0.4F}, .clouds = CloudLayer{}};
    const Shaded before = shade.draw(sun);
    // Two minutes on, the wind has carried the clouds most of a kilometre:
    // eleven and a half pixels one way and four and a half the other.
    const Shaded after = shade.draw(sun, glm::vec3{0.0F}, std::nullopt, 120.0F);
    float most = 0.0F;
    float least = 1.0F;
    float apart = 0.0F;
    float if_left_behind = 0.0F;
    // The pixels for the clouds within 14 km of the middle, which both
    // pictures hold. Each is the same piece of the clouds in both, so what
    // was drawn two minutes ago is what would be drawn now, and reading the
    // old picture where the new one would be read gives the same shade.
    constexpr int out_to = 180;
    for (int east = -out_to; east < out_to; ++east) {
      for (int south = -out_to; south < out_to; ++south) {
        const glm::vec2 place =
            (glm::vec2{static_cast<float>(east), static_cast<float>(south)} + 0.5F) * pixel_across;
        most = std::max(most, before.over(place));
        least = std::min(least, before.over(place));
        apart = std::max(apart, std::abs(before.over(place) - after.over(place)));
        // What the same comparison would come to had the picture stayed on
        // the ground while the clouds went: each pixel against the one for
        // the clouds that were as far upwind as the wind has blown since.
        const glm::vec2 gone = drift_of(*sun.clouds) * 120.0F;
        if_left_behind =
            std::max(if_left_behind, std::abs(before.over(place) - after.over(place - gone)));
      }
    }
    CHECK(least < 0.05F);
    CHECK(most == 1.0F);
    CAPTURE(apart);
    CHECK(apart < 4.0F / 255.0F);
    // And the check could have failed.
    CHECK(if_left_behind > 0.5F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The clouds' shade drawn a strip at a time is the picture drawn whole",
          "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    const Sun clear{.towards = {1.0F, 1.0F, 0.0F}};
    Sun cloudy = clear;
    cloudy.clouds = CloudLayer{.cover = 0.6F};
    cloudy.cloud = Cloud{};
    const Shaded whole = shade.draw(cloudy);

    // One strip over the shade of a clear sky: its own rows are the whole
    // picture's, and the rest are left as they were.
    static_cast<void>(shade.draw(clear));
    constexpr std::uint32_t strip = 3;
    constexpr std::uint32_t rows = cloud_shade_size / cloud_shade_parts;
    const Shaded one = shade.draw(cloudy, {}, strip);
    int wrong = 0;
    int shaded = 0;
    for (std::uint32_t down = 0; down < cloud_shade_size; ++down) {
      const bool drawn = down / rows == strip;
      for (std::uint32_t across = 0; across < cloud_shade_size; ++across) {
        wrong += one.at(across, down) == (drawn ? whole.at(across, down) : 1.0F) ? 0 : 1;
        shaded += drawn && one.at(across, down) < 0.5F ? 1 : 0;
      }
    }
    CHECK(wrong == 0);
    CHECK(shaded > 1000);

    // And every strip in turn over that is the whole picture, the strip
    // drawn a second time included: it starts from 1 again and is not
    // multiplied by what was there.
    Shaded strips = one;
    for (std::uint32_t part = 0; part < cloud_shade_parts; ++part) {
      strips = shade.draw(cloudy, {}, part);
    }
    CHECK(strips.bytes == whole.bytes);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A strip of the clouds' shade that is not there is refused", "[gfx][cloud-shade]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Shade shade{*device};
    CHECK_THROWS_WITH(shade.draw({}, {}, cloud_shade_parts), ContainsSubstring("8 strips"));
    CHECK_THROWS_AS(shade.draw({}, {}, 1000), Error);
  }
  CHECK(device->validation_message_count() == 0);
}
