#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.sim;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Approx;

namespace {

std::vector<std::uint32_t> shader(std::string_view name) {
  return load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / name);
}

// How near the camera sees: a surface this far ahead has a depth of 1, and
// one `ahead` metres ahead has near / ahead (depths count down to 0 endlessly
// far away).
constexpr float near = 0.1F;

// Where the camera is and how it is turned. It sees a quarter turn up and
// down and side to side, with the depths the renderer's cameras give.
struct Eye {
  glm::vec3 at{0.0F, 10.0F, 0.0F};
  glm::vec3 towards{0.0F, 0.0F, -1.0F};
  glm::vec3 up{0.0F, 1.0F, 0.0F};
  // How many times narrower than that quarter turn it sees, as a telescope
  // does: for a test of what is a long way off, which would otherwise be
  // less than one pixel.
  float narrowed = 1.0F;

  [[nodiscard]] glm::mat4 matrix() const {
    glm::mat4 lens{0.0F};
    lens[0][0] = narrowed;
    // Vulkan's screen has y pointing down.
    lens[1][1] = -narrowed;
    lens[2][3] = -1.0F;
    lens[3][2] = near;
    return lens * glm::lookAt(at, at + towards, up);
  }
};

// What a draw is lit by, and what is in the picture before it.
struct Lit {
  // Light of this colour from everywhere round the scene.
  glm::vec3 sky{0.0F};
  glm::vec3 sun{0.0F};
  glm::vec3 towards_sun{0.0F, 1.0F, 0.0F};
  std::span<const PointLight> lights{};
  // The air in front, in place of none, and how far that table reaches.
  const PlainAir *air = nullptr;
  float air_reach = 1.0F;
  // What the air takes out of a ray in a kilometre, alike for every colour
  // and at every height (FrameConstants::air_takes).
  float air_takes = 0.0F;
  // The depth every pixel starts with: nothing drawn, unless a test says
  // something is there already.
  float behind = 0.0F;
  // How long whatever is shown has been shown, in seconds: what moves the
  // ripples.
  float seconds = 0.0F;
  // The sea's waves as they stand, and the place their angles are worked
  // out for.
  std::span<const SeaWave> waves{};
  glm::vec2 waves_around{0.0F};
  // How many rows of pixels the sea is told the picture has, which decides
  // which waves are too small on the screen to move the surface. A test of
  // something else says there are far more than there are, and then none is.
  std::uint32_t rows_told = 64;
  // The ground under the sea, if it is told of any.
  const SeaBed *bed = nullptr;
  // Where things have just fallen in.
  std::span<const SeaSplash> splashes{};
};

// What every pixel holds before the sea is drawn. Its last number is 0 and
// the sea's is 1, which is how the two are told apart.
constexpr glm::vec4 untouched{0.25F, 0.5F, 0.75F, 0.0F};

// A picture with the sea drawn in it, and its depths.
struct Picture {
  static constexpr std::uint32_t side = 64;
  std::vector<glm::vec4> colours;
  std::vector<float> depths;

  // The pixel `across` and `down` from the top left corner.
  [[nodiscard]] glm::vec4 colour(std::uint32_t across, std::uint32_t down) const {
    return colours[std::size_t{down} * side + across];
  }
  [[nodiscard]] float depth(std::uint32_t across, std::uint32_t down) const {
    return depths[std::size_t{down} * side + across];
  }
  [[nodiscard]] bool sea(std::uint32_t across, std::uint32_t down) const {
    return colour(across, down).a == 1.0F;
  }
  // Every row from `from` up to `to` is all sea, or none of it is.
  [[nodiscard]] bool rows_are(bool wanted, std::uint32_t from, std::uint32_t to) const {
    for (std::uint32_t down = from; down < to; ++down) {
      for (std::uint32_t across = 0; across < side; ++across) {
        if (sea(across, down) != wanted) {
          return false;
        }
      }
    }
    return true;
  }
  // No pixel holds a number that is not one.
  [[nodiscard]] bool all_numbers() const {
    return std::ranges::all_of(colours, [](glm::vec4 pixel) {
      return std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b);
    });
  }
};

// How far below level the middle of a row of pixels looks, as a tangent:
// for a camera looking level, the row shows the sea `height / tangent`
// metres ahead.
float tangent_of(std::uint32_t down) {
  return (static_cast<float>(down) + 0.5F) / (0.5F * Picture::side) - 1.0F;
}

// Everything a draw of the sea needs, and a picture and depths to draw to.
struct Water {
  static constexpr vk::Format format = vk::Format::eR32G32B32A32Sfloat;
  static constexpr vk::Extent2D extent{.width = Picture::side, .height = Picture::side};
  static constexpr std::size_t pixels = std::size_t{Picture::side} * Picture::side;

  const Device *device;
  vk::raii::DescriptorSetLayout frame_layout;
  vk::raii::DescriptorSetLayout material_layout;
  SunMap shadows;
  PlainAir no_air;
  PlainShade no_shade;
  SeaSurface surface;
  Image colour;
  Image depth;
  Buffer colour_copy;
  Buffer depth_copy;

  explicit Water(const Device &gpu)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)},
        shadows{gpu,
                {.code = shader("shadow.spv"),
                 .pixels = 16,
                 .frame_layout = *frame_layout,
                 .material_layout = *material_layout}},
        no_air{gpu}, no_shade{gpu}, surface{gpu,
                                            {.code = shader("sea.spv"),
                                             .target_format = format,
                                             .frame_layout = *frame_layout,
                                             .material_layout = *material_layout}},
        colour{gpu,
               {.extent = extent,
                .format = format,
                .usage = vk::ImageUsageFlagBits::eColorAttachment |
                         vk::ImageUsageFlagBits::eTransferSrc}},
        depth{gpu,
              {.extent = extent,
               .format = vk::Format::eD32Sfloat,
               .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                        vk::ImageUsageFlagBits::eTransferSrc,
               .aspect = vk::ImageAspectFlagBits::eDepth}},
        colour_copy{gpu, pixels * sizeof(glm::vec4), vk::BufferUsageFlagBits::eTransferDst},
        depth_copy{gpu, pixels * sizeof(float), vk::BufferUsageFlagBits::eTransferDst} {}

  // The sea drawn calm, whatever ripples it asks for: most of what is
  // tested here is true of a flat sea, and is tested on one.
  [[nodiscard]] Picture draw(Sea sea, const Eye &eye, const Lit &lit = {}) {
    sea.ripples = 0.0F;
    return draw_rippled(sea, eye, lit);
  }

  // The sea drawn as it is, ripples and all.
  [[nodiscard]] Picture draw_rippled(const Sea &sea, const Eye &eye, const Lit &lit = {}) {
    const SkyLight sky{*device, Surroundings::even(lit.sky)};
    FrameUniforms uniforms{*device,
                           *frame_layout,
                           sky,
                           shadows.source(),
                           (lit.air != nullptr ? *lit.air : no_air).source(),
                           no_shade.source(),
                           lit.bed};
    FrameConstants constants =
        FrameConstants::from({.view_projection = eye.matrix(),
                              .eye = eye.at,
                              .time = lit.seconds,
                              .lights = lit.lights,
                              .sea_waves = lit.waves,
                              .sea_waves_around = lit.waves_around,
                              .sea_splashes = lit.splashes},
                             {.towards = lit.towards_sun, .colour = lit.sun}, sky.numbers());
    if (lit.bed != nullptr) {
      constants.show_sea_bed(lit.bed->patches());
    }
    constants.air_in_front.x = lit.air_reach;
    constants.air_takes = {glm::vec3{lit.air_takes}, 1e9F};
    uniforms.write(constants);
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
      change(colour, colours, vk::ImageLayout::eUndefined,
             vk::ImageLayout::eColorAttachmentOptimal);
      change(depth, depths, vk::ImageLayout::eUndefined, vk::ImageLayout::eDepthAttachmentOptimal);
      const vk::RenderingAttachmentInfo colour_attachment{
          .imageView = colour.view(),
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eStore,
          .clearValue = vk::ClearValue{vk::ClearColorValue{untouched.r, untouched.g, untouched.b,
                                                           untouched.a}},
      };
      const vk::RenderingAttachmentInfo depth_attachment{
          .imageView = depth.view(),
          .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eStore,
          .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = lit.behind}},
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = extent},
          .layerCount = 1,
          .colorAttachmentCount = 1,
          .pColorAttachments = &colour_attachment,
          .pDepthAttachment = &depth_attachment,
      });
      commands.setViewport(0, vk::Viewport{.width = static_cast<float>(extent.width),
                                           .height = static_cast<float>(extent.height),
                                           .minDepth = 0.0F,
                                           .maxDepth = 1.0F});
      commands.setScissor(0, vk::Rect2D{.extent = extent});
      surface.draw(commands, uniforms, sea, std::ranges::any_of(lit.waves, is_a_wave),
                   lit.rows_told);
      commands.endRendering();
      change(colour, colours, vk::ImageLayout::eColorAttachmentOptimal,
             vk::ImageLayout::eTransferSrcOptimal);
      change(depth, depths, vk::ImageLayout::eDepthAttachmentOptimal,
             vk::ImageLayout::eTransferSrcOptimal);
      const auto whole = [&](vk::ImageAspectFlags aspect) {
        return vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = aspect, .layerCount = 1},
            .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
        };
      };
      commands.copyImageToBuffer(colour.handle(), vk::ImageLayout::eTransferSrcOptimal,
                                 colour_copy.handle(), whole(colours));
      commands.copyImageToBuffer(depth.handle(), vk::ImageLayout::eTransferSrcOptimal,
                                 depth_copy.handle(), whole(depths));
    });
    Picture picture{.colours = std::vector<glm::vec4>(pixels),
                    .depths = std::vector<float>(pixels)};
    std::memcpy(picture.colours.data(), colour_copy.bytes().data(), pixels * sizeof(glm::vec4));
    std::memcpy(picture.depths.data(), depth_copy.bytes().data(), pixels * sizeof(float));
    return picture;
  }
};

