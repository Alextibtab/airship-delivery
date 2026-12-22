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

const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};

// The pictures drawn: small, and twice as wide as high, so that across and
// down cannot be confused.
constexpr vk::Extent2D extent{.width = 16, .height = 8};

// A camera at `eye` that looks along -z with y up, and sees as far to each
// side as it does ahead: a place (x, y, z) lands at (x - eye.x) / ahead
// across the screen and (eye.y - y) / ahead down it, each from -1 to 1,
// where ahead is eye.z - z. Its depth is near / ahead. Written out by hand,
// so that what a test expects is worked out from these sums and not by the
// code that draws.
constexpr float near = 0.5F;
glm::mat4 camera(glm::vec3 eye) {
  glm::mat4 view{0.0F};
  view[0][0] = 1.0F;
  view[1][1] = -1.0F;
  view[2][3] = -1.0F;
  view[3] = {-eye.x, eye.y, near, eye.z};
  return view;
}

// What takes the square every thing here is made of, from (0, 0, 0) to
// (1, 1, 0), to an upright rectangle in the world, facing the camera at `z`.
glm::mat4 flat(glm::vec2 least, glm::vec2 most, float z) {
  return glm::translate(glm::mat4{1.0F}, glm::vec3{least, z}) *
         glm::scale(glm::mat4{1.0F}, glm::vec3{most - least, 1.0F});
}

// Every model's one part has a place of its own in the model, so that a
// thing is only drawn where a test expects it if the part's matrix and the
// thing's have both been applied, in the right order, now and before.
const glm::mat4 part_in_model = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 2.0F, 4.0F}) *
                                glm::scale(glm::mat4{1.0F}, glm::vec3{0.5F});
const glm::mat4 model_from_part = glm::scale(glm::mat4{1.0F}, glm::vec3{2.0F}) *
                                  glm::translate(glm::mat4{1.0F}, glm::vec3{-1.0F, -2.0F, -4.0F});

// Puts a thing so that its square is taken to the world by `where`.
void put(Scene &scene, std::size_t item, const glm::mat4 &where) {
  scene.place(item, where * model_from_part);
}

// What a renderer keeps for every scene to share, made here without one.
struct Shared {
  explicit Shared(const Device &device)
      : sampler{create_sampler(device)}, layout{create_material_layout(device)},
        white{device, white_pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
        plain{device,
              *layout,
              {.base_colour = white, .metal_rough = white, .normal = white},
              *sampler} {}

  [[nodiscard]] ModelSurroundings surroundings() const {
    return {.material_layout = *layout, .sampler = *sampler, .white = &white, .plain = &plain};
  }

  static constexpr std::array white_pixel{std::byte{255}, std::byte{255}, std::byte{255},
                                          std::byte{255}};
  vk::raii::Sampler sampler;
  vk::raii::DescriptorSetLayout layout;
  Texture white;
  Material plain;
};

// What came out of a frame: for each pixel, how far the pass says the thing
// there moved, and the scene's depth.
struct Seen {
  std::vector<glm::vec2> moved;
  std::vector<float> depths;

