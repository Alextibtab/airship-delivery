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

std::vector<std::uint32_t> shader(std::string_view name) {
  return load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / name);
}

// How near the camera sees: a surface this far off has a depth of 1, and one
// `far` metres off has near / far (depths count down to 0 at the far
// distance).
constexpr float near = 1.0F;

// A camera at the world's middle looking along -Z, seeing a quarter turn up
// and down and side to side, with the depths the renderer's cameras give.
glm::mat4 camera() {
  glm::mat4 matrix{0.0F};
  matrix[0][0] = 1.0F;
  // Vulkan's screen has y pointing down.
  matrix[1][1] = -1.0F;
  matrix[2][3] = -1.0F;
  matrix[3][2] = near;
  return matrix;
}

// What every test's cloud is unless it says otherwise: 4 km ahead of the
// camera, filling the middle third of the picture.
Cloud ahead() {
  return {.centre = {0.0F, 0.0F, -4000.0F}, .size = {2000.0F, 1200.0F, 2000.0F}};
}

// What a draw is lit by and stopped by.
struct Lit {
  // The sun's light and where it is, and the light of the sky: from
  // overhead and from all round, with none from below.
  glm::vec3 sun{0.0F};
  glm::vec3 towards_sun{0.0F, 1.0F, 0.0F};
  float sky = 0.0F;
  // How far off the scene's surface is, the same in every pixel. Nothing
  // for no surface.
  std::optional<float> surface{};
  // The seconds since the scene began.
  float time = 0.0F;
};

// A picture with a cloud drawn over it.
struct Picture {
  static constexpr std::uint32_t side = 64;
  std::vector<std::byte> bytes;

  // The pixel `across` and `down` from the top left corner, each number
  // from 0 to 1.
  [[nodiscard]] glm::vec4 at(std::uint32_t across, std::uint32_t down) const {
    const std::size_t first = (std::size_t{down} * side + across) * 4;
    const auto number = [&](std::size_t which) {
      return static_cast<float>(std::to_integer<std::uint8_t>(bytes[first + which])) / 255.0F;
    };
    return {number(0), number(1), number(2), number(3)};
  }
  [[nodiscard]] glm::vec4 middle() const { return at(side / 2, side / 2); }
};

// What the picture is before the cloud: the same everywhere, and blue, so
// that what still shows through the cloud can be told from the cloud's own
// light whenever that light has no blue in it. The blue is one a byte holds
// exactly (153 of 255): a half is not, and whether it then reads back as
// "the same" would hang on which way a GPU rounds it.
constexpr glm::vec4 behind{0.0F, 0.0F, 0.6F, 1.0F};

