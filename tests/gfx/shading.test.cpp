#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

namespace {

constexpr float pi = std::numbers::pi_v<float>;

// One flat surface and everything that decides how it looks.
struct Surface {
  glm::vec3 base{0.8F, 0.5F, 0.2F};
  float metallic = 0.0F;
  float roughness = 1.0F;
  glm::vec3 emissive{0.0F};
  Sun sun{
      .towards = {0.0F, 0.0F, 1.0F}, .colour = {2.0F, 1.5F, 1.0F}, .ambient = {0.0F, 0.0F, 0.0F}};
  glm::vec3 eye{0.0F, 0.0F, 5.0F};
};

// The surface lies in the plane z = 0.5 and faces +Z; this is the one point of
// it that is looked at.
constexpr glm::vec3 seen{0.0F, 0.0F, 0.5F};
constexpr glm::vec3 faces{0.0F, 0.0F, 1.0F};

// Draws a Surface with the mesh shader to a picture of one pixel and reads the
// light that arrived. The picture holds real numbers, so nothing is cut off at
// white and nothing is rounded to a 255th.
struct Lit {
  static constexpr vk::Format format = vk::Format::eR32G32B32A32Sfloat;
  static constexpr vk::Extent2D extent{.width = 1, .height = 1};
  static constexpr std::array white{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};

  const Device *device;
  vk::raii::DescriptorSetLayout frame_layout;
  vk::raii::DescriptorSetLayout material_layout;
  vk::raii::Sampler sampler;
  Texture pixel;
  Material plain;
  Pipeline pipeline;
  SkyLight sky;
  FrameUniforms uniforms;
  Mesh square;
  Image colour;
  Image depth;
  Buffer copy;