// Water that gives back none of the light that goes into it: what is seen of
// it is only what bounces off its top.
constexpr Sea black{.colour = glm::vec3{0.0F}, .roughness = 0.0F};

} // namespace

TEST_CASE("A sea's numbers are held to what can be drawn", "[gfx][sea]") {
  const DrawConstants sent =
      SeaSurface::constants_for({.level = 12.0F, .colour = {0.1F, -1.0F, 0.3F}, .roughness = 7.0F});
  // Lifted to its level, and nothing else done to it.
  CHECK(sent.model * glm::vec4{3.0F, 0.0F, -5.0F, 1.0F} == glm::vec4{3.0F, 12.0F, -5.0F, 1.0F});
  CHECK(sent.model * glm::vec4{1.0F, 0.0F, 0.0F, 0.0F} == glm::vec4{1.0F, 0.0F, 0.0F, 0.0F});
  CHECK(sent.colour == glm::vec4{0.1F, 0.0F, 0.3F, 1.0F});
  // Not metal, and no rougher than rough.
  CHECK(sent.material.x == 0.0F);
  CHECK(sent.material.y == 1.0F);
  CHECK(SeaSurface::constants_for({.roughness = -1.0F}).material.y == 0.0F);
}

TEST_CASE("The sea reaches the horizon, and no higher", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const std::uint32_t half = Picture::side / 2;

  // A camera looking level has the horizon across its middle, however high
  // it is, whichever way it faces and wherever the sea lies below it.
  const std::array<std::pair<Sea, Eye>, 4> level_views{{
      {Sea{}, Eye{}},
      {Sea{}, Eye{.at = {40.0F, 3000.0F, -7.0F}}},
      {Sea{},
       Eye{.at = {2.0F, 10.0F, 9.0F}, .towards = glm::normalize(glm::vec3{0.6F, 0.0F, 0.8F})}},
      {Sea{.level = 250.0F}, Eye{.at = {0.0F, 260.0F, 0.0F}}},
  }};
  for (std::size_t view = 0; view < level_views.size(); ++view) {
    CAPTURE(view);
    const Picture seen = water.draw(level_views[view].first, level_views[view].second);
    CHECK(seen.rows_are(false, 0, half));
    CHECK(seen.rows_are(true, half, Picture::side));
    CHECK(seen.all_numbers());
    // Where there is no sea, nothing was written: not a colour, not a depth.
    CHECK(seen.colour(5, 3) == untouched);
    CHECK(seen.depth(5, 3) == 0.0F);
  }

  // Looking down it fills the picture, and looking up it is not in it.
  CHECK(water.draw({}, {.towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}})
            .rows_are(true, 0, Picture::side));
  CHECK(water.draw({}, {.towards = {0.0F, 1.0F, 0.0F}, .up = {0.0F, 0.0F, 1.0F}})
            .rows_are(false, 0, Picture::side));

  // From underneath it is overhead: the top half of a level view.
  const Picture from_below = water.draw({}, {.at = {0.0F, -10.0F, 0.0F}});
  CHECK(from_below.rows_are(true, 0, half));
  CHECK(from_below.rows_are(false, half, Picture::side));
  CHECK(device->validation_message_count() == 0);
}

// The ways a camera is turned for the tests of the sea from every side.
// Each compass point, where a corner set by the compass lay straight across
// the view, which is what went wrong; the ways half way between, where the
// corners set by the camera's heading lie along the compass; and one way
// that is neither. Degrees clockwise from north.
constexpr std::array headings{0.0F, 45.0F, 90.0F, 135.0F, 180.0F, 225.0F, 270.0F, 315.0F, 17.0F};

// A camera 3 m over the sea, turned that way and looking that many degrees
// below level.
Eye facing(float turned, float down_by) {
  const float round = glm::radians(turned);
  const float tilt = glm::radians(down_by);
  return {.at = {0.0F, 3.0F, -300.0F},
          .towards = {std::sin(round) * std::cos(tilt), -std::sin(tilt),
                      -std::cos(round) * std::cos(tilt)}};
}