// Changes an image's layout between two uses.
void change(const vk::raii::CommandBuffer &commands, const Image &image,
            vk::ImageAspectFlags aspect, vk::ImageLayout from, vk::ImageLayout to) {
  // Every stage and every access on both sides: slower than naming them, and
  // nothing here is timed.
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
      .srcAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
      .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
      .dstAccessMask = vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
      .oldLayout = from,
      .newLayout = to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image.handle(),
      .subresourceRange = {.aspectMask = aspect, .levelCount = 1, .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// Everything a cloud's draw needs, and a picture to draw it over.
struct Over {
  static constexpr vk::Format format = vk::Format::eR8G8B8A8Unorm;
  static constexpr vk::Extent2D extent{.width = Picture::side, .height = Picture::side};

  const Device *device;
  vk::raii::DescriptorSetLayout frame_layout;
  vk::raii::DescriptorSetLayout material_layout;
  vk::raii::Sampler sampler;
  SunMap shadows;
  PlainAir no_air;
  PlainShade no_shade;
  Clouds clouds;
  Image colour;
  Image depth;
  CloudSource source;
  // For clouds drawn apart: a picture half the size each way, and how laying
  // it over the picture reads it.
  Image apart;
  CloudsApartSource apart_source;
  Buffer copy;

  explicit Over(const Device &gpu)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)}, sampler{create_screen_sampler(gpu)},
        shadows{gpu,
                {.code = shader("shadow.spv"),
                 .pixels = 16,
                 .frame_layout = *frame_layout,
                 .material_layout = *material_layout}},
        no_air{gpu}, no_shade{gpu}, clouds{gpu,
                                           {.code = shader("clouds.spv"),
                                            .noise_code = shader("cloud-noise.spv"),
                                            .upsample_code = shader("cloud-upsample.spv"),
                                            .target_format = format,
                                            .frame_layout = *frame_layout}},
        colour{gpu,
               {.extent = extent,
                .format = format,
                .usage = vk::ImageUsageFlagBits::eColorAttachment |
                         vk::ImageUsageFlagBits::eTransferSrc}},
        depth{gpu,
              {.extent = extent,
               .format = vk::Format::eD32Sfloat,
               // Cleared to the depth a test asks for, then read by the
               // clouds' pass.
               .usage = vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled,
               .aspect = vk::ImageAspectFlagBits::eDepth}},
        source{gpu, clouds, depth.view(), *sampler},
        apart{
            gpu,
            {.extent = {.width = Picture::side / 2, .height = Picture::side / 2},
             .format = format,
             .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled}},
        apart_source{gpu, clouds, apart.view(), depth.view(), *sampler},
        copy{gpu, std::size_t{4} * Picture::side * Picture::side,
             vk::BufferUsageFlagBits::eTransferDst} {}

  // `cloud` is one cloud or a layer of them. Drawn apart, it goes into the
  // half-size picture first, and `again` times more after the first, each
  // laid on the last; that picture is then laid over the full-size one.
  // `under` is what the full-size picture is before the cloud, the same
  // everywhere.
  template <class Clouded>
  [[nodiscard]] Picture draw(const Clouded &cloud, const Lit &lit,
                             CloudsOnto onto = CloudsOnto::Picture, int again = 0,
                             glm::vec4 under = behind) {
    const SkyLight sky{*device, Surroundings{.overhead = glm::vec3{lit.sky},
                                             .horizon = glm::vec3{lit.sky},
                                             .below = glm::vec3{0.0F}}};
    FrameUniforms uniforms{*device,          *frame_layout,   sky,
                           shadows.source(), no_air.source(), no_shade.source()};
    uniforms.write(FrameConstants::from({.view_projection = camera(), .time = lit.time},
                                        {.towards = lit.towards_sun, .colour = lit.sun},
                                        sky.numbers()));
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const vk::ImageAspectFlags depths = vk::ImageAspectFlagBits::eDepth;
      const vk::ImageAspectFlags colours = vk::ImageAspectFlagBits::eColor;
      change(commands, depth, depths, vk::ImageLayout::eUndefined,
             vk::ImageLayout::eTransferDstOptimal);
      commands.clearDepthStencilImage(
          depth.handle(), vk::ImageLayout::eTransferDstOptimal,
          vk::ClearDepthStencilValue{.depth = lit.surface ? near / *lit.surface : 0.0F},
          vk::ImageSubresourceRange{.aspectMask = depths, .levelCount = 1, .layerCount = 1});
      change(commands, depth, depths, vk::ImageLayout::eTransferDstOptimal,
             vk::ImageLayout::eShaderReadOnlyOptimal);
      const auto whole = [&](vk::Extent2D size) {
        commands.setViewport(0, vk::Viewport{.width = static_cast<float>(size.width),
                                             .height = static_cast<float>(size.height),
                                             .minDepth = 0.0F,
                                             .maxDepth = 1.0F});
        commands.setScissor(0, vk::Rect2D{.extent = size});
      };
      if (onto == CloudsOnto::Apart) {
        change(commands, apart, colours, vk::ImageLayout::eUndefined,
               vk::ImageLayout::eColorAttachmentOptimal);
        const vk::RenderingAttachmentInfo no_cloud{
            .imageView = apart.view(),
            .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
            .loadOp = vk::AttachmentLoadOp::eClear,
            .storeOp = vk::AttachmentStoreOp::eStore,
            .clearValue = vk::ClearValue{vk::ClearColorValue{0.0F, 0.0F, 0.0F, 1.0F}},
        };
        commands.beginRendering(vk::RenderingInfo{
            .renderArea = {.extent = apart.extent()},
            .layerCount = 1,
            .colorAttachmentCount = 1,
            .pColorAttachments = &no_cloud,
        });
        whole(apart.extent());
        for (int time = 0; time <= again; ++time) {
          clouds.draw(commands, uniforms, source, cloud, CloudsOnto::Apart);
        }
        commands.endRendering();
        change(commands, apart, colours, vk::ImageLayout::eColorAttachmentOptimal,
               vk::ImageLayout::eShaderReadOnlyOptimal);
      }
      change(commands, colour, colours, vk::ImageLayout::eUndefined,
             vk::ImageLayout::eColorAttachmentOptimal);
      const vk::RenderingAttachmentInfo attachment{
          .imageView = colour.view(),
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eStore,
          .clearValue = vk::ClearValue{vk::ClearColorValue{under.r, under.g, under.b, under.a}},
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = extent},
          .layerCount = 1,
          .colorAttachmentCount = 1,
          .pColorAttachments = &attachment,
      });
      whole(extent);
      if (onto == CloudsOnto::Apart) {
        clouds.lay_over(commands, apart_source);
      } else {
        clouds.draw(commands, uniforms, source, cloud);
      }
      commands.endRendering();
      change(commands, colour, colours, vk::ImageLayout::eColorAttachmentOptimal,
             vk::ImageLayout::eTransferSrcOptimal);
      commands.copyImageToBuffer(
          colour.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = colours, .layerCount = 1},
              .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
          });
    });
    const std::span<const std::byte> arrived = copy.bytes();
    return {.bytes = {arrived.begin(), arrived.end()}};
  }
};