  explicit Lit(const Device &gpu)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)}, sampler{create_sampler(gpu)},
        pixel{gpu, white, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
        plain{gpu, *material_layout, pixel, *sampler},
        pipeline{gpu,
                 {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv"),
                  .target_format = format,
                  .frame_layout = *frame_layout,
                  .material_layout = *material_layout}},
        sky{gpu, Surroundings{}}, uniforms{gpu, *frame_layout, sky},
        // With no camera matrix, positions are the screen's own: x and y from
        // -1 to 1 cover it. The corners go anticlockwise as the screen sees
        // them, y pointing down, so that this is the surface's front.
        square{gpu,
               std::array{Vertex{.position = {-1.0F, -1.0F, seen.z}, .colour = {1.0F, 1.0F, 1.0F}},
                          Vertex{.position = {-1.0F, 1.0F, seen.z}, .colour = {1.0F, 1.0F, 1.0F}},
                          Vertex{.position = {1.0F, 1.0F, seen.z}, .colour = {1.0F, 1.0F, 1.0F}},
                          Vertex{.position = {1.0F, -1.0F, seen.z}, .colour = {1.0F, 1.0F, 1.0F}}},
               std::array<std::uint32_t, 6>{0, 1, 2, 0, 2, 3}},
        colour{gpu,
               {.extent = extent,
                .format = format,
                .usage = vk::ImageUsageFlagBits::eColorAttachment |
                         vk::ImageUsageFlagBits::eTransferSrc}},
        depth{gpu,
              {.extent = extent,
               .format = vk::Format::eD32Sfloat,
               .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
               .aspect = vk::ImageAspectFlagBits::eDepth}},
        copy{gpu, 4 * sizeof(float), vk::BufferUsageFlagBits::eTransferDst} {}

  [[nodiscard]] glm::vec3 draw(const Surface &surface) {
    uniforms.write(FrameConstants::from({.view_projection = glm::mat4{1.0F}, .eye = surface.eye},
                                        surface.sun));
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const auto change_layout =
          [&](const Image &image, vk::ImageAspectFlags aspect, vk::ImageLayout from,
              vk::ImageLayout to, vk::PipelineStageFlags2 stage, vk::AccessFlags2 access_before,
              vk::PipelineStageFlags2 stage_after, vk::AccessFlags2 access_after) {
            const vk::ImageMemoryBarrier2 barrier{
                .srcStageMask = stage,
                .srcAccessMask = access_before,
                .dstStageMask = stage_after,
                .dstAccessMask = access_after,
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
      const auto drawing = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
      const auto depth_tests = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                               vk::PipelineStageFlagBits2::eLateFragmentTests;
      change_layout(colour, vk::ImageAspectFlagBits::eColor, vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eColorAttachmentOptimal, drawing, {}, drawing,
                    vk::AccessFlagBits2::eColorAttachmentWrite);
      change_layout(depth, vk::ImageAspectFlagBits::eDepth, vk::ImageLayout::eUndefined,
                    vk::ImageLayout::eDepthAttachmentOptimal, depth_tests, {}, depth_tests,
                    vk::AccessFlagBits2::eDepthStencilAttachmentWrite);
      const vk::RenderingAttachmentInfo colour_attachment{
          .imageView = colour.view(),
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eStore,
      };
      // Cleared to 0, the furthest there is: the renderer's depths run backwards.
      const vk::RenderingAttachmentInfo depth_attachment{
          .imageView = depth.view(),
          .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eClear,
          .storeOp = vk::AttachmentStoreOp::eDontCare,
          .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = 0.0F}},
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = extent},
          .layerCount = 1,
          .colorAttachmentCount = 1,
          .pColorAttachments = &colour_attachment,
          .pDepthAttachment = &depth_attachment,
      });
      commands.setViewport(0, vk::Viewport{.width = 1.0F, .height = 1.0F, .maxDepth = 1.0F});
      commands.setScissor(0, vk::Rect2D{.extent = extent});
      pipeline.bind(commands);
      uniforms.bind(commands, pipeline.layout());
      pipeline.push(commands, {.colour = glm::vec4{surface.base, 1.0F},
                               .material = {surface.metallic, surface.roughness, 0.0F, 0.0F},
                               .emissive = glm::vec4{surface.emissive, 0.0F}});
      plain.bind(commands, pipeline.layout());
      square.draw(commands);
      commands.endRendering();
      change_layout(colour, vk::ImageAspectFlagBits::eColor,
                    vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eTransferSrcOptimal,
                    drawing, vk::AccessFlagBits2::eColorAttachmentWrite,
                    vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferRead);
      commands.copyImageToBuffer(
          colour.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
              .imageExtent = {.width = 1, .height = 1, .depth = 1},
          });
    });
    std::array<float, 4> light{};
    std::memcpy(light.data(), copy.bytes().data(), sizeof(light));
    return {light[0], light[1], light[2]};
  }
};