TEST_CASE("The sea is whole whichever way the camera faces", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // A calm sea under an even sky looks the same on the left of the picture
  // as on the right, from a camera that is not tipped to one side. With the
  // sea's far corners set by the compass, a camera facing due north and
  // looking two degrees down or more had the west half of its sea drawn flat
  // and dark, and not up to the horizon.
  for (const float turned : headings) {
    for (const float down_by : {-60.0F, 0.0F, 2.0F, 4.0F, 5.0F, 30.0F, 89.0F}) {
      CAPTURE(turned, down_by);
      const Picture seen = water.draw({}, facing(turned, down_by), {.sky = glm::vec3{1.0F}});
      REQUIRE(seen.all_numbers());
      int unlike = 0;
      for (std::uint32_t down = 0; down < Picture::side; ++down) {
        for (std::uint32_t across = 0; across < Picture::side / 2; ++across) {
          const std::uint32_t mirrored = Picture::side - 1 - across;
          if (seen.sea(across, down) != seen.sea(mirrored, down) ||
              std::abs(seen.colour(across, down).r - seen.colour(mirrored, down).r) > 2e-3F) {
            ++unlike;
          }
        }
      }
      CHECK(unlike == 0);
      // Looking level or down there is sea at the foot of the picture, and
      // looking well up there is none.
      CHECK(seen.sea(32, 63) == (down_by >= 0.0F));
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sea's depths are those of a flat surface at its height", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};

  SECTION("looking level, each row is as far ahead as its angle says") {
    const float height = 6.0F;
    const Picture seen = water.draw({.level = 4.0F}, {.at = {0.0F, 4.0F + height, 0.0F}});
    for (const std::uint32_t down : {32U, 33U, 40U, 48U, 63U}) {
      CAPTURE(down);
      const float expected = near * tangent_of(down) / height;
      CHECK(seen.depth(3, down) == Approx(expected).epsilon(1e-3));
      CHECK(seen.depth(60, down) == Approx(expected).epsilon(1e-3));
    }
  }

  SECTION("from any camera, every pixel's depth leads back to the sea's level") {
    const Sea sea{.level = -30.0F};
    const Eye eye{.at = {5.0F, 40.0F, -3.0F},
                  .towards = glm::normalize(glm::vec3{0.3F, -0.5F, -0.8F})};
    const Picture seen = water.draw(sea, eye);
    const glm::mat4 back = glm::inverse(eye.matrix());
    std::size_t looked_at = 0;
    for (std::uint32_t down = 0; down < Picture::side; down += 3) {
      for (std::uint32_t across = 0; across < Picture::side; across += 3) {
        if (!seen.sea(across, down)) {
          continue;
        }
        ++looked_at;
        const glm::vec4 on_screen{(static_cast<float>(across) + 0.5F) / 32.0F - 1.0F,
                                  (static_cast<float>(down) + 0.5F) / 32.0F - 1.0F,
                                  seen.depth(across, down), 1.0F};
        const glm::vec4 place = back * on_screen;
        const glm::vec3 world = glm::vec3{place} / place.w;
        CAPTURE(across, down, world.x, world.y, world.z);
        // Within a thousandth of how far off the place is.
        CHECK(std::abs(world.y - sea.level) < 1e-3F * glm::distance(world, eye.at));
      }
    }
    // Most of this view is sea.
    CHECK(looked_at > 200);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sea hides what is under it and is hidden by what is nearer", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Something already drawn everywhere, as far ahead as the sea is half-way
  // down the lower half of a level view: between rows 47 and 48.
  const float height = 10.0F;
  const float there = near * 0.5F / height;
  const Picture seen = water.draw({}, {}, {.behind = there});
  // Above that row the sea is further off than the thing, and is not drawn;
  // below it the sea is nearer, and is.
  CHECK(seen.rows_are(false, 0, 48));
  CHECK(seen.rows_are(true, 48, Picture::side));
  CHECK(seen.depth(20, 40) == there);
  CHECK(seen.depth(20, 56) > there);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sea mirrors the sky faintly from above and nearly wholly along it", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const Lit white_sky{.sky = glm::vec3{1.0F}};

  // Straight down, water bounces a fiftieth of the light off its top: half
  // what the other things drawn do, which bounce a twenty-fifth.
  const Picture down =
      water.draw(black, {.towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}}, white_sky);
  const float head_on = down.colour(32, 32).r;
  CHECK(head_on > 0.018F);
  CHECK(head_on < 0.03F);

  // Looking level, each row nearer the horizon mirrors more, and the row at
  // the horizon most of the sky.
  const Picture level = water.draw(black, {}, white_sky);
  for (std::uint32_t row = 33; row < Picture::side; ++row) {
    CAPTURE(row);
    CHECK(level.colour(20, row - 1).r > level.colour(20, row).r);
  }
  CHECK(level.colour(20, 32).r > 0.7F);
  CHECK(level.colour(20, 63).r < 0.05F);
  // It is the sky's colour that is mirrored.
  const Picture orange = water.draw(black, {}, {.sky = {1.0F, 0.5F, 0.0F}});
  const glm::vec4 far = orange.colour(20, 32);
  CHECK(far.g == Approx(0.5F * far.r).epsilon(0.01));
  CHECK(far.b == Approx(0.0F).margin(1e-4));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Seen from above, the sea is the colour of its water", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const Eye down{.towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}};
  const Lit white_sky{.sky = glm::vec3{1.0F}};
  const float mirrored = water.draw(black, down, white_sky).colour(32, 32).r;
  const glm::vec3 water_colour{0.2F, 0.4F, 0.6F};
  const glm::vec4 seen =
      water.draw({.colour = water_colour, .roughness = 0.0F}, down, white_sky).colour(32, 32);
  // Under a white sky as bright as 1 from every side, what does not bounce
  // off the top goes in, and the water's share of it comes back out.
  for (int channel = 0; channel < 3; ++channel) {
    CAPTURE(channel);
    CHECK(seen[channel] ==
          Approx(mirrored + (1.0F - mirrored) * water_colour[channel]).epsilon(0.02));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sun's highlight is where a mirror would show the sun", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // The sun ahead of a level camera, as high above the horizon as row 48
  // looks below it: a flat mirror shows it in that row.
  const float up = tangent_of(48);
  const Lit sunny{.sun = glm::vec3{1.0F},
                  .towards_sun = glm::normalize(glm::vec3{0.0F, up, -1.0F})};
  // The row of the middle column that is brightest, and how many rows are
  // at least half as bright as it.
  struct Highlight {
    std::uint32_t row = 0;
    int breadth = 0;
  };
  const auto highlight_on = [&](float roughness) {
    const Picture seen = water.draw({.colour = glm::vec3{0.0F}, .roughness = roughness}, {}, sunny);
    Highlight found;
    float brightest = 0.0F;
    for (std::uint32_t row = 32; row < Picture::side; ++row) {
      if (seen.colour(32, row).r > brightest) {
        brightest = seen.colour(32, row).r;
        found.row = row;
      }
    }
    for (std::uint32_t row = 32; row < Picture::side; ++row) {
      found.breadth += seen.colour(32, row).r >= 0.5F * brightest ? 1 : 0;
    }
    // The sun is straight ahead, so the two middle columns are alike.
    CHECK(seen.colour(31, found.row).r == Approx(brightest).epsilon(0.01));
    CHECK(brightest > 0.0F);
    return found;
  };
  const Highlight smooth = highlight_on(0.2F);
  CAPTURE(smooth.row, smooth.breadth);
  CHECK(smooth.row >= 47);
  CHECK(smooth.row <= 49);
  // A rougher sea spreads it over more rows.
  const Highlight rough = highlight_on(0.5F);
  CAPTURE(rough.row, rough.breadth);
  CHECK(rough.breadth > smooth.breadth);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A light over the sea lights the water under it", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Over the place the pixel 25 across and 53 down shows, from a level
  // camera 10 above the sea: which says the shader knows where each pixel's
  // water is, as the shadows and the air in front need it to.
  const float ahead = 10.0F / tangent_of(53);
  const float aside = ((25.0F + 0.5F) / 32.0F - 1.0F) * ahead;
  const PointLight lamp{
      .place = {aside, 2.0F, -ahead}, .colour = glm::vec3{100.0F}, .reach = 50.0F};
  // Matt white water, so that what is seen is the light that falls on it.
  const Picture seen = water.draw({.colour = glm::vec3{1.0F}, .roughness = 1.0F}, {},
                                  {.lights = std::span{&lamp, 1}});
  std::uint32_t brightest_across = 0;
  std::uint32_t brightest_down = 0;
  float brightest = 0.0F;
  for (std::uint32_t down = 32; down < Picture::side; ++down) {
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      if (seen.colour(across, down).r > brightest) {
        brightest = seen.colour(across, down).r;
        brightest_across = across;
        brightest_down = down;
      }
    }
  }
  CAPTURE(brightest_across, brightest_down, brightest);
  CHECK(brightest > 1.0F);
  CHECK(std::abs(static_cast<int>(brightest_across) - 25) <= 1);
  CHECK(std::abs(static_cast<int>(brightest_down) - 53) <= 1);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The sea is seen through the air in front of it", "[gfx][sea]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const Sea sea{.colour = {0.2F, 0.4F, 0.6F}};
  const Picture plain = water.draw(sea, {}, {.sky = glm::vec3{1.0F}});
  // A table that says the air is this bright for each part of the sea that
  // it hides, and air that takes a hundredth of a ray every metre.
  const glm::vec3 glow{2.0F, 3.0F, 4.0F};
  const std::array haze{glm::vec4{glow, 0.0F}};
  const PlainAir air{*device, haze};
  const Picture hazy = water.draw(
      sea, {}, {.sky = glm::vec3{1.0F}, .air = &air, .air_reach = 1024.0F, .air_takes = 10.0F});
  // At the horizon, in the middle, and near the camera. How much of the sea
  // gets through is worked out for each pixel from how far off it is, so it
  // differs from row to row; whatever it is, each colour is that share of
  // the sea and the rest of the air.
  std::array<float, 3> through{};
  std::size_t row = 0;
  for (const std::uint32_t down : {32U, 45U, 63U}) {
    CAPTURE(down);
    const glm::vec3 bare{plain.colour(40, down)};
    const glm::vec3 seen{hazy.colour(40, down)};
    const float share = (seen.b - glow.b) / (bare.b - glow.b);
    const glm::vec3 expected = share * bare + (1.0F - share) * glow;
    CHECK(glm::all(glm::lessThan(glm::abs(seen - expected), glm::vec3{2e-3F})));
    through[row++] = share;
  }
  // Next to nothing of the sea is left in the row under the horizon, where
  // it is over half a kilometre off; more of it shows the nearer it is, and
  // never all.
  CHECK(std::abs(through[0]) < 0.01F);
  CHECK(through[1] > through[0] + 0.05F);
  CHECK(through[2] > through[1] + 0.05F);
  CHECK(through[2] < 1.0F);
  CHECK(hazy.all_numbers());
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sea's ripples are sent as a slope, a length and a drift", "[gfx][sea][ripples]") {
  // Drifting east at 2 m a second: +X, and nothing south.
  DrawConstants sent = SeaSurface::constants_for({.ripples = 0.2F,
                                                  .ripple_size = 9.0F,
                                                  .ripple_towards = glm::half_pi<float>(),
                                                  .ripple_speed = 2.0F});
  CHECK(sent.material.z == 0.2F);
  CHECK(sent.material.w == 9.0F);
  CHECK(sent.emissive.x == Approx(2.0F));
  CHECK(sent.emissive.y == Approx(0.0F).margin(1e-6));
  // And whether its waves are to move it, which they are unless it says not.
  CHECK(sent.emissive.z == 1.0F);
  CHECK(SeaSurface::constants_for({.moved_by_waves = false}).emissive.z == 0.0F);
  // North is -Z, and south-west is west and south in equal parts.
  sent = SeaSurface::constants_for({.ripple_towards = 0.0F, .ripple_speed = 3.0F});
  CHECK(sent.emissive.x == Approx(0.0F).margin(1e-6));
  CHECK(sent.emissive.y == Approx(-3.0F));
  sent = SeaSurface::constants_for({.ripple_towards = glm::radians(225.0F), .ripple_speed = 1.0F});
  CHECK(sent.emissive.x == Approx(-std::numbers::sqrt2_v<float> / 2.0F));
  CHECK(sent.emissive.y == Approx(std::numbers::sqrt2_v<float> / 2.0F));
  // Held to what can be drawn.
  CHECK(SeaSurface::constants_for({.ripples = 7.0F}).material.z == SeaSurface::most_ripples);
  CHECK(SeaSurface::constants_for({.ripples = -1.0F}).material.z == 0.0F);
  CHECK(SeaSurface::constants_for({.ripple_size = 0.0F}).material.w ==
        SeaSurface::least_ripple_size);
  sent = SeaSurface::constants_for({.ripple_speed = -4.0F});
  CHECK(sent.emissive.x == 0.0F);
  CHECK(std::abs(sent.emissive.y) == 0.0F);
}

namespace {

// A sea that mirrors and gives back nothing of its own, with ripples: what
// is seen of it is the sky, more of it the flatter each ripple is looked
// along.
constexpr Sea rippled{
    .colour = glm::vec3{0.0F}, .roughness = 0.0F, .ripples = 0.15F, .ripple_size = 8.0F};
constexpr Lit under_a_white_sky{.sky = glm::vec3{1.0F}};

// How far a row of a rippled sea's picture is from the same row of the calm
// sea's: the root of the mean of the square of how much brighter or dimmer
// each pixel is, as a share of the calm one. (A row of a calm sea is not one
// brightness itself: its ends are looked along more than its middle.)
float unevenness(const Picture &seen, const Picture &calm, std::uint32_t row) {
  float total = 0.0F;
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    const float off = seen.colour(across, row).r / calm.colour(across, row).r - 1.0F;
    total += off * off / static_cast<float>(Picture::side);
  }
  return std::sqrt(total);
}

// How many times a row goes from brighter than its mean to dimmer or back.
int crossings(const Picture &seen, std::uint32_t row) {
  float mean = 0.0F;
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    mean += seen.colour(across, row).r / static_cast<float>(Picture::side);
  }
  int count = 0;
  for (std::uint32_t across = 1; across < Picture::side; ++across) {
    count += (seen.colour(across, row).r > mean) != (seen.colour(across - 1, row).r > mean) ? 1 : 0;
  }
  return count;
}

} // namespace