// The share of the picture behind that still shows at a pixel, for a cloud
// drawn with no light: then the cloud adds nothing of its own, and what is
// left of the blue is what got through.
float through(glm::vec4 pixel) {
  return pixel.b / behind.b;
}

bool same(glm::vec4 a, glm::vec4 b) {
  return glm::all(glm::lessThanEqual(glm::abs(a - b), glm::vec4{0.5F / 255.0F}));
}

// What every test's layer is unless it says otherwise: its bases half a
// kilometre over the camera, which sees it in the top half of the picture
// and not at all in the bottom half. The clouds are small, so that many of
// them are in sight and one sky is much like another.
CloudLayer overhead() {
  return {.base = 500.0F, .height = 800.0F, .size = 600.0F, .speed = 0.0F};
}

// The share of the pixels of some rows that a layer drawn with no light
// hides at least half of what is behind.
float share_hidden(const Picture &picture, std::uint32_t first_row, std::uint32_t rows) {
  int hidden = 0;
  for (std::uint32_t down = first_row; down < first_row + rows; ++down) {
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      hidden += through(picture.at(across, down)) < 0.5F ? 1 : 0;
    }
  }
  return static_cast<float>(hidden) / static_cast<float>(rows * Picture::side);
}

} // namespace

TEST_CASE("A cloud's numbers are held to what can be drawn", "[gfx][clouds]") {
  STATIC_CHECK(sizeof(CloudConstants) == 20 * sizeof(float));
  const CloudConstants plain = CloudConstants::from(
      {.centre = {1.0F, 2.0F, 3.0F}, .size = {200.0F, 100.0F, 400.0F}, .seed = 7.9F});
  CHECK(plain.centre == glm::vec4{1.0F, 2.0F, 3.0F, Cloud{}.thickness});
  CHECK(plain.half_size == glm::vec4{100.0F, 50.0F, 200.0F, Cloud{}.wisps});
  // Which cloud is a whole number.
  CHECK(plain.shape.x == 7.0F);
  CHECK(plain.shape.y == static_cast<float>(Clouds::steps));
  CHECK(plain.shape.z == Cloud{}.glow);

  // Nothing below nothing, a box of some size, and wisps from 0 to 1.
  const CloudConstants held = CloudConstants::from({.size = {0.0F, -5.0F, 0.0F},
                                                    .seed = -3.0F,
                                                    .thickness = -1.0F,
                                                    .wisps = 4.0F,
                                                    .glow = -2.0F});
  CHECK(held.centre.w == 0.0F);
  CHECK(held.half_size == glm::vec4{1.0F, 1.0F, 1.0F, 1.0F});
  CHECK(held.shape.x == 0.0F);
  CHECK(held.shape.z == 0.0F);
}

TEST_CASE("A cloud with a number that is not one is refused", "[gfx][clouds]") {
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  constexpr float infinity = std::numeric_limits<float>::infinity();
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.centre = {0.0F, nan, 0.0F}}), Error);
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.size = {100.0F, 100.0F, infinity}}), Error);
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.seed = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.thickness = infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.wisps = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(Cloud{.glow = -infinity}), Error);
  // One that is a number, but further than the cloud can go, is held to what
  // can be drawn.
  CHECK_NOTHROW(CloudConstants::from(Cloud{.seed = 1e9F, .wisps = -7.0F}));
}

