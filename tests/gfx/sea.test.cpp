#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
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

  [[nodiscard]] glm::mat4 matrix() const {
    glm::mat4 lens{0.0F};
    lens[0][0] = 1.0F;
    // Vulkan's screen has y pointing down.
    lens[1][1] = -1.0F;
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
  // The depth every pixel starts with: nothing drawn, unless a test says
  // something is there already.
  float behind = 0.0F;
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
        no_air{gpu}, surface{gpu,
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

  [[nodiscard]] Picture draw(const Sea &sea, const Eye &eye, const Lit &lit = {}) {
    const SkyLight sky{*device, Surroundings::even(lit.sky)};
    FrameUniforms uniforms{*device, *frame_layout, sky, shadows.source(),
                           (lit.air != nullptr ? *lit.air : no_air).source()};
    FrameConstants constants =
        FrameConstants::from({.view_projection = eye.matrix(), .eye = eye.at, .lights = lit.lights},
                             {.towards = lit.towards_sun, .colour = lit.sun}, sky.numbers());
    constants.air_in_front.x = lit.air_reach;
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
      surface.draw(commands, uniforms, sea);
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
  // Air that lets half through and adds a colour of its own, in a table
  // whose first slice ends 1 away: all of the sea is beyond that.
  const std::array haze{glm::vec4{0.25F, 0.5F, 0.75F, 0.5F}};
  const PlainAir air{*device, haze};
  const Picture hazy =
      water.draw(sea, {}, {.sky = glm::vec3{1.0F}, .air = &air, .air_reach = 1024.0F});
  // Near the camera, in the middle, and in the row at the horizon, where
  // the sea is further off than the table reaches.
  for (const std::uint32_t down : {32U, 45U, 63U}) {
    CAPTURE(down);
    const glm::vec3 expected = 0.5F * glm::vec3{plain.colour(40, down)} + glm::vec3{haze[0]};
    const glm::vec3 seen{hazy.colour(40, down)};
    CHECK(glm::all(glm::lessThan(glm::abs(seen - expected), glm::vec3{1e-3F})));
  }
  CHECK(hazy.all_numbers());
  CHECK(device->validation_message_count() == 0);
}