TEST_CASE("Ripples break up what the sea mirrors, and a sea with none is flat",
          "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level: the bottom rows show the sea 10 to 15 m
  // ahead, where a pixel covers well under a metre of it. The smallest of
  // these ripples is 2 m long, so all five sizes are drawn there, or nearly.
  Sea broad = rippled;
  broad.ripple_size = 32.0F;
  const Picture calm = water.draw(broad, {}, under_a_white_sky);
  const Picture seen = water.draw_rippled(broad, {}, under_a_white_sky);
  REQUIRE(seen.all_numbers());
  for (std::uint32_t row = 52; row < Picture::side; ++row) {
    CAPTURE(row);
    CHECK(unevenness(seen, calm, row) > 0.05F);
  }
  // Steeper ripples are more uneven, and none at all is the calm sea to the
  // last bit.
  Sea steeper = broad;
  steeper.ripples = 0.3F;
  Sea gentler = broad;
  gentler.ripples = 0.05F;
  const float as_asked = unevenness(seen, calm, 60);
  CHECK(unevenness(water.draw_rippled(steeper, {}, under_a_white_sky), calm, 60) > 1.3F * as_asked);
  CHECK(unevenness(water.draw_rippled(gentler, {}, under_a_white_sky), calm, 60) < 0.7F * as_asked);
  Sea none = broad;
  none.ripples = 0.0F;
  CHECK(water.draw_rippled(none, {}, under_a_white_sky).colours == calm.colours);
  // The sea is still where it was: ripples tilt it and do not move it.
  CHECK(seen.depths == calm.depths);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A ripple is not drawn where a pixel is longer than it, however narrow the pixel is",
          "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level, the second row under the horizon shows the
  // sea about 210 m ahead. Looked along like that, the patch of sea a pixel
  // covers is long and thin: 7 m from side to side and 140 m from near to
  // far. The largest of these ripples is 250 m long, so it is 37 pixels long
  // from side to side and under two from one row to the next, which is too
  // few to draw it: drawn all the same, it comes and goes as the camera
  // moves up or down.
  Sea long_ripples = rippled;
  long_ripples.ripple_size = 250.0F;
  // What is left is a calm sea, as rough as ripples too small to see make
  // it: the square of the roughness, squared again, is the mean of the
  // slope squared.
  Sea rough = long_ripples;
  rough.roughness = std::sqrt(long_ripples.ripples);
  const Picture seen = water.draw_rippled(long_ripples, {}, under_a_white_sky);
  const Picture smooth = water.draw(rough, {}, under_a_white_sky);
  REQUIRE(seen.all_numbers());
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    CAPTURE(across);
    CHECK(seen.colour(across, 33).r == Approx(smooth.colour(across, 33).r).epsilon(0.01));
  }
  // Nearer the camera, where a pixel is a few metres long, they are drawn.
  CHECK(unevenness(seen, smooth, 60) > 0.05F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Ripples move with time, and are the same at the same time", "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  Lit later = under_a_white_sky;
  later.seconds = 2.0F;
  const Picture calm = water.draw(rippled, {}, under_a_white_sky);
  const Picture first = water.draw_rippled(rippled, {}, under_a_white_sky);
  const Picture again = water.draw_rippled(rippled, {}, under_a_white_sky);
  const Picture moved = water.draw_rippled(rippled, {}, later);
  CHECK(first.colours == again.colours);
  int changed = 0;
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    const float before = first.colour(across, 60).r;
    changed += std::abs(moved.colour(across, 60).r - before) > 0.02F * before ? 1 : 0;
  }
  CHECK(changed > 40);
  // As uneven as before, over the dozen rows nearest the camera: moved, not
  // smoothed away or grown.
  const auto near_rows = [&](const Picture &seen) {
    float total = 0.0F;
    for (std::uint32_t row = 52; row < Picture::side; ++row) {
      const float one = unevenness(seen, calm, row);
      total += one * one / 12.0F;
    }
    return std::sqrt(total);
  };
  CAPTURE(near_rows(first), near_rows(moved));
  CHECK(near_rows(moved) == Approx(near_rows(first)).epsilon(0.4));
  // A sea whose ripples do not drift stands still.
  Sea still = rippled;
  still.ripple_speed = 0.0F;
  CHECK(water.draw_rippled(still, {}, under_a_white_sky).colours ==
        water.draw_rippled(still, {}, later).colours);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Ripples drift the way they are sent", "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Straight down from 40 m with north at the top: east is to the right and
  // south is down the picture, and a pixel is 1.25 m of sea.
  const Eye down{
      .at = {0.0F, 40.0F, 0.0F}, .towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}};
  Lit later = under_a_white_sky;
  later.seconds = 1.0F;
  // How alike the later picture is to the first one moved `right` and
  // `lower` pixels: the sum, over the pixels both have, of the two's
  // brightness multiplied together, each as how much brighter or dimmer it
  // is than the calm sea there, about the mean of that over the picture.
  const Picture calm = water.draw(rippled, down, under_a_white_sky);
  const auto about_calm = [&](const Picture &picture) {
    std::vector<double> off(picture.colours.size());
    for (std::size_t pixel = 0; pixel < off.size(); ++pixel) {
      off[pixel] = static_cast<double>(picture.colours[pixel].r / calm.colours[pixel].r);
    }
    const double mean =
        std::ranges::fold_left(off, 0.0, std::plus{}) / static_cast<double>(off.size());
    for (double &one : off) {
      one -= mean;
    }
    return off;
  };
  const auto alike = [&](const Picture &first, const Picture &second, int right, int lower) {
    const std::vector<double> before = about_calm(first);
    const std::vector<double> after = about_calm(second);
    const auto at = [](int across, int down_by) {
      return static_cast<std::size_t>(down_by) * Picture::side + static_cast<std::size_t>(across);
    };
    double total = 0.0;
    const int side = static_cast<int>(Picture::side);
    for (int down_by = 8; down_by < side - 8; ++down_by) {
      for (int across = 8; across < side - 8; ++across) {
        total += before[at(across - right, down_by - lower)] * after[at(across, down_by)];
      }
    }
    return total;
  };
  // 5 m a second for a second: the largest ripple goes four pixels and the
  // smaller ones less, a little to either side.
  Sea east = rippled;
  east.ripple_size = 16.0F;
  east.ripple_towards = glm::half_pi<float>();
  east.ripple_speed = 5.0F;
  const Picture east_first = water.draw_rippled(east, down, under_a_white_sky);
  const Picture east_later = water.draw_rippled(east, down, later);
  CHECK(alike(east_first, east_later, 3, 0) > 2.0 * alike(east_first, east_later, -3, 0));
  CHECK(alike(east_first, east_later, 3, 0) > 2.0 * alike(east_first, east_later, 0, 3));
  Sea south = east;
  south.ripple_towards = glm::pi<float>();
  const Picture south_first = water.draw_rippled(south, down, under_a_white_sky);
  const Picture south_later = water.draw_rippled(south, down, later);
  CHECK(alike(south_first, south_later, 0, 3) > 2.0 * alike(south_first, south_later, 0, -3));
  CHECK(alike(south_first, south_later, 0, 3) > 2.0 * alike(south_first, south_later, 3, 0));
}

TEST_CASE("Longer ripples are fewer across the picture", "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Looking straight down from 10 m, the picture is 20 m of sea across and
  // a pixel 30 cm of it.
  const Eye down{
      .at = {0.0F, 10.0F, 0.0F}, .towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}};
  const auto turns = [&](float size) {
    Sea sea = rippled;
    sea.ripple_size = size;
    const Picture seen = water.draw_rippled(sea, down, under_a_white_sky);
    int count = 0;
    for (std::uint32_t row = 8; row < Picture::side; row += 8) {
      count += crossings(seen, row);
    }
    return count;
  };
  const int long_ones = turns(80.0F);
  const int short_ones = turns(10.0F);
  CAPTURE(long_ones, short_ones);
  CHECK(short_ones > 2 * long_ones);
}