TEST_CASE("A layer's numbers are held to what can be drawn", "[gfx][clouds]") {
  const CloudConstants plain = CloudConstants::from(
      CloudLayer{.base = 900.0F, .height = 1400.0F, .cover = 0.3F, .size = 2000.0F, .seed = 4.2F});
  // The box's bottom is the base and its top the base and the height.
  CHECK(plain.centre.y - plain.half_size.y == 900.0F);
  CHECK(plain.centre.y + plain.half_size.y == 2300.0F);
  CHECK(plain.centre.w == CloudLayer{}.thickness);
  CHECK(plain.half_size.w == CloudLayer{}.wisps);
  // Four times the usual steps, each a quarter as long, unless asked
  // otherwise: what it takes for far clouds not to be striped.
  CHECK(CloudLayer{}.step_rate == 4.0F);
  CHECK(plain.shape ==
        glm::vec4{4.0F, 4.0F * static_cast<float>(Clouds::steps), CloudLayer{}.glow, 1.0F});
  CHECK(plain.layer.x == 0.3F);
  CHECK(plain.layer.y == 2000.0F);
  // And out to as far as a layer is ever drawn.
  CHECK(plain.walk.x == Clouds::layer_step / 4.0F);
  CHECK(plain.walk.y == CloudLayer::most_reach);
  // One cloud's numbers say that it is not a layer.
  CHECK(CloudConstants::from(Cloud{}).shape.w == 0.0F);

  // The clouds drift the way the bearing points: north is -Z, east +X.
  const auto drift = [](float towards) {
    const CloudConstants made =
        CloudConstants::from(CloudLayer{.towards = towards, .speed = 10.0F});
    return glm::vec2{made.layer.z, made.layer.w};
  };
  CHECK(glm::distance(drift(0.0F), glm::vec2{0.0F, -10.0F}) < 1e-4F);
  CHECK(glm::distance(drift(glm::half_pi<float>()), glm::vec2{10.0F, 0.0F}) < 1e-4F);

  // A cover from 0 to 1, clouds and a layer of some size, nothing below
  // nothing.
  const CloudConstants held = CloudConstants::from(CloudLayer{.height = -5.0F,
                                                              .cover = 3.0F,
                                                              .size = 0.0F,
                                                              .speed = -4.0F,
                                                              .seed = -1.0F,
                                                              .thickness = -1.0F,
                                                              .wisps = 7.0F,
                                                              .glow = -1.0F});
  CHECK(held.half_size.y == 0.5F);
  CHECK(held.layer.x == 1.0F);
  CHECK(held.layer.y == Clouds::least_cloud_size);
  CHECK(glm::vec2{held.layer.z, held.layer.w} == glm::vec2{0.0F});
  CHECK(held.shape.x == 0.0F);
  CHECK(held.centre.w == 0.0F);
  CHECK(held.half_size.w == 1.0F);
  CHECK(held.shape.z == 0.0F);
  CHECK(CloudConstants::from(CloudLayer{.cover = -1.0F}).layer.x == 0.0F);

  // A step rate gives that many times the steps, each as many times shorter,
  // and is held from 1 to the most there is.
  const CloudConstants finer = CloudConstants::from(CloudLayer{.step_rate = 2.0F});
  CHECK(finer.shape.y == 2.0F * static_cast<float>(Clouds::steps));
  CHECK(finer.walk.x == Clouds::layer_step / 2.0F);
  const CloudConstants finest = CloudConstants::from(CloudLayer{.step_rate = 100.0F});
  CHECK(finest.shape.y == CloudLayer::most_step_rate * static_cast<float>(Clouds::steps));
  CHECK(finest.walk.x == Clouds::layer_step / CloudLayer::most_step_rate);
  const CloudConstants coarse = CloudConstants::from(CloudLayer{.step_rate = 0.0F});
  CHECK(coarse.shape.y == static_cast<float>(Clouds::steps));
  CHECK(coarse.walk.x == Clouds::layer_step);
  // The reach is held between the nearest and the furthest a layer is drawn.
  CHECK(CloudConstants::from(CloudLayer{.reach = 1.0F}).walk.y == CloudLayer::least_reach);
  CHECK(CloudConstants::from(CloudLayer{.reach = 1e9F}).walk.y == CloudLayer::most_reach);
}

TEST_CASE("A layer with a number that is not one is refused", "[gfx][clouds]") {
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  constexpr float infinity = std::numeric_limits<float>::infinity();
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.base = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.height = infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.cover = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.size = infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.towards = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.speed = -infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.seed = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.thickness = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.wisps = infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.glow = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.step_rate = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from(CloudLayer{.reach = infinity}), Error);
  // One that is a number, but further than a layer can go, is held to what
  // can be drawn.
  CHECK_NOTHROW(CloudConstants::from(CloudLayer{.cover = 9.0F, .seed = 1e9F}));
}