// The same light worked out here, from appendix B.3.5 of the glTF 2.0
// specification and in its names, not copied from the shader, so that a slip in
// either shows up as a difference.
glm::vec3 expected(const Surface &surface) {
  const glm::vec3 v = glm::normalize(surface.eye - seen);
  const glm::vec3 l = glm::normalize(surface.sun.towards);
  const glm::vec3 h = glm::normalize(l + v);
  const float roughness = std::max(surface.roughness, 0.089F);
  const float a2 = std::pow(roughness, 4.0F);
  const float n_l = glm::dot(faces, l);
  const float n_v = std::abs(glm::dot(faces, v));
  const float n_h = glm::dot(faces, h);
  const glm::vec3 base = surface.base;

  glm::vec3 from_sun{0.0F};
  if (n_l > 0.0F) {
    const float d = a2 / (pi * std::pow(n_h * n_h * (a2 - 1.0F) + 1.0F, 2.0F));
    const float vis = 1.0F / (2.0F * (n_v * std::sqrt(a2 + (1.0F - a2) * n_l * n_l) +
                                      n_l * std::sqrt(a2 + (1.0F - a2) * n_v * n_v)));
    const float fresnel_w = std::pow(1.0F - std::abs(glm::dot(v, h)), 5.0F);
    const glm::vec3 diffuse_brdf = base / pi;
    const float specular_brdf = d * vis;
    const float dielectric_fresnel = 0.04F + (1.0F - 0.04F) * fresnel_w;
    const glm::vec3 dielectric_brdf =
        glm::mix(diffuse_brdf, glm::vec3{specular_brdf}, dielectric_fresnel);
    const glm::vec3 metal_brdf = (base + (1.0F - base) * fresnel_w) * specular_brdf;
    const glm::vec3 material = glm::mix(dielectric_brdf, metal_brdf, surface.metallic);
    // Sun::colour is the light on a white surface that faces the sun, which is
    // the light arriving divided by pi.
    from_sun = material * (pi * surface.sun.colour) * n_l;
  }

  // An even glow from all round: the fitted curve from "Physically Based
  // Shading on Mobile", as three.js r150 writes it (DFGApprox).
  const glm::vec4 r = roughness * glm::vec4{-1.0F, -0.0275F, -0.572F, 0.022F} +
                      glm::vec4{1.0F, 0.0425F, 1.04F, -0.04F};
  const float a004 = std::min(r.x * r.x, std::exp2(-9.28F * n_v)) * r.x + r.y;
  const glm::vec2 fab = glm::vec2{-1.04F, 1.04F} * a004 + glm::vec2{r.z, r.w};
  const glm::vec3 dielectric = glm::mix(base, glm::vec3{1.0F}, 0.04F * fab.x + fab.y);
  const glm::vec3 metal = base * fab.x + fab.y;
  const glm::vec3 from_surroundings =
      surface.sun.ambient * glm::mix(dielectric, metal, surface.metallic);

  return from_sun + from_surroundings + surface.emissive;
}

// Within a hundredth of each other, or next to nothing apart. A polished
// surface's highlight is thousands of times brighter at its middle than beside
// it, so there the last digit of an angle moves the answer in the third.
bool close(glm::vec3 a, glm::vec3 b) {
  for (int i = 0; i < 3; ++i) {
    // Written so that a number that is not one fails: every comparison with
    // it is false, and "not within" would wrongly pass.
    const bool within = std::abs(a[i] - b[i]) <= 1e-4F + 0.01F * std::abs(b[i]);
    if (!within || !std::isfinite(a[i]) || !std::isfinite(b[i])) {
      return false;
    }
  }
  return true;
}

} // namespace

TEST_CASE("The mesh shader lights a surface as the glTF specification says", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};

  for (const float metallic : {0.0F, 0.5F, 1.0F}) {
    for (const float roughness : {0.0F, 0.3F, 0.6F, 1.0F}) {
      for (const glm::vec3 eye : {glm::vec3{0.0F, 0.0F, 5.0F}, glm::vec3{3.0F, 0.0F, 2.0F},
                                  glm::vec3{-2.0F, 4.0F, 1.0F}}) {
        for (const glm::vec3 towards : {glm::vec3{0.0F, 0.0F, 1.0F}, glm::vec3{1.0F, 1.0F, 1.0F},
                                        glm::vec3{-3.0F, 0.0F, 1.5F}}) {
          Surface surface{.metallic = metallic, .roughness = roughness, .eye = eye};
          surface.sun.towards = towards;
          surface.sun.ambient = {0.1F, 0.2F, 0.3F};
          const glm::vec3 drawn = lit.draw(surface);
          const glm::vec3 wanted = expected(surface);
          INFO("metallic " << metallic << ", roughness " << roughness << ", eye " << eye.x << " "
                           << eye.y << " " << eye.z << ", sun " << towards.x << " " << towards.y
                           << " " << towards.z);
          INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << wanted.r
                        << " " << wanted.g << " " << wanted.b);
          CHECK(close(drawn, wanted));
        }
      }
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A colour that is not a number is never close to one that is", "[gfx][shading]") {
  const float nothing = std::numeric_limits<float>::quiet_NaN();
  const float endless = std::numeric_limits<float>::infinity();
  const glm::vec3 colour{0.5F, 0.25F, 1.0F};
  CHECK(close(colour, colour));
  CHECK_FALSE(close({nothing, 0.25F, 1.0F}, colour));
  CHECK_FALSE(close(colour, {0.5F, nothing, 1.0F}));
  CHECK_FALSE(close({0.5F, 0.25F, endless}, {0.5F, 0.25F, endless}));
  CHECK_FALSE(close({0.6F, 0.25F, 1.0F}, colour));
}

