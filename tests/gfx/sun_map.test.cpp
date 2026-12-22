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

// Draws scenes' shapes into a sun's map, one after another as frames would,
// and reads back the depths the last one left, a row at a time from the top.
std::vector<float> depths_from(const Device &device, std::span<const Scene *const> scenes,
                               const SunView &sun, std::uint32_t pixels) {
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(device);
  const SunMap map{
      device,
      {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
       .pixels = pixels,
       .frame_layout = *frame_layout,
       .material_layout = *material_layout}};
  // The pass has frame values of its own, in which the camera's matrix is
  // the sun's. They point at a sky because frame values always do; this
  // shader does not read it.
  const SkyLight sky{device, Surroundings{}};
  FrameUniforms uniforms{device, *frame_layout, sky, map.source()};
  FrameConstants constants;
  constants.view_projection = sun.world_to_map;
  uniforms.write(constants);

  const std::size_t count = static_cast<std::size_t>(pixels) * pixels;
  const Buffer copy{device, count * sizeof(float), vk::BufferUsageFlagBits::eTransferDst};

  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    for (const Scene *scene : scenes) {
      map.draw(commands, std::span{&uniforms, 1}, *scene);
    }
    // The map is left ready for a shader to read. Copying it out is another
    // use, and needs another layout.
    const vk::ImageMemoryBarrier2 barrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
        .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
        .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
        .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
        .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
        .newLayout = vk::ImageLayout::eTransferSrcOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = map.depths().handle(),
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eDepth,
                             .levelCount = 1,
                             .layerCount = 1},
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    commands.copyImageToBuffer(
        map.depths().handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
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
    const std::vector<float> depths = depths_from(*device, {{&scene}}, sun, pixels);

    // What each pixel should hold, worked out without the GPU. A pixel's
    // middle and a depth are a place in the world, so the middle at depth 0
    // and at depth 1 are the two ends of one of the sun's rays, and the
    // depth of anything on the ray is how far along it is. A slab is level,
    // so the ray meets its height at one place, which is on the slab or is
    // not. The nearest the sun wins: the greatest depth.
    const glm::mat4 map_to_world = glm::inverse(sun.world_to_map);
    // Every depth drawn is then pushed away from the sun, by twice as much as
    // the surface's depth changes from one pixel of the map to the next
    // (PipelineOptions::slope_bias): nothing for a surface square to the
    // sun, more the more it is tilted. The slabs are all level, so one
    // figure serves them all: the depth of level ground under a pixel's
    // middle, against the same under the next pixel across and the next
    // down. Vulkan lets a GPU take the greater of the two changes or the two
    // together as the sides of a right angle; either is allowed for here.
    const auto level_under = [&](glm::vec2 middle) {
      const glm::vec3 from{map_to_world * glm::vec4{middle, 0.0F, 1.0F}};
      const glm::vec3 to{map_to_world * glm::vec4{middle, 1.0F, 1.0F}};
      return -from.y / (to.y - from.y);
    };
    const float step = 2.0F / static_cast<float>(pixels);
    const glm::vec2 change{level_under({step, 0.0F}) - level_under({0.0F, 0.0F}),
                           level_under({0.0F, step}) - level_under({0.0F, 0.0F})};
    const float least_push = 2.0F * std::max(std::abs(change.x), std::abs(change.y));
    const float most_push = 2.0F * glm::length(change);
    if (towards_sun.x == 0.0F) {
      // Straight overhead, level ground is square to the sun.
      CHECK(most_push < 1e-6F);
    } else {
      CHECK(least_push > 0.01F);
    }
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
        if (covering == 0) {
          // Nothing there: the depth the map was cleared to.
          CHECK(drawn == 0.0F);
        } else {
          CHECK(drawn <= wanted - least_push + 1e-4F);
          CHECK(drawn >= wanted - most_push - 1e-4F);
        }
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

TEST_CASE("A sun's map drawn again holds only what was drawn last", "[gfx][shadow]") {
  // The renderer draws one map over and over, a frame after a frame. Each
  // drawing starts it afresh, so nothing of the frame before is left in it.
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const std::array<Slab, 2> both{{
      {.height = -1.0F, .least = {-3.0F, -3.0F}, .most = {3.0F, 3.0F}},
      {.height = 2.0F, .least = {-0.5F, -0.25F}, .most = {2.0F, 2.5F}},
  }};
  const Scene crowded{*device, scene_of(both), shared.surroundings()};
  const Scene sparse{*device, scene_of(std::span{both}.last(1)), shared.surroundings()};

  const std::uint32_t pixels = 32;
  const SunView sun =
      sun_view({.centre = {0.0, 0.0, 0.0}, .radius = 5.0}, {0.35F, 0.80F, 0.50F}, pixels, 3.0F);
  const std::vector<float> alone = depths_from(*device, {{&sparse}}, sun, pixels);
  const std::vector<float> after = depths_from(*device, {{&crowded, &sparse}}, sun, pixels);
  // Exactly: the same triangles drawn to the same pixels.
  CHECK(after == alone);
  // And the first drawing would have been noticed, had any of it been left.
  CHECK(depths_from(*device, {{&crowded}}, sun, pixels) != alone);
  // Most of the map is under nothing, with only the one small slab in it.
  CHECK(std::ranges::count(alone, 0.0F) > static_cast<std::ptrdiff_t>(alone.size() / 2));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sun's map that was never drawn holds nothing", "[gfx][shadow]") {
  // A frame without shadows is drawn with the map in its place all the same,
  // so the map has to be fit to read from the start: every pixel at depth 0,
  // which nothing in the world is behind.
  const auto device = open_device({.validation = Validation::Required});
  const std::uint32_t pixels = 16;
  const SunView sun = sun_view({.radius = 5.0}, {0.35F, 0.80F, 0.50F}, pixels, 3.0F);
  const std::vector<float> depths = depths_from(*device, {}, sun, pixels);
  CHECK(std::ranges::count(depths, 0.0F) == static_cast<std::ptrdiff_t>(depths.size()));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Each of the sun's maps holds what was drawn into it", "[gfx][shadow]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const std::array<Slab, 2> slabs{{
      {.height = -1.0F, .least = {-3.0F, -3.0F}, .most = {3.0F, 3.0F}},
      {.height = 0.5F, .least = {-2.0F, -1.5F}, .most = {0.5F, 1.0F}},
  }};
  const Scene scene{*device, scene_of(slabs), shared.surroundings()};

  // Three views of the scene: balls of different sizes in different places,
  // as the maps of one view's shadows are. What each should hold is what a
  // map drawn alone with that view holds.
  const std::uint32_t pixels = 32;
  const glm::vec3 towards_sun{0.35F, 0.80F, 0.50F};
  const std::array<SunView, 3> suns{
      sun_view({.centre = {0.0, 0.0, 0.0}, .radius = 2.0}, towards_sun, pixels, 3.0F),
      sun_view({.centre = {0.5, 0.0, -0.5}, .radius = 5.0}, towards_sun, pixels, 3.0F),
      sun_view({.centre = {-1.0, 0.0, 2.0}, .radius = 11.0}, towards_sun, pixels, 3.0F)};
  std::vector<std::vector<float>> alone;
  alone.reserve(suns.size());
  for (const SunView &sun : suns) {
    alone.push_back(depths_from(*device, {{&scene}}, sun, pixels));
  }
  REQUIRE(alone[0] != alone[1]);
  REQUIRE(alone[1] != alone[2]);

  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const SunMap maps{
      *device,
      {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
       .pixels = pixels,
       .maps = 3,
       .frame_layout = *frame_layout,
       .material_layout = *material_layout}};
  REQUIRE(maps.maps() == 3);
  const SkyLight sky{*device, Surroundings{}};
  std::vector<FrameUniforms> values;
  for (const SunView &sun : suns) {
    FrameConstants constants;
    constants.view_projection = sun.world_to_map;
    values.emplace_back(*device, *frame_layout, sky, maps.source()).write(constants);
  }

  // The whole stack as it is after `drawn` of the maps were drawn, one map
  // after another.
  const std::size_t count = static_cast<std::size_t>(pixels) * pixels;
  const Buffer copy{*device, 3 * count * sizeof(float), vk::BufferUsageFlagBits::eTransferDst};
  const auto stack_after = [&](std::size_t drawn) {
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      maps.draw(commands, std::span{values}.first(drawn), scene);
      const vk::ImageMemoryBarrier2 barrier{
          .srcStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
          .srcAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
          .dstStageMask = vk::PipelineStageFlagBits2::eCopy,
          .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
          .oldLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
          .newLayout = vk::ImageLayout::eTransferSrcOptimal,
          .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
          .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
          .image = maps.depths().handle(),
          .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eDepth,
                               .levelCount = 1,
                               .layerCount = 3},
      };
      commands.pipelineBarrier2(
          vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
      // The three layers, one after another in the buffer.
      commands.copyImageToBuffer(
          maps.depths().handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eDepth, .layerCount = 3},
              .imageExtent = {.width = pixels, .height = pixels, .depth = 1},
          });
      // And back to the layout a shader reads, which is how a draw leaves
      // the maps and how a draw of none must find them.
      vk::ImageMemoryBarrier2 back = barrier;
      std::swap(back.srcStageMask, back.dstStageMask);
      std::swap(back.srcAccessMask, back.dstAccessMask);
      std::swap(back.oldLayout, back.newLayout);
      commands.pipelineBarrier2(
          vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &back});
    });
    std::vector<std::vector<float>> layers(3, std::vector<float>(count));
    for (std::size_t layer = 0; layer < layers.size(); ++layer) {
      std::memcpy(layers[layer].data(), copy.bytes().subspan(layer * count * sizeof(float)).data(),
                  count * sizeof(float));
    }
    return layers;
  };

  // Before anything is drawn, and after a draw of no maps, every map holds
  // nothing: depth 0 everywhere.
  for (const std::vector<float> &never_drawn : stack_after(0)) {
    CHECK(std::ranges::count(never_drawn, 0.0F) == static_cast<std::ptrdiff_t>(count));
  }

  const std::vector<std::vector<float>> all = stack_after(3);
  for (std::size_t map = 0; map < 3; ++map) {
    CAPTURE(map);
    CHECK(all[map] == alone[map]);
  }
  // A draw of no maps leaves them all holding what they held. (On the
  // software GPU the tests run on they would be left alone even if the
  // draw went round the layouts with no pass between; a GPU is free to
  // throw the contents away there, which is why it does not.)
  CHECK(stack_after(0) == all);
  // Fewer may be drawn than there are.
  CHECK(stack_after(2)[1] == alone[1]);
  CHECK(stack_after(1)[0] == alone[0]);

  // More than there are is refused, before anything is recorded.
  values.emplace_back(*device, *frame_layout, sky, maps.source());
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(maps.draw(commands, values, scene), ContainsSubstring("3 maps"));
  });
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A sun's map of too few pixels or too many is refused", "[gfx][shadow]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv");
  const auto map_of = [&](std::uint32_t pixels) {
    return SunMap{*device,
                  {.code = code,
                   .pixels = pixels,
                   .frame_layout = *frame_layout,
                   .material_layout = *material_layout}};
  };
  CHECK_THROWS_WITH(map_of(0), ContainsSubstring("pixels"));
  CHECK_THROWS_WITH(map_of(least_map_pixels - 1), ContainsSubstring("pixels"));
  CHECK(map_of(least_map_pixels).pixels() == least_map_pixels);
  // And no more than the GPU can draw to along a side: the smallest of the
  // most an image may have and the most that can be drawn to each way.
  const vk::PhysicalDeviceLimits limits = device->physical_device().getProperties().limits;
  const std::uint32_t most = std::min(
      {limits.maxImageDimension2D, limits.maxFramebufferWidth, limits.maxFramebufferHeight});
  if (most < std::numeric_limits<std::uint32_t>::max()) {
    CHECK_THROWS_WITH(map_of(most + 1), ContainsSubstring("at most"));
  }
  // As many maps as a view's shadows may be divided among, unless told.
  CHECK(map_of(least_map_pixels).maps() == most_cascades);
  CHECK_THROWS_WITH((SunMap{*device,
                            {.code = code,
                             .maps = 0,
                             .frame_layout = *frame_layout,
                             .material_layout = *material_layout}}),
                    ContainsSubstring("at least one"));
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
