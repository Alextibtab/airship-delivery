#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

namespace {

// A level rectangle in the world: all of it at one height.
struct Slab {
  float height{};
  glm::vec2 least{};
  glm::vec2 most{};
};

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

// The slabs as a scene. Each is a square one unit on a side, lying at the
// origin. Its part stretches it to half its size and puts it half way to
// its place, and its item doubles all of that and lifts it to its height:
// so a depth that comes out right has been through both matrices, in the
// right order.
SceneSource scene_of(std::span<const Slab> slabs) {
  SceneSource source;
  for (const Slab &slab : slabs) {
    ModelSource model;
    const auto corner = [](float x, float z) {
      return Vertex{.position = {x, 0.0F, z}, .colour = {1.0F, 1.0F, 1.0F}};
    };
    model.meshes.push_back({
        .vertices = {corner(0.0F, 0.0F), corner(1.0F, 0.0F), corner(1.0F, 1.0F),
                     corner(0.0F, 1.0F)},
        .indices = {0, 1, 2, 0, 2, 3},
        .texture = std::nullopt,
    });
    const glm::vec2 size = slab.most - slab.least;
    model.parts.push_back(
        {.mesh = 0,
         .transform =
             glm::translate(glm::mat4{1.0F}, 0.5F * glm::vec3{slab.least.x, 0.0F, slab.least.y}) *
             glm::scale(glm::mat4{1.0F}, 0.5F * glm::vec3{size.x, 1.0F, size.y})});
    source.items.push_back(
        {.model = std::move(model),
         .placement = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, slab.height, 0.0F}) *
                      glm::scale(glm::mat4{1.0F}, glm::vec3{2.0F})});
  }
  return source;
}

// Draws a scene's shapes into a square depth image as the sun sees them and
// reads the depths back, a row at a time from the top.
std::vector<float> depths_from(const Device &device, const Scene &scene, const SunView &sun,
                               std::uint32_t pixels) {
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(device);
  const Pipeline pipeline{
      device,
      {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
       .reads = Corners::PlacesOnly,
       .depth_only = true,
       .frame_layout = *frame_layout,
       .material_layout = *material_layout}};
  // The pass has frame values of its own, in which the camera's matrix is
  // the sun's. They point at a sky because frame values always do; this
  // shader does not read it.
  const SkyLight sky{device, Surroundings{}};
  FrameUniforms uniforms{device, *frame_layout, sky};
  FrameConstants constants;
  constants.view_projection = sun.world_to_map;
  uniforms.write(constants);

  const vk::Extent2D extent{.width = pixels, .height = pixels};
  const Image map{device,
                  {.extent = extent,
                   .format = vk::Format::eD32Sfloat,
                   .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment |
                            vk::ImageUsageFlagBits::eTransferSrc,
                   .aspect = vk::ImageAspectFlagBits::eDepth}};
  const std::size_t count = static_cast<std::size_t>(pixels) * pixels;
  const Buffer copy{device, count * sizeof(float), vk::BufferUsageFlagBits::eTransferDst};

  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    const auto change_layout =
        [&](vk::ImageLayout from, vk::ImageLayout to, vk::PipelineStageFlags2 stage_before,
            vk::AccessFlags2 access_before, vk::PipelineStageFlags2 stage_after,
            vk::AccessFlags2 access_after) {
          const vk::ImageMemoryBarrier2 barrier{
              .srcStageMask = stage_before,
              .srcAccessMask = access_before,
              .dstStageMask = stage_after,
              .dstAccessMask = access_after,
              .oldLayout = from,
              .newLayout = to,
              .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
              .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
              .image = map.handle(),
              .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eDepth,
                                   .levelCount = 1,
                                   .layerCount = 1},
          };
          commands.pipelineBarrier2(
              vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
        };
    const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                             vk::PipelineStageFlagBits2::eLateFragmentTests;
    change_layout(vk::ImageLayout::eUndefined, vk::ImageLayout::eDepthAttachmentOptimal,
                  depth_tests, {}, depth_tests, vk::AccessFlagBits2::eDepthStencilAttachmentWrite);
    // The depth image is the only one drawn to, and unlike the camera's it
    // is kept: it is what the pass is for. It starts at 0, the furthest
    // from the sun there is.
    const vk::RenderingAttachmentInfo depth_attachment{
        .imageView = map.view(),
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
    commands.setViewport(0, vk::Viewport{.width = static_cast<float>(pixels),
                                         .height = static_cast<float>(pixels),
                                         .minDepth = 0.0F,
                                         .maxDepth = 1.0F});
    commands.setScissor(0, vk::Rect2D{.extent = extent});
    pipeline.bind(commands);
    uniforms.bind(commands, pipeline.layout());
    scene.draw_shapes(commands, pipeline);
    commands.endRendering();
    change_layout(vk::ImageLayout::eDepthAttachmentOptimal, vk::ImageLayout::eTransferSrcOptimal,
                  depth_tests, vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                  vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead);
    commands.copyImageToBuffer(
        map.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
        vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eDepth, .layerCount = 1},
            .imageExtent = {.width = pixels, .height = pixels, .depth = 1},
        });
  });

  std::vector<float> depths(count);
  std::memcpy(depths.data(), copy.bytes().data(), count * sizeof(float));
  return depths;
}

} // namespace