TEST_CASE("A layer of clouds covers as much of the sky as it is asked to", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // The rows that look from 12 to 40 degrees up: through the layer, and
    // far enough along it for dozens of clouds to be in them.
    constexpr std::uint32_t first_row = 5;
    constexpr std::uint32_t rows = 20;
    // With no cover the sky is clear: the picture is as it was, everywhere.
    CloudLayer layer = overhead();
    layer.cover = 0.0F;
    const Picture clear = over.draw(layer, {});
    for (std::uint32_t down = 0; down < Picture::side; down += 3) {
      for (std::uint32_t across = 0; across < Picture::side; across += 3) {
        CAPTURE(across, down);
        CHECK(same(clear.at(across, down), behind));
      }
    }
    // And with nothing eating the clouds' edges away, which is when the
    // noise that roughens their outlines could lift a wisp out of the place
    // in the sky most given to cloud: every pixel, for several skies.
    layer.wisps = 0.0F;
    for (const float seed : {1.0F, 2.0F, 3.0F, 7.0F}) {
      layer.seed = seed;
      const Picture bare = over.draw(layer, {});
      int changed = 0;
      for (std::uint32_t down = 0; down < Picture::side; ++down) {
        for (std::uint32_t across = 0; across < Picture::side; ++across) {
          changed += same(bare.at(across, down), behind) ? 0 : 1;
        }
      }
      CAPTURE(seed);
      CHECK(changed == 0);
    }
    layer = overhead();
    // More cover hides more of it, and all of it hides nearly everything.
    float before = 0.0F;
    for (const float cover : {0.15F, 0.4F, 0.7F, 1.0F}) {
      layer.cover = cover;
      const float now = share_hidden(over.draw(layer, {}), first_row, rows);
      CAPTURE(cover, now, before);
      CHECK(now > before + 0.05F);
      before = now;
    }
    CHECK(before > 0.9F);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A layer of clouds is only between its base and its top", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    CloudLayer layer = overhead();
    layer.cover = 0.8F;
    // From beneath, it is all above the horizon: the bottom half of the
    // picture, which looks down, is as it was.
    const Picture beneath = over.draw(layer, {.sun = glm::vec3{0.5F, 0.5F, 0.0F}});
    CHECK(share_hidden(beneath, 2, 24) > 0.5F);
    for (std::uint32_t down = 33; down < Picture::side; down += 2) {
      for (std::uint32_t across = 0; across < Picture::side; across += 5) {
        CAPTURE(across, down);
        CHECK(same(beneath.at(across, down), behind));
      }
    }
    // The clouds are lit, which the picture behind was not, and the
    // picture's own alpha is left as it was.
    float brightest = 0.0F;
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      brightest = std::max(brightest, beneath.at(across, 12).r);
      CHECK(beneath.at(across, 12).a == 1.0F);
    }
    CHECK(brightest > 0.1F);
    // From above, it is all below the horizon.
    layer.base = -1500.0F;
    const Picture above = over.draw(layer, {});
    CHECK(share_hidden(above, 38, 24) > 0.5F);
    for (std::uint32_t down = 0; down < 31; down += 2) {
      for (std::uint32_t across = 0; across < Picture::side; across += 5) {
        CAPTURE(across, down);
        CHECK(same(above.at(across, down), behind));
      }
    }
    // And from inside it, the walk stops at what the scene drew: with a
    // surface two metres in front of the camera, only two metres of cloud
    // are in the way, which take a tenth of the picture at the very most
    // (0.03 of it a metre, along a slanting line of sight).
    layer.base = -400.0F;
    const Picture open = over.draw(layer, {});
    const Picture shut = over.draw(layer, {.surface = 2.0F});
    CHECK(share_hidden(open, 0, Picture::side) > 0.5F);
    for (std::uint32_t down = 0; down < Picture::side; down += 3) {
      for (std::uint32_t across = 0; across < Picture::side; across += 3) {
        CAPTURE(across, down);
        CHECK(through(shut.at(across, down)) > 0.88F);
      }
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The walk through a layer goes all the way along it", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // A layer that is cloud everywhere, and so thin a cloud that a few
    // kilometres of it hide little: a haze. The camera is in the middle of
    // its height, and the row of pixels just under the picture's middle
    // looks down so slightly (1 in 64) that it is 25 km and more before it
    // comes out of the layer's base, 400 m below. That much haze hides
    // everything. The walk's steps at their plain lengths come to a little
    // over 3 km, which would hide under half (measured: 0.53 to 0.73 of the
    // picture behind got through, and under 0.01 does now). That is with the
    // fewest steps the walk may be given, which is where they fall furthest
    // short, so the test asks for those.
    CloudLayer layer = overhead();
    layer.base = -400.0F;
    layer.cover = 1.0F;
    layer.wisps = 0.0F;
    layer.thickness = 0.0002F;
    layer.step_rate = 1.0F;
    const Picture seen = over.draw(layer, {});
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      CAPTURE(across);
      CHECK(through(seen.at(across, 32)) < 0.1F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A layer is drawn as far as its reach and no further", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // The haze of "The walk through a layer goes all the way along it": the
    // row just under the picture's middle looks along 25 km of it before it
    // comes out of the layer's base, and that much hides everything. Drawn
    // out to 10 km and no further, with the last quarter of that thinning
    // away, there is about a third as much haze in the way, and a fifth to
    // a little over half of what is behind shows (measured: 0.22 to 0.54).
    // That is with the fewest steps the walk may be given, a step rate of 1,
    // so the test asks for those.
    CloudLayer layer = overhead();
    layer.base = -400.0F;
    layer.cover = 1.0F;
    layer.wisps = 0.0F;
    layer.thickness = 0.0002F;
    layer.step_rate = 1.0F;
    const Picture all_the_way = over.draw(layer, {});
    layer.reach = CloudLayer::least_reach;
    const Picture cut_short = over.draw(layer, {});
    for (std::uint32_t across = 0; across < Picture::side; across += 3) {
      CAPTURE(across, through(all_the_way.at(across, 32)), through(cut_short.at(across, 32)));
      CHECK(through(all_the_way.at(across, 32)) < 0.1F);
      CHECK(through(cut_short.at(across, 32)) > 0.15F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A finer walk draws the same sky", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // The rows that look from 12 to 40 degrees up, as for the cover. The
    // clouds in them are a few kilometres off at most, where the fewest
    // steps are short enough already, so four times as many must hide the
    // same share of the sky to within a few pixels in a hundred.
    constexpr std::uint32_t first_row = 5;
    constexpr std::uint32_t rows = 20;
    CloudLayer layer = overhead();
    layer.step_rate = 1.0F;
    const float fewest = share_hidden(over.draw(layer, {}), first_row, rows);
    layer.step_rate = 4.0F;
    const float finer = share_hidden(over.draw(layer, {}), first_row, rows);
    CAPTURE(fewest, finer);
    CHECK(fewest > 0.1F);
    CHECK(std::abs(finer - fewest) < 0.03F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A layer's clouds drift with the wind, and stay put without it", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // How many of the picture's pixels differ between two pictures.
    const auto changed = [](const Picture &a, const Picture &b) {
      int count = 0;
      for (std::uint32_t down = 0; down < Picture::side; ++down) {
        for (std::uint32_t across = 0; across < Picture::side; ++across) {
          count += same(a.at(across, down), b.at(across, down)) ? 0 : 1;
        }
      }
      return count;
    };
    CloudLayer layer = overhead();
    const Picture at_first = over.draw(layer, {});
    // With no wind, a minute later is the same picture.
    CHECK(changed(over.draw(layer, {.time = 60.0F}), at_first) == 0);
    // With a wind, the clouds have moved: 600 m, which is a cloud's width.
    layer.speed = 10.0F;
    CHECK(changed(over.draw(layer, {}), at_first) == 0);
    CHECK(changed(over.draw(layer, {.time = 60.0F}), at_first) > 200);
    // Another sky is another picture.
    layer.speed = 0.0F;
    layer.seed = 5.0F;
    CHECK(changed(over.draw(layer, {}), at_first) > 200);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Clouds drawn apart at half size look as they do drawn at full size",
          "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    const Lit lit{.sun = glm::vec3{0.5F, 0.5F, 0.0F}};
    // The biggest and the average difference between two pictures, in any
    // of a pixel's numbers.
    const auto apart_from = [](const Picture &a, const Picture &b) {
      float most = 0.0F;
      float sum = 0.0F;
      for (std::uint32_t down = 0; down < Picture::side; ++down) {
        for (std::uint32_t across = 0; across < Picture::side; ++across) {
          const glm::vec4 between = glm::abs(a.at(across, down) - b.at(across, down));
          const float here = std::max({between.r, between.g, between.b, between.a});
          most = std::max(most, here);
          sum += here;
        }
      }
      return std::pair{most, sum / static_cast<float>(Picture::side * Picture::side)};
    };
    // One cloud: the same cloud in the same place, soft where its edge is,
    // since a small pixel covers four.
    const Picture full = over.draw(ahead(), lit);
    const Picture half = over.draw(ahead(), lit, CloudsOnto::Apart);
    const auto [most, average] = apart_from(full, half);
    CAPTURE(most, average);
    CHECK(average < 0.02F);
    CHECK(same(half.at(0, 0), behind));
    CHECK(same(half.at(63, 63), behind));
    CHECK(half.middle().r > 0.1F);
    CHECK(half.middle().b < 0.05F);
    CHECK(half.middle().a == 1.0F);
    // A sky of them.
    CloudLayer layer = overhead();
    layer.cover = 0.6F;
    const auto [layer_most, layer_average] =
        apart_from(over.draw(layer, lit), over.draw(layer, lit, CloudsOnto::Apart));
    CAPTURE(layer_most, layer_average);
    CHECK(layer_average < 0.04F);
    // With no cloud the picture is as it was, everywhere.
    Cloud none = ahead();
    none.thickness = 0.0F;
    const Picture empty = over.draw(none, lit, CloudsOnto::Apart);
    for (std::uint32_t along = 0; along < Picture::side; along += 3) {
      CAPTURE(along);
      CHECK(same(empty.at(along, along), behind));
      CHECK(same(empty.at(Picture::side - 1 - along, along), behind));
    }
    // And a surface in front of the cloud hides it, drawn apart too.
    const Picture hidden = over.draw(ahead(), {.surface = 2000.0F}, CloudsOnto::Apart);
    CHECK(same(hidden.middle(), behind));
    CHECK(same(hidden.at(28, 30), behind));
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("One cloud laid on another, drawn apart, hides what both would", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // A thin cloud with no light lets a share of the picture through. The
    // same cloud drawn twice into the picture of clouds lets through that
    // share of that share: the picture's alpha, which is what gets through,
    // was multiplied both times.
    Cloud thin = ahead();
    thin.thickness = 0.0005F;
    thin.wisps = 0.0F;
    const float once = through(over.draw(thin, {}, CloudsOnto::Apart).middle());
    const float twice = through(over.draw(thin, {}, CloudsOnto::Apart, 1).middle());
    CAPTURE(once, twice);
    CHECK(once > 0.3F);
    CHECK(once < 0.9F);
    CHECK(std::abs(twice - once * once) < 0.02F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cloud is laid over the picture where it is, and nowhere else", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    const Picture seen = over.draw(ahead(), {.sun = glm::vec3{0.5F, 0.5F, 0.0F}});
    // Away from the cloud, in the corners and along the edges, the picture
    // is as it was.
    for (const std::uint32_t along : {0U, 20U, 43U, 63U}) {
      CAPTURE(along);
      CHECK(same(seen.at(along, 0), behind));
      CHECK(same(seen.at(along, 63), behind));
      CHECK(same(seen.at(0, along), behind));
      CHECK(same(seen.at(63, along), behind));
    }
    // In the middle is the cloud: lit, which the picture behind was not, and
    // hiding the blue behind it.
    CHECK(seen.middle().r > 0.1F);
    CHECK(seen.middle().b < 0.05F);
    // The picture's own alpha is left as it was. It is a half here, because
    // an alpha of 1 cannot go any higher and so would hide a cloud that adds
    // to it. Looked at where the cloud lets nothing through and where it lets
    // everything through, the two ends of what the pass's own alpha can be. A
    // byte cannot hold a half exactly, so it may read back one step off.
    const Picture half = over.draw(ahead(), {.sun = glm::vec3{0.5F, 0.5F, 0.0F}},
                                   CloudsOnto::Picture, 0, glm::vec4{glm::vec3{behind}, 0.5F});
    CHECK(half.middle().b < 0.05F);
    CHECK(std::abs(half.middle().a - 0.5F) < 1.0F / 255.0F);
    CHECK(std::abs(half.at(0, 0).a - 0.5F) < 1.0F / 255.0F);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cloud stops at what the scene drew in front of it", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // A thin cloud, so that how much of it there is shows in how much gets
    // through: the box is from 3 km to 5 km off.
    Cloud thin = ahead();
    thin.thickness = 0.001F;
    thin.wisps = 0.0F;
    const Picture whole = over.draw(thin, {});
    // A surface beyond the cloud changes nothing.
    CHECK(same(over.draw(thin, {.surface = 6000.0F}).middle(), whole.middle()));
    // One in front of it hides it: the picture is as it was.
    const Picture hidden = over.draw(thin, {.surface = 2000.0F});
    CHECK(same(hidden.middle(), behind));
    CHECK(same(hidden.at(28, 30), behind));
    // And one part of the way through leaves only the cloud in front of
    // it, which lets more through than the whole cloud does.
    const float all = through(whole.middle());
    const float part = through(over.draw(thin, {.surface = 4000.0F}).middle());
    CAPTURE(all, part);
    CHECK(all < 0.9F);
    CHECK(part > all + 0.05F);
    CHECK(part < 1.0F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The walk reaches a cloud far back in a wide, shallow box", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    // 20 km each way and only 200 m high, so the steps are short and there
    // are kilometres of clear air to cross before the heap in the middle. The
    // middle pixel looks a 64th to the right of straight ahead and a 64th
    // down, which 12 km off is 187.5 m each: the box is moved by that, and up
    // by 50 m more, so that the pixel looks at the heap, which is low in it.
    const Cloud shallow{.centre = {187.5F, -137.5F, -12000.0F},
                        .size = {20000.0F, 200.0F, 20000.0F},
                        .wisps = 0.0F};
    const float seen = through(over.draw(shallow, {}).middle());
    CAPTURE(seen);
    CHECK(seen < 0.5F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A thicker cloud lets less of what is behind it through", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    float before = 1.0F;
    for (const float thickness : {0.0003F, 0.001F, 0.003F, 0.03F}) {
      Cloud cloud = ahead();
      cloud.thickness = thickness;
      const float now = through(over.draw(cloud, {}).middle());
      CAPTURE(thickness, now, before);
      CHECK(now < before);
      before = now;
    }
    // A cloud as thick as a real one hides what is behind it altogether.
    CHECK(before == 0.0F);
    // And one of no thickness is not there.
    Cloud none = ahead();
    none.thickness = 0.0F;
    CHECK(same(over.draw(none, {}).middle(), behind));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A cloud is lit by the sun, from the sun's side, and by the sky", "[gfx][clouds][gpu]") {
  const auto device = open_device({.validation = Validation::Required});
  {
    Over over{*device};
    const Cloud cloud = ahead();
    // With no light it is black.
    const Picture dark = over.draw(cloud, {});
    CHECK(dark.middle().r == 0.0F);

    // Where the cloud is in the picture: the pixels it hides the blue of.
    // How bright a part of it is, is the red of those pixels there, added
    // up and divided by how many there are.
    const auto brightness = [&](const Picture &picture, auto &&in_part) {
      float sum = 0.0F;
      int count = 0;
      for (std::uint32_t down = 0; down < Picture::side; ++down) {
        for (std::uint32_t across = 0; across < Picture::side; ++across) {
          if (through(dark.at(across, down)) < 0.05F && in_part(across, down)) {
            sum += picture.at(across, down).r;
            ++count;
          }
        }
      }
      REQUIRE(count > 10);
      return sum / static_cast<float>(count);
    };
    // The cloud's base is 600 m below the camera's height and 4 km off: 5
    // rows below the middle. Rows count down the picture.
    const auto upper = [](std::uint32_t, std::uint32_t down) { return down < 34; };
    const auto lower = [](std::uint32_t, std::uint32_t down) { return down >= 34; };
    const auto left = [](std::uint32_t across, std::uint32_t) { return across < 32; };
    const auto right = [](std::uint32_t across, std::uint32_t) { return across >= 32; };

    // The sky alone lights it, and its top more than its base.
    const Picture by_sky = over.draw(cloud, {.sky = 0.4F});
    const float top = brightness(by_sky, upper);
    const float base = brightness(by_sky, lower);
    CAPTURE(top, base);
    CHECK(base > 0.05F);
    CHECK(top > 1.15F * base);

    // The sun to the right lights the right side more than the left, and
    // the other way about.
    const glm::vec3 sunlight{0.4F};
    const Picture from_right =
        over.draw(cloud, {.sun = sunlight, .towards_sun = {1.0F, 0.2F, 0.0F}});
    const Picture from_left =
        over.draw(cloud, {.sun = sunlight, .towards_sun = {-1.0F, 0.2F, 0.0F}});
    const float right_lit_left = brightness(from_right, left);
    const float right_lit_right = brightness(from_right, right);
    const float left_lit_left = brightness(from_left, left);
    const float left_lit_right = brightness(from_left, right);
    CAPTURE(right_lit_left, right_lit_right, left_lit_left, left_lit_right);
    CHECK(right_lit_right > 1.5F * right_lit_left);
    CHECK(left_lit_left > 1.5F * left_lit_right);

    // The sunlit face of a thick cloud is about as bright as white paper in
    // the same sun, which would be the sun's colour: here with the sun
    // behind the camera.
    const float face =
        over.draw(cloud, {.sun = sunlight, .towards_sun = {0.0F, 0.3F, 1.0F}}).middle().r;
    CAPTURE(face);
    CHECK(face > 0.5F * sunlight.r);
    CHECK(face < 1.2F * sunlight.r);
  }
  CHECK(device->validation_message_count() == 0);
}