TEST_CASE("Far off, ripples become roughness and not sparkle", "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level. Row 34 shows the sea over a hundred metres
  // ahead, where a pixel covers more sea than the longest ripple is long.
  Lit later = under_a_white_sky;
  later.seconds = 2.0F;
  const Picture calm = water.draw(rippled, {}, under_a_white_sky);
  const Picture seen = water.draw_rippled(rippled, {}, under_a_white_sky);
  const Picture moved = water.draw_rippled(rippled, {}, later);
  REQUIRE(seen.sea(32, 34));
  // Nothing is left there to move: the row is the same two seconds on, to
  // the last bit, while the sea close by has changed.
  float mirrored = 0.0F;
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    CHECK(seen.colour(across, 34) == moved.colour(across, 34));
    mirrored += seen.colour(across, 34).r / calm.colour(across, 34).r / Picture::side;
  }
  CHECK(seen.colours != moved.colours);
  // What is left is a rougher sea, which looked along mirrors less of the
  // sky than glass does: why a ruffled sea is darker than the sky it meets.
  CAPTURE(mirrored);
  CHECK(mirrored < 0.9F);
  CHECK(mirrored > 0.2F);
  // And there the sun's highlight is broader than a calm sea's of the same
  // roughness: the sun low ahead, mirrored in row 36 of a flat sea.
  const float up = tangent_of(36);
  const Lit sunny{.sun = glm::vec3{1.0F},
                  .towards_sun = glm::normalize(glm::vec3{0.0F, up, -1.0F})};
  // How broad a highlight is: how many rows as bright as its brightest
  // would hold as much light as all of it does.
  const auto breadth = [&](const Picture &picture) {
    float brightest = 0.0F;
    float all = 0.0F;
    for (std::uint32_t row = 33; row < Picture::side; ++row) {
      brightest = std::max(brightest, picture.colour(32, row).r);
      all += picture.colour(32, row).r;
    }
    REQUIRE(brightest > 0.0F);
    return std::pair{all / brightest, brightest};
  };
  Sea glossy = rippled;
  glossy.roughness = 0.15F;
  const auto [calm_rows, calm_peak] = breadth(water.draw(glossy, {}, sunny));
  const auto [rippled_rows, rippled_peak] = breadth(water.draw_rippled(glossy, {}, sunny));
  CAPTURE(calm_rows, rippled_rows, calm_peak, rippled_peak);
  CHECK(rippled_rows > calm_rows);
  CHECK(rippled_peak < calm_peak);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Seen from above, a rippled sea mirrors about as much sky as a calm one",
          "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Straight down from 40 m: tilting the surface this way and that shows a
  // little more sky here and a little less there, and comes to much the
  // same. (The exact sum says the same to within a few hundredths. The
  // lighting's short formula for it, glow_reflected, gives a smooth surface
  // seen head-on a fifth too much and a rough one about what it should
  // have, so here the rippled sea comes out the dimmer of the two.)
  const Eye down{
      .at = {0.0F, 40.0F, 0.0F}, .towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}};
  const auto mean = [](const Picture &picture) {
    double total = 0.0;
    for (const glm::vec4 pixel : picture.colours) {
      total += static_cast<double>(pixel.r);
    }
    return total / static_cast<double>(picture.colours.size());
  };
  const double calm = mean(water.draw(rippled, down, under_a_white_sky));
  const double seen = mean(water.draw_rippled(rippled, down, under_a_white_sky));
  CAPTURE(calm, seen);
  CHECK(seen > 0.7 * calm);
  CHECK(seen < 1.4 * calm);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A rippled sea is numbers everywhere it is seen from", "[gfx][sea][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const Lit sunny{.sky = glm::vec3{0.3F},
                  .sun = glm::vec3{2.0F},
                  .towards_sun = glm::normalize(glm::vec3{0.3F, 0.2F, -1.0F}),
                  .seconds = 12'345.0F};
  Sea sea{};
  sea.ripples = SeaSurface::most_ripples;
  for (const Eye &eye : {
           Eye{},
           Eye{.at = {0.0F, 0.02F, 0.0F}},
           Eye{.at = {5000.0F, 3000.0F, -7000.0F}},
           Eye{.at = {0.0F, 40.0F, 0.0F},
               .towards = {0.0F, -1.0F, 0.0F},
               .up = {0.0F, 0.0F, -1.0F}},
           // From under the water, looking up at the surface.
           Eye{.at = {0.0F, -5.0F, 0.0F}, .towards = glm::normalize(glm::vec3{0.0F, 0.6F, -1.0F})},
       }) {
    CAPTURE(eye.at.x, eye.at.y, eye.at.z);
    const Picture seen = water.draw_rippled(sea, eye, sunny);
    CHECK(seen.all_numbers());
    CHECK(std::ranges::none_of(seen.colours, [](glm::vec4 pixel) {
      return pixel.r < 0.0F || pixel.g < 0.0F || pixel.b < 0.0F;
    }));
  }
  CHECK(device->validation_message_count() == 0);
}

namespace {

namespace sim = airship::sim;

// A camera looking straight down from `height` metres over a place on the
// sea, north at the top of its picture. It sees a quarter turn each way, so
// its picture is a square of sea twice its height across, and every pixel
// covers the same.
Eye above(glm::vec2 place, float height) {
  return {
      .at = {place.x, height, place.y}, .towards = {0.0F, -1.0F, 0.0F}, .up = {0.0F, 0.0F, -1.0F}};
}

// The place on a sea at height 0 that such a camera shows in the middle of a
// pixel: east and south.
glm::vec2 shown_by(const Eye &eye, std::uint32_t across, std::uint32_t down) {
  const float half = 0.5F * Picture::side;
  return glm::vec2{eye.at.x, eye.at.z} +
         eye.at.y * glm::vec2{(static_cast<float>(across) + 0.5F) / half - 1.0F,
                              (static_cast<float>(down) + 0.5F) / half - 1.0F};
}

// The game's trains as a frame is told of them at one moment: each one's
// angle worked out by the game, in its 64-bit numbers, for the place
// `around`.
std::vector<SeaWave> as_drawn(std::span<const sim::Wave> waves, glm::vec2 around, double seconds) {
  std::vector<SeaWave> drawn;
  for (const sim::Wave &wave : waves) {
    drawn.push_back({.towards = wave.towards,
                     .length = wave.length,
                     .rise = wave.rise,
                     .angle = static_cast<float>(sim::place_in_cycle(wave, around, seconds))});
  }
  return drawn;
}

// Water that is matt and white: lit by the sun alone it is as bright as the
// share of the sun's light that falls on it, which is what the way it faces
// decides.
constexpr Sea chalk{.colour = glm::vec3{1.0F}, .roughness = 1.0F};
// The same, as a flat sheet its waves only tilt: for what is true of the way
// the sea is lit wherever its surface is.
constexpr Sea flat_chalk{.colour = glm::vec3{1.0F}, .roughness = 1.0F, .moved_by_waves = false};

// Three trains crossing each other, none shorter than 6 m: seen from 10 m
// straight above, where a pixel covers a third of a metre, all are drawn
// nearly in full (the shortest at 95 parts in 100, the longest at 99).
// Together about half as steep as a sea can be.
constexpr std::array<sim::Wave, 3> crossing{
    sim::Wave{.towards = {1.0F, 0.2F}, .length = 12.0F, .rise = 0.4F, .phase = 0.3F},
    sim::Wave{.towards = {0.5F, -1.0F}, .length = 8.0F, .rise = 0.2F, .phase = 2.0F},
    sim::Wave{.towards = {-0.3F, 1.0F}, .length = 6.0F, .rise = 0.12F, .phase = 4.0F},
};

} // namespace

TEST_CASE("The sea is lit as the game's own waves face, pixel by pixel", "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // Far from the middle of the world and long after the start, where the
  // shader's own numbers could not hold a wave's place in its cycle.
  const glm::vec2 over{52'000.0F, -31'000.0F};
  const double seconds = 90'000.0;
  const Eye eye = above(over, 10.0F);
  const std::vector<SeaWave> drawn = as_drawn(crossing, over, seconds);
  // The sun half way up in the east and a little south: a face that leans
  // towards it catches more of it than a level one, and one that leans away
  // less.
  const glm::vec3 towards_sun = glm::normalize(glm::vec3{1.0F, 1.0F, 0.3F});
  const Lit calm_light{.sun = glm::vec3{1.0F}, .towards_sun = towards_sun};
  Lit light = calm_light;
  light.waves = drawn;
  light.waves_around = over;
  const Picture calm = water.draw(flat_chalk, eye, calm_light);
  const Picture seen = water.draw(flat_chalk, eye, light);
  REQUIRE(seen.all_numbers());
  float most = 0.0F;
  float least = 10.0F;
  for (std::uint32_t down = 2; down < Picture::side; down += 3) {
    for (std::uint32_t across = 2; across < Picture::side; across += 3) {
      // This surface is not moved, only tilted, so a pixel shows the bit of
      // water that rests at its place. The game is asked about the place
      // that bit has been carried to, which is where it would say the same
      // bit is.
      const glm::vec2 rest = shown_by(eye, across, down);
      const glm::vec3 moved = sim::carried(crossing, rest, seconds);
      const sim::Water there = sim::water_at(crossing, rest + glm::vec2{moved.x, moved.z}, seconds);
      const float expected = glm::dot(there.normal, towards_sun) / towards_sun.y;
      const float found = seen.colour(across, down).r / calm.colour(across, down).r;
      CAPTURE(across, down, expected, found);
      // The matt light is nearly all there is; the margin is for the little
      // that bounces off the top of the water, and for the little of each
      // train that a pixel a third of a metre across leaves out.
      CHECK(found == Approx(expected).margin(0.03));
      most = std::max(most, found);
      least = std::min(least, found);
    }
  }
  // And that is a real difference from a calm sea, both ways.
  CAPTURE(most, least);
  CHECK(most > 1.2F);
  CHECK(least < 0.8F);
  // Tilted, and not moved.
  CHECK(seen.depths == calm.depths);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The waves are the same wherever their angles are worked out for", "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const glm::vec2 over{300.0F, 120.0F};
  const double seconds = 47.0;
  const Eye eye = above(over, 10.0F);
  const glm::vec3 towards_sun = glm::normalize(glm::vec3{1.0F, 1.0F, 0.3F});
  const auto drawn_around = [&](glm::vec2 around) {
    const std::vector<SeaWave> drawn = as_drawn(crossing, around, seconds);
    return water.draw(chalk, eye,
                      {.sun = glm::vec3{1.0F},
                       .towards_sun = towards_sun,
                       .waves = drawn,
                       .waves_around = around});
  };
  const Picture under = drawn_around(over);
  const Picture aside = drawn_around(over + glm::vec2{-35.0F, 60.0F});
  for (std::size_t pixel = 0; pixel < Water::pixels; pixel += 7) {
    CAPTURE(pixel);
    CHECK(aside.colours[pixel].r == Approx(under.colours[pixel].r).epsilon(0.002));
  }
  // A moment later the waves have moved on.
  const std::vector<SeaWave> later = as_drawn(crossing, over, seconds + 0.5);
  const Picture after = water.draw(
      chalk, eye,
      {.sun = glm::vec3{1.0F}, .towards_sun = towards_sun, .waves = later, .waves_around = over});
  std::size_t changed = 0;
  for (std::size_t pixel = 0; pixel < Water::pixels; ++pixel) {
    changed +=
        std::abs(after.colours[pixel].r - under.colours[pixel].r) > 0.02F * under.colours[pixel].r
            ? 1U
            : 0U;
  }
  CHECK(changed > Water::pixels / 2);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A wave is not drawn where a pixel is longer than it, and the sea is rougher for it",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level, the second row under the horizon shows the
  // sea about 210 m ahead, where a pixel covers 140 m of it from near to
  // far. A train 30 m long coming towards the camera has several crests in
  // that: none can be drawn.
  const sim::Wave train{.towards = {0.0F, 1.0F}, .length = 30.0F, .rise = 1.2F};
  const auto steep = static_cast<float>(sim::steepness_of(train));
  const std::vector<SeaWave> now = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 0.0);
  const std::vector<SeaWave> later = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 1.5);
  Lit light = under_a_white_sky;
  light.waves = now;
  const Picture seen = water.draw(black, {}, light);
  light.waves = later;
  const Picture moved = water.draw(black, {}, light);
  // What is left is a calm sea as rough as waves too small to see make it:
  // the square of the roughness, squared again, is the mean of the slope
  // squared, and the mean of the square of a wave's slope is half the
  // square of its steepness.
  Sea rough = black;
  rough.roughness = std::sqrt(std::sqrt(0.5F * steep * steep));
  const Picture smooth = water.draw(rough, {}, under_a_white_sky);
  REQUIRE(seen.all_numbers());
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    CAPTURE(across);
    CHECK(seen.colour(across, 33).r == Approx(smooth.colour(across, 33).r).epsilon(0.01));
    // Nothing is left there to move.
    CHECK(seen.colour(across, 33) == moved.colour(across, 33));
  }
  // Nearer the camera, where a pixel is under a metre long, it is drawn, and
  // it moves.
  CHECK(unevenness(seen, smooth, 60) > 0.05F);
  CHECK(seen.colours != moved.colours);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Far off, a train running across the view is drawn where one coming at the camera is not",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level, the second row under the horizon shows the
  // sea about 210 m ahead, and each pixel of it stands for a patch of sea 7 m
  // from side to side and 140 m from near to far: a sliver pointing away
  // from the camera. In the middle of the row it points north. A train 60 m
  // long that runs east has nine of those slivers side by side in each wave,
  // and one that runs south has two waves in a sliver's length.
  //
  // Matt white water under a sun half way up in the east: a face that leans
  // east is brighter than a level one, from wherever it is seen. Both trains
  // are a quarter of the way through their cycle under the camera, which is
  // where a wave is steepest, and for the one running east the face there
  // leans east.
  const Lit sunny{.sun = glm::vec3{1.0F},
                  .towards_sun = glm::normalize(glm::vec3{1.0F, 1.0F, 0.0F})};
  const Picture calm = water.draw(flat_chalk, {}, sunny);
  const auto drawn_with = [&](glm::vec2 towards) {
    const sim::Wave train{
        .towards = towards, .length = 60.0F, .rise = 2.5F, .phase = glm::half_pi<float>()};
    const std::vector<SeaWave> now = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 0.0);
    Lit light = sunny;
    light.waves = now;
    return water.draw(flat_chalk, {}, light);
  };
  const auto brighter_by = [&](const Picture &seen, std::uint32_t across, std::uint32_t down) {
    return seen.colour(across, down).r / calm.colour(across, down).r - 1.0F;
  };
  // Running east it goes through under a quarter of a turn from one pixel to
  // the next, and is drawn at about three quarters of its size. Its
  // steepness is a quarter, so the face leans about a fifth, and is about
  // that much brighter.
  const Picture across = drawn_with({1.0F, 0.0F});
  REQUIRE(across.all_numbers());
  for (const std::uint32_t pixel : {31U, 32U}) {
    CAPTURE(pixel, brighter_by(across, pixel, 33));
    CHECK(brighter_by(across, pixel, 33) > 0.12F);
    CHECK(brighter_by(across, pixel, 33) < 0.27F);
  }
  // Running south it goes through two whole turns from one row to the next,
  // and none of it is drawn. Matt water cannot be made rougher, so the row is
  // the calm sea's.
  const Picture towards = drawn_with({0.0F, 1.0F});
  for (std::uint32_t pixel = 0; pixel < Picture::side; ++pixel) {
    CAPTURE(pixel);
    CHECK(std::abs(brighter_by(towards, pixel, 33)) < 0.005F);
  }
  CHECK(device->validation_message_count() == 0);
}