  [[nodiscard]] glm::vec2 at(std::uint32_t across, std::uint32_t down) const {
    return moved.at(down * extent.width + across);
  }
  [[nodiscard]] float depth_at(std::uint32_t across, std::uint32_t down) const {
    return depths.at(down * extent.width + across);
  }
};

bool close(glm::vec2 got, glm::vec2 wanted) {
  // A 16-bit float keeps eleven digits in two, which for the distances here
  // is better than a ten-thousandth.
  return glm::all(glm::lessThan(glm::abs(got - wanted), glm::vec2{0.0002F}));
}

// Everything the pass needs round it, and the pass.
struct Stage {
  explicit Stage(const Device &on)
      : device{&on}, shared{on}, frame_layout{create_frame_layout(on)},
        shadow_code{load_spirv(shaders / "shadow.spv")},
        split_code{load_spirv(shaders / "sun-split.spv")},
        // Frame values always point at a sky and at the sun's maps; neither
        // is read here.
        sun{on,
            {.code = shadow_code,
             .split_code = split_code,
             .pixels = least_map_pixels,
             .maps = 1,
             .frame_layout = *frame_layout,
             .material_layout = *shared.layout}},
        sky{on, Surroundings{}}, uniforms{on, *frame_layout, sky, sun.source()},
        // The scene's depths are drawn here by the shader that draws the
        // sun's maps, which works a corner's place out as the shaders that
        // colour things in do.
        depths_pipeline{on,
                        {.code = shadow_code,
                         .reads = Corners::PlacesOnly,
                         .depth_only = true,
                         .frame_layout = *frame_layout,
                         .material_layout = *shared.layout}},
        depths{on,
               {.extent = extent,
                // The format the renderer keeps depths in.
                .format = vk::Format::eD32Sfloat,
                .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                         vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferSrc,
                .aspect = vk::ImageAspectFlagBits::eDepth}},
        movement{on,
                 {.code = load_spirv(shaders / "moved.spv"),
                  .depths = &depths,
                  .frame_layout = *frame_layout,
                  .material_layout = *shared.layout}} {}

  // A scene of squares, each taken to the world by one of `where`.
  // `single_sided` makes them drawn from in front only, as a glTF material
  // is unless it says otherwise; their fronts face +Z, towards the camera
  // below, unless `facing_away`.
  [[nodiscard]] Scene scene(std::span<const glm::mat4> where, bool single_sided = false,
                            bool facing_away = false) const {
    SceneSource source;
    for (const glm::mat4 &one : where) {
      ModelSource model;
      const auto corner = [](float x, float y) {
        return Vertex{.position = {x, y, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}};
      };
      model.meshes.push_back({
          .vertices = {corner(0.0F, 0.0F), corner(1.0F, 0.0F), corner(1.0F, 1.0F),
                       corner(0.0F, 1.0F)},
          // Anticlockwise seen from in front, which is glTF's rule.
          .indices = facing_away ? std::vector<std::uint32_t>{0, 2, 1, 0, 3, 2}
                                 : std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3},
          .texture = std::nullopt,
          .double_sided = !single_sided,
      });
      model.parts.push_back({.mesh = 0, .transform = part_in_model});
      source.items.push_back({.model = std::move(model), .placement = one * model_from_part});
    }
    return Scene{*device, source, shared.surroundings()};
  }