TEST_CASE("What a surface is made of shows in how it is lit", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  // The sun low to one side, and the eye where a mirror would send its light.
  const glm::vec3 low_sun{2.0F, 0.0F, 1.0F};
  const glm::vec3 in_the_mirror = seen + glm::vec3{-2.0F, 0.0F, 1.0F};
  const glm::vec3 out_of_the_mirror = seen + glm::vec3{2.0F, 0.0F, 1.0F};
  const auto surface = [&](float metallic, float roughness, glm::vec3 eye) {
    Surface result{.metallic = metallic, .roughness = roughness, .eye = eye};
    result.sun.towards = low_sun;
    return result;
  };

  SECTION("a smooth surface has a small bright highlight, a rough one a broad dim one") {
    const float smooth_in = lit.draw(surface(0.0F, 0.2F, in_the_mirror)).g;
    const float rough_in = lit.draw(surface(0.0F, 0.9F, in_the_mirror)).g;
    CHECK(smooth_in > 2.0F * rough_in);
    // Away from the mirror's direction the smooth one has no highlight left,
    // and the two are the same colour to within a tenth.
    const float smooth_out = lit.draw(surface(0.0F, 0.2F, out_of_the_mirror)).g;
    const float rough_out = lit.draw(surface(0.0F, 0.9F, out_of_the_mirror)).g;
    CHECK(smooth_out < smooth_in);
    CHECK(std::abs(smooth_out - rough_out) < 0.1F * rough_out);
  }
  SECTION("a metal has a highlight in its own colour and nothing else") {
    const glm::vec3 metal = lit.draw(surface(1.0F, 0.3F, in_the_mirror));
    const glm::vec3 paint = lit.draw(surface(0.0F, 0.3F, in_the_mirror));
    // The surface is orange, and so is the metal's highlight; the paint's is
    // the sun's colour laid over orange, so it is nearer white.
    CHECK(metal.b / metal.r < paint.b / paint.r);
    // Out of the highlight and with no sky to reflect, a metal is nearly black.
    const glm::vec3 metal_out = lit.draw(surface(1.0F, 0.3F, out_of_the_mirror));
    const glm::vec3 paint_out = lit.draw(surface(0.0F, 0.3F, out_of_the_mirror));
    CHECK(metal_out.r < 0.1F * paint_out.r);
  }
  SECTION("a perfect mirror is still a number") {
    const glm::vec3 mirror = lit.draw(surface(1.0F, 0.0F, in_the_mirror));
    CHECK(std::isfinite(mirror.r));
    CHECK(mirror.r > 100.0F);
  }
  SECTION("a surface turned away from the sun gets only the sky's light") {
    Surface away;
    away.sun.towards = {1.0F, 0.0F, -1.0F};
    away.sun.ambient = {0.1F, 0.2F, 0.3F};
    Surface no_sun = away;
    no_sun.sun.colour = {0.0F, 0.0F, 0.0F};
    const glm::vec3 lit_away = lit.draw(away);
    CHECK(close(lit_away, lit.draw(no_sun)));
    CHECK(lit_away.b > 0.0F);
  }
  SECTION("what a surface gives off is added to what it reflects") {
    Surface lamp;
    const glm::vec3 unlit = lit.draw(lamp);
    lamp.emissive = {4.0F, 2.0F, 0.5F};
    CHECK(close(lit.draw(lamp), unlit + glm::vec3{4.0F, 2.0F, 0.5F}));
  }
  CHECK(device->validation_message_count() == 0);
}