// Where a camera's pixel shows the sea, by the depth drawn there: east, up
// and south, in metres.
glm::vec3 place_drawn(const Picture &seen, const Eye &eye, std::uint32_t across,
                      std::uint32_t down) {
  const float half = 0.5F * Picture::side;
  const glm::vec4 on_screen{(static_cast<float>(across) + 0.5F) / half - 1.0F,
                            (static_cast<float>(down) + 0.5F) / half - 1.0F,
                            seen.depth(across, down), 1.0F};
  const glm::vec4 place = glm::inverse(eye.matrix()) * on_screen;
  return glm::vec3{place} / place.w;
}

// Three long trains crossing each other, over 3 m from the lowest trough to
// the highest crest. None is shorter than 18 m: seen from 10 m straight
// above, where a pixel covers a third of a metre and the fan's corners are
// as close, all of them move the surface in full.
constexpr std::array<sim::Wave, 3> swell{
    sim::Wave{.towards = {1.0F, 0.2F}, .length = 40.0F, .rise = 1.0F, .phase = 0.3F},
    sim::Wave{.towards = {0.5F, -1.0F}, .length = 26.0F, .rise = 0.5F, .phase = 2.0F},
    sim::Wave{.towards = {-0.3F, 1.0F}, .length = 18.0F, .rise = 0.3F, .phase = 4.0F},
};

TEST_CASE("The fan's triangles cover the sea once, all the same way up", "[gfx][sea][waves]") {
  const std::vector<std::uint32_t> fan = SeaSurface::fan();
  const std::size_t spokes = SeaSurface::spokes;
  const std::size_t rings = SeaSurface::rings;
  // One triangle a spoke at the middle, and two for every patch further out.
  REQUIRE(fan.size() == 3 * spokes * (2 * rings - 1));

  // Where the shader puts a corner, but with the rings one apart so that the
  // sums are easy: `ring` out, and `spoke` round from east towards south.
  const auto place = [&](std::uint32_t corner) {
    // Rings are whole: the division is meant to drop the spoke.
    const std::size_t ring = corner / spokes;
    const auto out = static_cast<double>(ring);
    const double round =
        2.0 * std::numbers::pi * static_cast<double>(corner % spokes) / static_cast<double>(spokes);
    return glm::dvec2{out * std::cos(round), out * std::sin(round)};
  };
  double covered = 0.0;
  std::vector<bool> used((rings + 1) * spokes, false);
  for (std::size_t first = 0; first < fan.size(); first += 3) {
    CAPTURE(first);
    REQUIRE(std::max({fan[first], fan[first + 1], fan[first + 2]}) < used.size());
    used[fan[first]] = used[fan[first + 1]] = used[fan[first + 2]] = true;
    const glm::dvec2 a = place(fan[first]);
    const glm::dvec2 b = place(fan[first + 1]) - a;
    const glm::dvec2 c = place(fan[first + 2]) - a;
    // Twice the triangle's area, with a sign for which way round its
    // corners go: every one goes the same way, which is what lets the
    // fragment shader tell the top of the water from the underside.
    const double twice = b.x * c.y - b.y * c.x;
    REQUIRE(twice < -1e-9);
    covered -= 0.5 * twice;
  }
  // Going all the same way round, triangles that add up to the whole fan's
  // area neither overlap nor leave a gap. The fan is a shape with as many
  // straight sides as it has spokes.
  const double side = 2.0 * std::numbers::pi / static_cast<double>(spokes);
  const double whole = 0.5 * static_cast<double>(spokes * rings * rings) * std::sin(side);
  CHECK(covered == Catch::Approx(whole).epsilon(1e-9));
  // Every corner from the first ring out is in some triangle. (The middle is
  // one place with a number for every spoke.)
  CHECK(std::ranges::all_of(used, [](bool one) { return one; }));
}

