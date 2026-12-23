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
  Clouds clouds;
  Image colour;
  Image depth;
  CloudSource source;
  Buffer copy;

  explicit Over(const Device &gpu)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)}, sampler{create_screen_sampler(gpu)},
        shadows{gpu,
                {.code = shader("shadow.spv"),
                 .pixels = 16,
                 .frame_layout = *frame_layout,
                 .material_layout = *material_layout}},
        no_air{gpu}, clouds{gpu,
                            {.code = shader("clouds.spv"),
                             .noise_code = shader("cloud-noise.spv"),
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
        copy{gpu, std::size_t{4} * Picture::side * Picture::side,
             vk::BufferUsageFlagBits::eTransferDst} {}

  // `under` is what the picture is before the cloud, the same everywhere.
  [[nodiscard]] Picture draw(const Cloud &cloud, const Lit &lit, glm::vec4 under = behind) {
    const SkyLight sky{*device, Surroundings{.overhead = glm::vec3{lit.sky},
                                             .horizon = glm::vec3{lit.sky},
                                             .below = glm::vec3{0.0F}}};
    FrameUniforms uniforms{*device, *frame_layout, sky, shadows.source(), no_air.source()};
    uniforms.write(FrameConstants::from({.view_projection = camera()},
                                        {.towards = lit.towards_sun, .colour = lit.sun},
                                        sky.numbers()));
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const auto change = [&](const Image &image, vk::ImageAspectFlags aspect, vk::ImageLayout from,
                              vk::ImageLayout to) {
        // Every stage and every access on both sides: slower than naming
        // them, and nothing here is timed.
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
      };
      const vk::ImageAspectFlags depths = vk::ImageAspectFlagBits::eDepth;
      const vk::ImageAspectFlags colours = vk::ImageAspectFlagBits::eColor;
      change(depth, depths, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal);
      commands.clearDepthStencilImage(
          depth.handle(), vk::ImageLayout::eTransferDstOptimal,
          vk::ClearDepthStencilValue{.depth = lit.surface ? near / *lit.surface : 0.0F},
          vk::ImageSubresourceRange{.aspectMask = depths, .levelCount = 1, .layerCount = 1});
      change(depth, depths, vk::ImageLayout::eTransferDstOptimal,
             vk::ImageLayout::eShaderReadOnlyOptimal);
      change(colour, colours, vk::ImageLayout::eUndefined,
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
      commands.setViewport(0, vk::Viewport{.width = static_cast<float>(extent.width),
                                           .height = static_cast<float>(extent.height),
                                           .minDepth = 0.0F,
                                           .maxDepth = 1.0F});
      commands.setScissor(0, vk::Rect2D{.extent = extent});
      clouds.draw(commands, uniforms, source, cloud);
      commands.endRendering();
      change(colour, colours, vk::ImageLayout::eColorAttachmentOptimal,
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

} // namespace

TEST_CASE("A cloud's numbers are held to what can be drawn", "[gfx][clouds]") {
  STATIC_CHECK(sizeof(CloudConstants) == 12 * sizeof(float));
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
  CHECK_THROWS_AS(CloudConstants::from({.centre = {0.0F, nan, 0.0F}}), Error);
  CHECK_THROWS_AS(CloudConstants::from({.size = {100.0F, 100.0F, infinity}}), Error);
  CHECK_THROWS_AS(CloudConstants::from({.seed = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from({.thickness = infinity}), Error);
  CHECK_THROWS_AS(CloudConstants::from({.wisps = nan}), Error);
  CHECK_THROWS_AS(CloudConstants::from({.glow = -infinity}), Error);
  // One that is a number, but further than the cloud can go, is held to what
  // can be drawn.
  CHECK_NOTHROW(CloudConstants::from({.seed = 1e9F, .wisps = -7.0F}));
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
                                   glm::vec4{glm::vec3{behind}, 0.5F});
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