  // Draws `drawn`'s depths as the pass that draws a scene leaves them, then
  // how far the things in `moving` moved, and reads both back. `now` is the
  // camera's matrix and `before` what it was a frame ago.
  [[nodiscard]] Seen watch(const Scene &drawn, const Scene &moving, const glm::mat4 &now,
                           const glm::mat4 &before) {
    FrameConstants constants;
    constants.view_projection = now;
    constants.view_before = before;
    uniforms.write(constants);

    const std::size_t count = static_cast<std::size_t>(extent.width) * extent.height;
    const Buffer moved_out{*device, count * 2 * sizeof(std::uint16_t),
                           vk::BufferUsageFlagBits::eTransferDst};
    const Buffer depths_out{*device, count * sizeof(float), vk::BufferUsageFlagBits::eTransferDst};
    const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                             vk::PipelineStageFlagBits2::eLateFragmentTests;

    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const auto change = [&](const Image &image, vk::ImageAspectFlags aspect,
                              const vk::ImageMemoryBarrier2 &ends) {
        vk::ImageMemoryBarrier2 barrier = ends;
        barrier.srcQueueFamilyIndex = vk::QueueFamilyIgnored;
        barrier.dstQueueFamilyIndex = vk::QueueFamilyIgnored;
        barrier.image = image.handle();
        barrier.subresourceRange = {.aspectMask = aspect, .levelCount = 1, .layerCount = 1};
        commands.pipelineBarrier2(
            vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
      };
      const auto copy_out = [&](const Image &image, vk::ImageAspectFlags aspect,
                                const Buffer &out) {
        commands.copyImageToBuffer(
            image.handle(), vk::ImageLayout::eTransferSrcOptimal, out.handle(),
            vk::BufferImageCopy{
                .imageSubresource = {.aspectMask = aspect, .layerCount = 1},
                .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
            });
      };

      // The scene's pass, as far as depths go.
      change(depths, vk::ImageAspectFlagBits::eDepth,
             {.srcStageMask = vk::PipelineStageFlagBits2::eNone,
              .dstStageMask = depth_tests,
              .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
              .oldLayout = vk::ImageLayout::eUndefined,
              .newLayout = vk::ImageLayout::eDepthAttachmentOptimal});
      const vk::RenderingAttachmentInfo depth_attachment{
          .imageView = depths.view(),
          .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eStore,
          .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = 0.0F}},
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = extent},
          .layerCount = 1,
          .pDepthAttachment = &depth_attachment,
      });
      commands.setViewport(0, vk::Viewport{
                                  .width = static_cast<float>(extent.width),
                                  .height = static_cast<float>(extent.height),
                                  .minDepth = 0.0F,
                                  .maxDepth = 1.0F,
                              });
      commands.setScissor(0, vk::Rect2D{.extent = extent});
      depths_pipeline.bind(commands);
      uniforms.bind(commands, depths_pipeline.layout());
      drawn.draw_shapes(commands, depths_pipeline);
      commands.endRendering();

      movement.draw(commands, uniforms, moving);

      // Both are copied out, which is another use and needs another layout.
      change(movement.picture(), vk::ImageAspectFlagBits::eColor,
             {.srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
              .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
              .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
              .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
              .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
              .newLayout = vk::ImageLayout::eTransferSrcOptimal});
      copy_out(movement.picture(), vk::ImageAspectFlagBits::eColor, moved_out);
      change(depths, vk::ImageAspectFlagBits::eDepth,
             {.srcStageMask = depth_tests,
              .srcAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentWrite |
                               vk::AccessFlagBits2::eDepthStencilAttachmentRead,
              .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
              .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
              .oldLayout = vk::ImageLayout::eDepthAttachmentOptimal,
              .newLayout = vk::ImageLayout::eTransferSrcOptimal});
      copy_out(depths, vk::ImageAspectFlagBits::eDepth, depths_out);
    });

    Seen seen{.moved = std::vector<glm::vec2>(count), .depths = std::vector<float>(count)};
    std::memcpy(seen.depths.data(), depths_out.bytes().data(), count * sizeof(float));
    for (std::size_t pixel = 0; pixel < count; ++pixel) {
      std::array<std::uint16_t, 2> halves{};
      std::memcpy(halves.data(), &moved_out.bytes()[pixel * sizeof(halves)], sizeof(halves));
      seen.moved[pixel] = {from_half_float(halves[0]), from_half_float(halves[1])};
    }
    return seen;
  }

  const Device *device;
  Shared shared;
  vk::raii::DescriptorSetLayout frame_layout;
  std::vector<std::uint32_t> shadow_code;
  std::vector<std::uint32_t> split_code;
  SunMap sun;
  SkyLight sky;
  FrameUniforms uniforms;
  Pipeline depths_pipeline;
  Image depths;
  Movement movement;
};

// Checks every pixel: `wanted` in the columns from `first` to `last` of the
// rows from `top` down, and nothing anywhere else.
void check_block(const Seen &seen, std::uint32_t first, std::uint32_t last, glm::vec2 wanted,
                 std::uint32_t top = 0) {
  for (std::uint32_t down = 0; down < extent.height; ++down) {
    for (std::uint32_t across = 0; across < extent.width; ++across) {
      CAPTURE(across, down, seen.at(across, down).x, seen.at(across, down).y);
      if (across >= first && across <= last && down >= top) {
        CHECK(close(seen.at(across, down), wanted));
      } else {
        CHECK(seen.at(across, down) == glm::vec2{0.0F});
      }
    }
  }
}