TEST_CASE("Moved by its waves, the sea is drawn where the game says the water is",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const double seconds = 90'000.0;
  const glm::vec3 towards_sun = glm::normalize(glm::vec3{1.0F, 1.0F, 0.3F});
  const Lit calm_light{.sun = glm::vec3{1.0F}, .towards_sun = towards_sun};
  // Three cameras looking straight down: one far from the middle of the
  // world, one a little way from it and a little higher, which puts every
  // corner of the fan somewhere else on the same water, and one near the
  // middle. The sea is told the picture has as many rows as a game's would,
  // 1440, and not this one's 64: with pixels a third of a metre across it
  // would, rightly, move the shortest of these trains a little less than in
  // full.
  struct From {
    glm::vec2 over;
    float height;
  };
  for (const From from : {From{.over = {52'000.0F, -31'000.0F}, .height = 10.0F},
                          From{.over = {52'000.37F, -31'000.21F}, .height = 10.7F},
                          From{.over = {3.0F, -2.0F}, .height = 12.0F}}) {
    CAPTURE(from.over.x, from.over.y, from.height);
    const Eye eye = above(from.over, from.height);
    const std::vector<SeaWave> drawn = as_drawn(swell, from.over, seconds);
    Lit light = calm_light;
    light.waves = drawn;
    light.waves_around = from.over;
    light.rows_told = 1440;
    const Picture calm = water.draw(chalk, eye, calm_light);
    const Picture seen = water.draw(chalk, eye, light);
    REQUIRE(seen.all_numbers());
    REQUIRE(seen.rows_are(true, 0, Picture::side));
    float highest = -10.0F;
    float lowest = 10.0F;
    for (std::uint32_t down = 1; down < Picture::side; down += 3) {
      for (std::uint32_t across = 1; across < Picture::side; across += 3) {
        const glm::vec3 place = place_drawn(seen, eye, across, down);
        const sim::Water there = sim::water_at(swell, {place.x, place.z}, seconds);
        CAPTURE(across, down, place.y, there.height);
        // The game's own answer for the water over that spot, to 1 cm.
        CHECK(std::abs(place.y - there.height) < 0.01F);
        // And lit as the game says it faces there.
        const float expected = glm::dot(there.normal, towards_sun) / towards_sun.y;
        const float found = seen.colour(across, down).r / calm.colour(across, down).r;
        CHECK(found == Approx(expected).margin(0.03));
        highest = std::max(highest, place.y);
        lowest = std::min(lowest, place.y);
      }
    }
    // Which is water that has really gone up and down.
    CAPTURE(highest, lowest);
    CHECK(highest > 0.8F);
    CHECK(lowest < -0.8F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Far off, a sea moved by its waves is the flat sea", "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level and north, at three trains coming more or
  // less towards the camera or going away from it. The first two rows under
  // the horizon show the sea 640 m and 210 m ahead, and each pixel there
  // covers several whole waves from near to far: none is drawn on it, and
  // none moves it. (A train running across the view would still be drawn
  // and moved there, where its crests lie along the pixels' length: the
  // test before last.)
  constexpr std::array<sim::Wave, 3> oncoming{
      sim::Wave{.towards = {0.2F, 1.0F}, .length = 40.0F, .rise = 1.0F, .phase = 0.3F},
      sim::Wave{.towards = {-0.3F, 1.0F}, .length = 26.0F, .rise = 0.5F, .phase = 2.0F},
      sim::Wave{.towards = {0.1F, -1.0F}, .length = 18.0F, .rise = 0.3F, .phase = 4.0F},
  };
  const std::vector<SeaWave> drawn = as_drawn(oncoming, {0.0F, 0.0F}, 0.0);
  Lit light = under_a_white_sky;
  light.waves = drawn;
  const Picture seen = water.draw(chalk, {}, light);
  REQUIRE(seen.all_numbers());
  // The horizon is where it was.
  CHECK(seen.rows_are(false, 0, 32));
  CHECK(seen.rows_are(true, 32, Picture::side));
  // The depths there lead back to the sea's level, to a ten-thousandth of
  // how far off the place is: 6 cm at 640 m, where these waves moved in full
  // would stand most of 2 m over it. (Not to the last bit, as a flat sea's
  // do: a triangle's corners are put on the screen to the nearest 256th of a
  // pixel, and half a pixel under the horizon that is a little of the depth.)
  for (const std::uint32_t row : {32U, 33U}) {
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      const glm::vec3 place = place_drawn(seen, {}, across, row);
      CAPTURE(row, across, place.y);
      CHECK(std::abs(place.y) < 1e-4F * glm::distance(place, Eye{}.at));
    }
  }
  // Under the camera it is not: the nearest row shows water 10 m ahead, and
  // somewhere along it the surface is a good way off its level.
  float furthest = 0.0F;
  for (std::uint32_t across = 0; across < Picture::side; ++across) {
    furthest = std::max(furthest, std::abs(place_drawn(seen, {}, across, 63).y));
  }
  CHECK(furthest > 0.3F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A wave too short for the fan's corners to show does not move the sea",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 100 m straight above, a train 6 m long. The fan's corners are a
  // thirtieth as far apart as they are far out: 0.7 m at 20 m from the middle,
  // where the train is eight corners long and moves the surface, and over
  // 2 m at 70 m, where it is under three and does not. The sea is told the
  // picture is very fine, so that the pixels are not what stops it.
  const sim::Wave train{.towards = {0.0F, 1.0F}, .length = 6.0F, .rise = 0.3F};
  const std::vector<SeaWave> drawn = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 0.0);
  const Eye eye = above({0.0F, 0.0F}, 100.0F);
  Lit light = under_a_white_sky;
  light.waves = drawn;
  light.rows_told = 8192;
  const Picture seen = water.draw(chalk, eye, light);
  REQUIRE(seen.rows_are(true, 0, Picture::side));
  float moved_near = 0.0F;
  float moved_far = 0.0F;
  for (std::uint32_t down = 0; down < Picture::side; ++down) {
    for (std::uint32_t across = 0; across < Picture::side; ++across) {
      const glm::vec3 place = place_drawn(seen, eye, across, down);
      const float out = glm::length(glm::vec2{place.x, place.z});
      if (out > 10.0F && out < 25.0F) {
        moved_near = std::max(moved_near, std::abs(place.y));
      } else if (out > 75.0F) {
        moved_far = std::max(moved_far, std::abs(place.y));
      }
    }
  }
  CAPTURE(moved_near, moved_far);
  CHECK(moved_near > 0.2F);
  CHECK(moved_far < 0.01F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A crest higher than the camera is still seen from on top", "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // One train 16 m long going south, a crest along the line z = 0 and a
  // trough 8 m south of it. The camera is over the trough, 20 cm under the
  // sea's own level and half a metre over the water there, looking north at
  // the crest, which stands nearly a metre over the level. Matt white water
  // under a sun straight overhead: the top of the water is bright and its
  // underside is not lit at all.
  const sim::Wave train{.towards = {0.0F, 1.0F}, .length = 16.0F, .rise = 0.8F};
  const std::vector<SeaWave> drawn = as_drawn(std::span{&train, 1}, {0.0F, 8.0F}, 0.0);
  const Eye eye{.at = {0.0F, -0.2F, 8.0F}};
  Lit light{.sun = glm::vec3{1.0F}};
  const float top = water.draw(chalk, {}, light).colour(32, 60).r;
  light.waves = drawn;
  light.waves_around = {0.0F, 8.0F};
  light.rows_told = 8192;
  const Picture seen = water.draw(chalk, eye, light);
  REQUIRE(seen.all_numbers());
  // Water is seen above the middle of the picture, which is level with the
  // eye: that is the crest, higher than the camera.
  int over_the_eye = 0;
  for (std::uint32_t row = 20; row < 32; ++row) {
    if (!seen.sea(32, row)) {
      continue;
    }
    ++over_the_eye;
    CAPTURE(row, seen.colour(32, row).r, top);
    CHECK(place_drawn(seen, eye, 32, row).y > eye.at.y);
    CHECK(seen.colour(32, row).r > 0.5F * top);
  }
  CHECK(over_the_eye >= 2);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A steep wave is lit as the water a pixel shows faces, not the water that rests there",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // One train two thirds as steep as a wave can be: it carries the water a
  // metre and a half to and fro, a quarter of the way from a crest to a
  // trough. What a pixel shows is water that rests somewhere else, and it is
  // lit as that water faces.
  constexpr std::array steep{
      sim::Wave{.towards = {1.0F, 0.4F}, .length = 20.0F, .rise = 1.5F, .phase = 1.0F}};
  const glm::vec2 over{-700.0F, 300.0F};
  const double seconds = 40.0;
  const glm::vec3 towards_sun = glm::normalize(glm::vec3{1.0F, 1.0F, 0.3F});
  const Lit calm_light{.sun = glm::vec3{1.0F}, .towards_sun = towards_sun};
  const Eye eye = above(over, 10.0F);
  const std::vector<SeaWave> drawn = as_drawn(steep, over, seconds);
  Lit light = calm_light;
  light.waves = drawn;
  light.waves_around = over;
  light.rows_told = 1440;
  const Picture calm = water.draw(chalk, eye, calm_light);
  const Picture seen = water.draw(chalk, eye, light);
  REQUIRE(seen.all_numbers());
  float most = 0.0F;
  float least = 10.0F;
  for (std::uint32_t down = 1; down < Picture::side; down += 3) {
    for (std::uint32_t across = 1; across < Picture::side; across += 3) {
      const glm::vec3 place = place_drawn(seen, eye, across, down);
      const sim::Water there = sim::water_at(steep, {place.x, place.z}, seconds);
      CAPTURE(across, down, place.y, there.height);
      CHECK(std::abs(place.y - there.height) < 0.02F);
      // A face turned from the sun is not lit at all.
      const float expected = std::max(glm::dot(there.normal, towards_sun) / towards_sun.y, 0.0F);
      const float found = seen.colour(across, down).r / calm.colour(across, down).r;
      CHECK(found == Approx(expected).margin(0.06));
      most = std::max(most, found);
      least = std::min(least, found);
    }
  }
  CAPTURE(most, least);
  CHECK(most > 1.3F);
  CHECK(least < 0.5F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A crest far ahead of a camera down among the waves still stands up",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // One train 200 m long going south, with a crest along the line z = 0 and
  // a trough 100 m south of it. The camera is over the trough, 5 cm above
  // the sea's own level and nearly 4 m over the water there, looking north
  // at the crest 100 m off, which stands 4 m over it. Reckoned as 5 cm over
  // a flat sea, a pixel that looks 100 m ahead would cover hundreds of
  // metres of water and no wave would be moved there. A camera lower than
  // the crests looks at their faces, and is reckoned as high as they are.
  const sim::Wave train{.towards = {0.0F, 1.0F}, .length = 200.0F, .rise = 4.0F};
  const glm::vec2 over{0.0F, 100.0F};
  const std::vector<SeaWave> drawn = as_drawn(std::span{&train, 1}, over, 0.0);
  const Eye eye{.at = {0.0F, 0.05F, 100.0F}, .narrowed = 4.0F};
  Lit light{.sun = glm::vec3{1.0F}};
  light.waves = drawn;
  light.waves_around = over;
  light.rows_told = 1440;
  const Picture seen = water.draw(chalk, eye, light);
  REQUIRE(seen.all_numbers());
  float highest = -10.0F;
  for (std::uint32_t row = 16; row < 32; ++row) {
    if (!seen.sea(32, row)) {
      continue;
    }
    const glm::vec3 place = place_drawn(seen, eye, 32, row);
    const sim::Water there = sim::water_at(std::span{&train, 1}, {place.x, place.z}, 0.0);
    CAPTURE(row, place.y, place.z, there.height);
    CHECK(std::abs(place.y - there.height) < 0.1F);
    highest = std::max(highest, place.y);
  }
  // The crest's top is 4 m over the level, and a quarter of a metre more
  // for how the water bunches up there.
  CHECK(highest > 3.5F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Beyond the fan's last ring the sea is at its own level, however long the waves",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // A swell 4 km long and 30 m high going east, with a crest along the line
  // the camera looks up: north, from 60 m over the sea's level. From there
  // the fan's last ring is 35 km out, where its corners are over a kilometre
  // apart, and this swell is long enough for them to show. Past that ring
  // the sea is the flat one, so the rings before it must come down to meet
  // it at its own level.
  const sim::Wave train{.towards = {1.0F, 0.0F}, .length = 4000.0F, .rise = 30.0F};
  const std::vector<SeaWave> drawn = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 0.0);
  Lit light{.sun = glm::vec3{1.0F}};
  light.waves = drawn;
  // Through a telescope, or all of this would be a tenth of one pixel: the
  // ten rows under the horizon look down on the sea from 45 km off to
  // hundreds.
  const Eye far_off{.at = {0.0F, 60.0F, 0.0F}, .narrowed = 200.0F};
  const Picture beyond = water.draw(chalk, far_off, light);
  REQUIRE(beyond.all_numbers());
  REQUIRE(beyond.rows_are(true, 32, Picture::side));
  for (std::uint32_t row = 32; row < 42; ++row) {
    for (const std::uint32_t across : {4U, 32U, 59U}) {
      const glm::vec3 place = place_drawn(beyond, far_off, across, row);
      CAPTURE(row, across, place.y, place.z);
      CHECK(-place.z > 35'000.0F);
      CHECK(std::abs(place.y) < 1.0F);
    }
  }
  // Nearer, the same crest is where the swell has lifted it.
  const Eye nearer{.at = {0.0F, 60.0F, 0.0F}, .narrowed = 4.0F};
  const Picture near_by = water.draw(chalk, nearer, light);
  const glm::vec3 lifted = place_drawn(near_by, nearer, 32, 63);
  CAPTURE(lifted.y, lifted.z);
  CHECK(lifted.y > 25.0F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Moved by next to nothing, the sea is the flat sea whichever way the camera faces",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // A train that moves the surface by a hundredth of a millimetre: the fan
  // of triangles is drawn, and what it shows should be what the four
  // triangles of a sea with no waves show, from the same cameras that test
  // those.
  const std::array faint{SeaWave{.length = 500.0F, .rise = 1e-5F}};
  Lit light = under_a_white_sky;
  light.waves = faint;
  for (const float turned : headings) {
    for (const float down_by : {-60.0F, 0.0F, 2.0F, 4.0F, 30.0F, 89.0F}) {
      CAPTURE(turned, down_by);
      const Eye eye = facing(turned, down_by);
      const Picture flat = water.draw({}, eye, under_a_white_sky);
      const Picture seen = water.draw({}, eye, light);
      int differing = 0;
      for (std::size_t pixel = 0; pixel < Water::pixels; ++pixel) {
        if ((seen.colours[pixel].a == 1.0F) != (flat.colours[pixel].a == 1.0F) ||
            std::abs(seen.colours[pixel].r - flat.colours[pixel].r) > 2e-3F) {
          ++differing;
        }
      }
      CHECK(differing == 0);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Waves and ripples together tilt the sea by both", "[gfx][sea][waves][ripples]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // From 10 m up, looking level, the bottom rows show the sea 10 to 15 m
  // ahead, where a pixel covers well under a metre of it: a train 30 m long
  // and these ripples are both drawn there.
  Sea broad = rippled;
  broad.ripple_size = 32.0F;
  const sim::Wave train{.towards = {0.3F, 1.0F}, .length = 30.0F, .rise = 1.2F};
  const std::vector<SeaWave> trains = as_drawn(std::span{&train, 1}, {0.0F, 0.0F}, 0.0);
  Lit with_trains = under_a_white_sky;
  with_trains.waves = trains;
  const Picture ripples_alone = water.draw_rippled(broad, {}, under_a_white_sky);
  const Picture waves_alone = water.draw(broad, {}, with_trains);
  const Picture both = water.draw_rippled(broad, {}, with_trains);
  REQUIRE(both.all_numbers());
  // Neither is thrown away for the other: the sea with both is not the
  // sea with the ripples alone, nor the sea with the waves alone. (It is
  // about 0.15 from the first and 0.45 from the second.)
  for (std::uint32_t row = 52; row < Picture::side; ++row) {
    CAPTURE(row);
    CHECK(unevenness(both, ripples_alone, row) > 0.05F);
    CHECK(unevenness(both, waves_alone, row) > 0.05F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sea sent no waves, or only trains that are none, is the sea without them",
          "[gfx][sea][waves]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // No length, no way, and no rise: none of them is sent, so the shader has
  // nothing to work through.
  const std::array none{SeaWave{.length = 0.0F}, SeaWave{.towards = {0.0F, 0.0F}},
                        SeaWave{.rise = 0.0F}};
  Lit light = under_a_white_sky;
  const Picture plain = water.draw_rippled(rippled, {}, light);
  light.waves = none;
  CHECK(water.draw_rippled(rippled, {}, light).colours == plain.colours);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Over shallow ground the sea shows the sand, and foam lies at its edge",
          "[gfx][sea][shore]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  // A beach 40 m square round the middle of the world, going down to the
  // east: level with the sea at its west edge and 5 m under it at its east.
  SeaBedSource source;
  SeaBedSource::Patch &beach = source.patches.emplace_back();
  beach.side = 21;
  beach.spacing = 2.0F;
  for (std::uint32_t row = 0; row < beach.side; ++row) {
    for (std::uint32_t column = 0; column < beach.side; ++column) {
      beach.heights.push_back(-0.25F * static_cast<float>(column));
    }
  }
  const SeaBed bed{*device, source};
  const Lit plain{.sky = glm::vec3{1.0F}};
  const Lit over_ground{.sky = glm::vec3{1.0F}, .bed = &bed};
  const Sea foaming{.roughness = 0.0F};
  const Sea without_foam{.roughness = 0.0F, .foam = 0.0F};
  // Straight down from 10 m, at the middle pixel: within a few centimetres
  // of the place under the camera.
  const auto seen = [&](const Sea &sea, float east, const Lit &lit) {
    return glm::vec3{water.draw(sea, above({east, 0.0F}, 10.0F), lit).colour(32, 32)};
  };

  // Off the beach the sea is as it is with no ground at all.
  const glm::vec3 deep = seen(foaming, 100.0F, plain);
  CHECK(seen(foaming, 100.0F, over_ground) == deep);

  // 12 m east of the middle the water is 4 m deep: too deep for foam, and
  // the sand adds green and a little red to the water's own colour.
  const glm::vec3 shallow = seen(foaming, 12.0F, over_ground);
  CHECK(shallow == seen(without_foam, 12.0F, over_ground));
  CHECK(shallow.g > deep.g + 0.05F);
  CHECK(shallow.r > deep.r);
  // Shallower, more of the sand: 1 m deep, still without foam.
  const glm::vec3 shallower = seen(without_foam, -12.0F, over_ground);
  CHECK(shallower.g > shallow.g);
  CHECK(shallower.r > shallow.r + 0.05F);

  // A hand's breadth from the water's edge, 2 cm deep, it is foam: far
  // paler than the wet sand the same place shows without.
  const glm::vec3 edge = seen(foaming, -19.84F, over_ground);
  const glm::vec3 no_edge = seen(without_foam, -19.84F, over_ground);
  CHECK(edge.b > no_edge.b + 0.3F);
  CHECK(edge.r > 0.6F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Where something has just fallen in the sea is froth, with a ring going outwards",
          "[gfx][sea][splash]") {
  const auto device = open_device({.validation = Validation::Required});
  Water water{*device};
  const Sea sea{.roughness = 0.0F};
  // Straight down from 10 m, at the middle pixel.
  const auto seen = [&](float east, const Lit &lit) {
    return glm::vec3{water.draw(sea, above({east, 0.0F}, 10.0F), lit).colour(32, 32)};
  };
  const Lit calm{.sky = glm::vec3{1.0F}};
  const glm::vec3 plain = seen(0.0F, calm);

  // Half a second after a splash 2 m across, where it was is froth: far
  // paler than the sea.
  const std::array young{SeaSplash{.at = {0.0F, 0.0F}, .age = 0.5F, .size = 2.0F}};
  const Lit just_after{.sky = glm::vec3{1.0F}, .splashes = young};
  const glm::vec3 froth = seen(0.0F, just_after);
  CHECK(froth.b > plain.b + 0.3F);
  CHECK(froth.r > 0.6F);
  // And 30 m away the sea is as it was.
  CHECK(seen(30.0F, just_after) == plain);

  // A second later the ring is 0.6 * 2 + 2.4 * 1.5 = 4.8 m out: foam there,
  // and none 3 m beyond it, where it has yet to come.
  const std::array older{SeaSplash{.at = {0.0F, 0.0F}, .age = 1.5F, .size = 2.0F}};
  const Lit a_second_on{.sky = glm::vec3{1.0F}, .splashes = older};
  CHECK(seen(4.8F, a_second_on).b > plain.b + 0.1F);
  CHECK(seen(7.8F, a_second_on) == plain);

  // Behind the ring the surface is tilted by the ripples: under a low sun
  // it is not lit as the flat sea is. (A crest and a half back, where the
  // slope is steepest and there is no foam.)
  const glm::vec3 towards_sun = glm::normalize(glm::vec3{1.0F, 0.5F, 0.0F});
  const Sea dull{.roughness = 0.4F, .ripples = 0.0F};
  const auto under_sun = [&](std::span<const SeaSplash> splashes) {
    const Lit lit{.sun = glm::vec3{4.0F}, .towards_sun = towards_sun, .splashes = splashes};
    return glm::vec3{
        water.draw(dull, above({4.8F - 1.25F * 1.6F, 0.0F}, 10.0F), lit).colour(32, 32)};
  };
  CHECK(glm::distance(under_sun(older), under_sun({})) > 0.002F);

  // One that is over is not drawn.
  const std::array gone{SeaSplash{.at = {0.0F, 0.0F}, .age = sea_splash_lasts, .size = 2.0F}};
  const Lit long_after{.sky = glm::vec3{1.0F}, .splashes = gone};
  CHECK(seen(0.0F, long_after) == plain);
  CHECK(device->validation_message_count() == 0);
}