TEST_CASE("A scene drawn from the sun leaves how far each thing is from it", "[gfx][shadow]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};

  // A floor, a table over part of it, and a shelf over part of the table and
  // part of the bare floor.
  const std::array<Slab, 3> slabs{{
      {.height = -1.0F, .least = {-3.0F, -3.0F}, .most = {3.0F, 3.0F}},
      {.height = 0.5F, .least = {-2.0F, -1.5F}, .most = {0.5F, 1.0F}},
      {.height = 2.0F, .least = {-0.5F, -0.25F}, .most = {2.0F, 2.5F}},
  }};
  const Scene scene{*device, scene_of(slabs), shared.surroundings()};
  REQUIRE(scene.part_count() == 3);

  const std::uint32_t pixels = 48;
  const Ball ball{.centre = {0.2, 0.3, -0.1}, .radius = 5.0};
  for (const glm::vec3 towards_sun : {glm::vec3{0.0F, 1.0F, 0.0F}, glm::vec3{0.35F, 0.80F, 0.50F},
                                      glm::vec3{-0.6F, 0.5F, 0.1F}}) {
    CAPTURE(towards_sun.x, towards_sun.y, towards_sun.z);
    const SunView sun = sun_view(ball, towards_sun, pixels, 3.0F);
    const std::vector<float> depths = depths_from(*device, scene, sun, pixels);

    // What each pixel should hold, worked out without the GPU. A pixel's
    // middle and a depth are a place in the world, so the middle at depth 0
    // and at depth 1 are the two ends of one of the sun's rays, and the
    // depth of anything on the ray is how far along it is. A slab is level,
    // so the ray meets its height at one place, which is on the slab or is
    // not. The nearest the sun wins: the greatest depth.
    const glm::mat4 map_to_world = glm::inverse(sun.world_to_map);
    std::array<int, 4> seen{};
    for (std::uint32_t row = 0; row < pixels; ++row) {
      for (std::uint32_t column = 0; column < pixels; ++column) {
        const glm::vec2 middle =
            (glm::vec2{column, row} + 0.5F) / static_cast<float>(pixels) * 2.0F - 1.0F;
        const glm::vec3 from{map_to_world * glm::vec4{middle, 0.0F, 1.0F}};
        const glm::vec3 to{map_to_world * glm::vec4{middle, 1.0F, 1.0F}};
        float wanted = 0.0F;
        int covering = 0;
        bool on_an_edge = false;
        for (const Slab &slab : slabs) {
          const float along = (slab.height - from.y) / (to.y - from.y);
          const glm::vec3 met = glm::mix(from, to, along);
          // How far inside the slab's edges the meeting place is: below
          // nothing if it is outside. Within a pixel and a half of an edge,
          // whether the pixel's middle is covered is the GPU's to say.
          const float inside = std::min({met.x - slab.least.x, slab.most.x - met.x,
                                         met.z - slab.least.y, slab.most.y - met.z});
          if (std::abs(inside) < 1.5F * sun.pixel) {
            on_an_edge = true;
          } else if (inside > 0.0F) {
            wanted = std::max(wanted, along);
            ++covering;
          }
        }
        if (on_an_edge) {
          continue;
        }
        ++seen.at(static_cast<std::size_t>(covering));
        const float drawn = depths.at(static_cast<std::size_t>(row) * pixels + column);
        CAPTURE(row, column, covering, wanted, drawn);
        CHECK(std::abs(drawn - wanted) < 1e-4F);
      }
    }
    // Enough pixels of each kind were looked at: those nothing covers, and
    // those under one, two and all three of the slabs.
    CHECK(seen.at(0) >= 50);
    CHECK(seen.at(1) >= 50);
    CHECK(seen.at(2) >= 10);
    if (towards_sun.x == 0.0F) {
      // From straight overhead the shelf is over a corner of the table.
      CHECK(seen.at(3) >= 5);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A pipeline that draws only depths is built without a fragment shader",
          "[gfx][shadow][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv");
  // The shadow shader's file has no fragment shader in it at all, so a
  // pipeline that asked for one could not be built from it.
  const Pipeline pipeline{*device,
                          {.code = code,
                           .reads = Corners::PlacesOnly,
                           .depth_only = true,
                           .frame_layout = *frame_layout,
                           .material_layout = *material_layout}};
  CHECK(pipeline.target_format() == vk::Format::eUndefined);
  CHECK(device->validation_message_count() == 0);
}