// The camera every test looks through unless it says otherwise, and the
// thing most of them move: a rectangle 4 ahead of it that fills the
// picture's height. From x = -2 to 0 it covers a quarter of the picture's
// width: -2 / 4 and 0 / 4 are -0.5 and 0 across the screen, which are
// columns 4 to 7 of 16. A step of 1 to the right, 4 ahead, is a quarter of
// the way from -1 to 1 and so an eighth of the picture: 0.125.
const glm::mat4 from_origin = camera({});
const glm::mat4 was_left = flat({-3.0F, -4.0F}, {-1.0F, 4.0F}, -4.0F);
const glm::mat4 is_right = flat({-2.0F, -4.0F}, {0.0F, 4.0F}, -4.0F);

} // namespace

TEST_CASE("A thing that moved is drawn how far, where it is now", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};
  Scene scene = stage.scene(std::array{was_left});

  SECTION("nothing has moved, so nothing is drawn") {
    const Seen seen = stage.watch(scene, scene, from_origin, from_origin);
    check_block(seen, 1, 0, {});
    // The scene's depths are there all the same: near / ahead, 0.5 / 4.
    CHECK(seen.depth_at(2, 3) == 0.125F);
    CHECK(seen.depth_at(6, 3) == 0.0F);
  }

  SECTION("moved to the right, it was to the left") {
    put(scene, 0, is_right);
    const Seen seen = stage.watch(scene, scene, from_origin, from_origin);
    check_block(seen, 4, 7, {-0.125F, 0.0F});
    // The pass leaves the depths as the scene's pass drew them.
    CHECK(seen.depth_at(4, 0) == 0.125F);
    CHECK(seen.depth_at(7, 7) == 0.125F);
    CHECK(seen.depth_at(3, 0) == 0.0F);
    CHECK(seen.depth_at(8, 7) == 0.0F);
  }

  SECTION("moved down, it was higher up") {
    // 2 lower in the world, 4 ahead, is half of the way from -1 to 1: a
    // quarter of the picture, and it was that much further up, which is the
    // way the rows count down from. Its top is now at y = 2, which is
    // -2 / 4 = -0.5 down the screen: a quarter of the way down, row 2. Its
    // foot is below the picture.
    put(scene, 0, flat({-3.0F, -6.0F}, {-1.0F, 2.0F}, -4.0F));
    const Seen seen = stage.watch(scene, scene, from_origin, from_origin);
    // Across it is where it started: -3 / 4 to -1 / 4, columns 2 to 5.
    check_block(seen, 2, 5, {0.0F, -0.25F}, 2);
  }

  SECTION("once a frame has been drawn, it has not moved") {
    put(scene, 0, is_right);
    check_block(stage.watch(scene, scene, from_origin, from_origin), 4, 7, {-0.125F, 0.0F});
    scene.frame_drawn();
    // And the picture is emptied: what the last frame drew is not left in it.
    check_block(stage.watch(scene, scene, from_origin, from_origin), 1, 0, {});
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Only a thing's own moving is drawn, not the camera's", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};
  // A second thing stands still on the right: 2 / 4 to 4 / 4 across, the
  // last four columns.
  Scene scene = stage.scene(std::array{was_left, flat({2.0F, -4.0F}, {4.0F, 4.0F}, -4.0F)});
  put(scene, 0, is_right);

  SECTION("a camera that moved back sees the same step as smaller") {
    // A frame ago the camera was 4 further back, so the thing was 8 ahead of
    // it, and a step of 1 was an eighth of the way from -1 to 1: a sixteenth
    // of the picture. Where the thing is drawn is the camera's doing now.
    const Seen seen = stage.watch(scene, scene, from_origin, camera({0.0F, 0.0F, 4.0F}));
    check_block(seen, 4, 7, {-0.0625F, 0.0F});
  }

  SECTION("a camera that moved sideways changes nothing") {
    // The camera's own step moves the thing on screen as it moves the still
    // one, and that is not what is drawn.
    const Seen seen = stage.watch(scene, scene, from_origin, camera({3.0F, -1.0F, 0.0F}));
    check_block(seen, 4, 7, {-0.125F, 0.0F});
  }

  SECTION("the part of a pixel a frame is moved by is not moving") {
    // Smooth edges draw each frame a little to one side. A quarter of a
    // pixel leaves the thing covering the same pixels' middles.
    const glm::mat4 nudged = jittered(from_origin, {0.25F, 0.25F}, {extent.width, extent.height});
    const Seen seen = stage.watch(scene, scene, nudged, from_origin);
    check_block(seen, 4, 7, {-0.125F, 0.0F});
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A moving thing is drawn only where it is in view", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};

  SECTION("a still thing in front hides it, and one behind does not") {
    // In front, 2 ahead: from -1 / 2 to -0.5 / 2 across, columns 4 and 5.
    // Behind, 8 ahead, and wide enough to fill the picture.
    Scene scene = stage.scene(std::array{was_left, flat({-1.0F, -2.0F}, {-0.5F, 2.0F}, -2.0F),
                                         flat({-8.0F, -8.0F}, {8.0F, 8.0F}, -8.0F)});
    put(scene, 0, is_right);
    const Seen seen = stage.watch(scene, scene, from_origin, from_origin);
    check_block(seen, 6, 7, {-0.125F, 0.0F});
    CHECK(seen.depth_at(5, 4) == 0.25F);
    CHECK(seen.depth_at(6, 4) == 0.125F);
    CHECK(seen.depth_at(8, 4) == 0.0625F);
  }

  SECTION("the pass tests the depths and does not write them") {
    // The depths of a scene with nothing in it, and then a thing that moved:
    // it is nearer than nothing everywhere, so it is drawn, and the depths
    // still say nothing is there.
    const Scene empty = stage.scene({});
    Scene scene = stage.scene(std::array{was_left});
    put(scene, 0, is_right);
    const Seen seen = stage.watch(empty, scene, from_origin, from_origin);
    check_block(seen, 4, 7, {-0.125F, 0.0F});
    CHECK(std::ranges::all_of(seen.depths, [](float depth) { return depth == 0.0F; }));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("How far a thing moved is worked out for each pixel", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};
  // A thing that slants away to the right: its left edge is at x = -1 and 2
  // ahead, its right edge at x = 1 and 4 ahead, so a place on it at x is
  // 3 + x ahead and x / (3 + x) across the screen: from -0.5 to 0.25, which
  // is columns 4 to 9.
  glm::mat4 slanted{1.0F};
  slanted[0] = {2.0F, 0.0F, -2.0F, 0.0F};
  slanted[1] = {0.0F, 8.0F, 0.0F, 0.0F};
  slanted[3] = {-1.0F, -4.0F, -2.0F, 1.0F};
  Scene scene = stage.scene(
      std::array{glm::translate(glm::mat4{1.0F}, glm::vec3{-1.0F, 0.0F, 0.0F}) * slanted});
  put(scene, 0, slanted);

  const Seen seen = stage.watch(scene, scene, from_origin, from_origin);

  for (std::uint32_t across = 0; across < extent.width; ++across) {
    // The pixel's middle, from -1 to 1 across the screen.
    const float n = (static_cast<float>(across) + 0.5F) / 8.0F - 1.0F;
    // The place seen there is 3 / (1 - n) ahead (from n = x / (3 + x)), and
    // a step of 1 that far ahead is (1 - n) / 3 of the way from -1 to 1:
    // half that much of the picture. Near is further across than far, so
    // the numbers differ from pixel to pixel, and blending what the corners
    // say would get them wrong by up to a fiftieth of the picture.
    const glm::vec2 wanted =
        across >= 4 && across <= 9 ? glm::vec2{-(1.0F - n) / 6.0F, 0.0F} : glm::vec2{0.0F};
    CAPTURE(across, seen.at(across, 3).x, wanted.x);
    CHECK(close(seen.at(across, 3), wanted));
    CHECK(close(seen.at(across, 6), wanted));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A thing that was behind the camera is drawn as not in view", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};

  SECTION("the thing was behind where the camera is") {
    Scene scene = stage.scene(std::array{flat({-2.0F, -4.0F}, {0.0F, 4.0F}, 4.0F)});
    put(scene, 0, is_right);
    const Seen seen = stage.watch(scene, scene, from_origin, from_origin);
    check_block(seen, 4, 7, glm::vec2{not_in_view});
  }

  SECTION("the camera was in front of where the thing is") {
    // A frame ago the camera was 10 further on, and the thing 4 ahead of it
    // there, in plain view. Where the thing is now was behind that camera,
    // so there is no saying how far it would have been from there had it
    // stayed.
    //
    // A thing that stands still, in the last four columns, is not drawn at
    // all, and so is left to whoever follows the camera.
    Scene scene = stage.scene(std::array{flat({-2.0F, -4.0F}, {0.0F, 4.0F}, -14.0F),
                                         flat({2.0F, -4.0F}, {4.0F, 4.0F}, -4.0F)});
    put(scene, 0, is_right);
    const Seen seen = stage.watch(scene, scene, from_origin, camera({0.0F, 0.0F, -10.0F}));
    check_block(seen, 4, 7, glm::vec2{not_in_view});
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The picture of how far things moved is the size of the scene's depths",
          "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  const Stage stage{*device};
  CHECK(stage.movement.picture().extent() == extent);
  CHECK(stage.movement.picture().format() == movement_format);

  const auto code = load_spirv(shaders / "moved.spv");
  const auto made_with = [&](const Image *depths) {
    return Movement{*device,
                    {.code = code,
                     .depths = depths,
                     .frame_layout = *stage.frame_layout,
                     .material_layout = *stage.shared.layout}};
  };
  CHECK_THROWS_WITH(made_with(nullptr), ContainsSubstring("needs the scene's depths"));
  const Image colours{*device,
                      {.extent = extent,
                       .format = vk::Format::eR8G8B8A8Unorm,
                       .usage = vk::ImageUsageFlagBits::eColorAttachment}};
  CHECK_THROWS_WITH(made_with(&colours), ContainsSubstring("not depths"));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A single-sided thing seen from behind is not drawn as moving", "[gfx][movement]") {
  const auto device = open_device({.validation = Validation::Required});
  Stage stage{*device};
  // The scene's pass skips a single-sided thing's back, so this pass must
  // too: what it writes is read where the scene shows something else.
  const auto moved = [&](bool single_sided, bool facing_away, const glm::mat4 &to) {
    Scene scene = stage.scene(std::array{was_left}, single_sided, facing_away);
    put(scene, 0, to);
    return stage.watch(scene, scene, from_origin, from_origin);
  };
  // Facing the camera, single-sided or not: drawn.
  check_block(moved(true, false, is_right), 4, 7, {-0.125F, 0.0F});
  // Facing away: drawn only if double-sided.
  check_block(moved(false, true, is_right), 4, 7, {-0.125F, 0.0F});
  check_block(moved(true, true, is_right), 1, 0, {});
  // Facing away in the mesh, and mirrored front to back (along Z) in its own
  // space, where it lies flat at Z = 0: it stays where it was, and its front
  // is turned to the camera. A placement that mirrors turns a triangle's
  // corners the other way round, and the pass must know: it is drawn.
  const glm::mat4 mirrored = glm::scale(glm::mat4{1.0F}, glm::vec3{1.0F, 1.0F, -1.0F});
  check_block(moved(true, true, is_right * mirrored), 4, 7, {-0.125F, 0.0F});
  CHECK(device->validation_message_count() == 0);
}
