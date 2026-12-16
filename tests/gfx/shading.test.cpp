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
  // Dark surroundings unless a test says otherwise.
  Sun sun{
      .towards = {0.0F, 0.0F, 1.0F}, .colour = {2.0F, 1.5F, 1.0F}, .surroundings = Surroundings{}};
  glm::vec3 eye{0.0F, 0.0F, 5.0F};
  // Turns the surface, and the point of it that is looked at, to face another
  // way. The eye and the sun stay where they are.
  glm::mat4 turned{1.0F};

  [[nodiscard]] glm::vec3 seen() const;
  [[nodiscard]] glm::vec3 faces() const;
};

// Before it is turned, the surface lies in the plane z = 0.5 and faces +Z;
// this is the one point of it that is looked at.
constexpr glm::vec3 seen{0.0F, 0.0F, 0.5F};
constexpr glm::vec3 faces{0.0F, 0.0F, 1.0F};

glm::vec3 Surface::seen() const {
  return glm::vec3{turned * glm::vec4{::seen, 1.0F}};
}
glm::vec3 Surface::faces() const {
  return glm::normalize(glm::vec3{turned * glm::vec4{::faces, 0.0F}});
}

// A turn that takes +Z, the way the surface faces to begin with, to `towards`.
glm::mat4 facing(glm::vec3 towards) {
  const glm::vec3 to = glm::normalize(towards);
  const float cosine = glm::dot(faces, to);
  if (cosine > 0.9999F) {
    return glm::mat4{1.0F};
  }
  if (cosine < -0.9999F) {
    return glm::rotate(glm::mat4{1.0F}, pi, glm::vec3{0.0F, 1.0F, 0.0F});
  }
  return glm::rotate(glm::mat4{1.0F}, std::acos(cosine), glm::normalize(glm::cross(faces, to)));
}

// A sky as the shader has it, copied back from the GPU so that the reference
// below can read it in its own way.
struct SkySeen {
  MattLight matt{};
  std::vector<CubeImage> levels;

  explicit SkySeen(const SkyLight &sky) : matt{sky.numbers().matt} {
    for (std::uint32_t level = 0; level < sky.numbers().levels; ++level) {
      levels.push_back(sky.reflections().read_back(level));
    }
  }

  // The surroundings as a surface of this roughness shows them along
  // `direction`: from the blurred copy for that roughness, or blended from
  // the two it falls between.
  [[nodiscard]] glm::vec3 reflected(glm::vec3 direction, float roughness) const {
    const float level = std::clamp(roughness, 0.0F, 1.0F) * static_cast<float>(levels.size() - 1);
    const auto sharper = static_cast<std::size_t>(level);
    const std::size_t blurrier = std::min(sharper + 1, levels.size() - 1);
    return glm::mix(levels[sharper].towards(direction), levels[blurrier].towards(direction),
                    level - static_cast<float>(sharper));
  }
};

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
  // The sky made from the surroundings of the surface drawn last.
  Surroundings surroundings;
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
        sky{gpu, surroundings}, uniforms{gpu, *frame_layout, sky},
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

  // Under the surface's own surroundings, or under `other_sky` if one is
  // given, whatever the surface says.
  [[nodiscard]] glm::vec3 draw(const Surface &surface, const SkyLight *other_sky = nullptr) {
    // Every draw waits for the GPU to finish, so the sky can be changed here.
    if (other_sky == nullptr && surface.sun.surroundings != surroundings) {
      surroundings = surface.sun.surroundings;
      sky = SkyLight{*device, surroundings};
    }
    const SkyLight &lit_by = other_sky != nullptr ? *other_sky : sky;
    uniforms.show(lit_by);
    // The square the shader is given covers the screen as it is. Turning it
    // with the draw's matrix would take it off the screen, so the camera's
    // matrix turns it back: where it is drawn is unchanged, and where the
    // shader thinks it is in the world, and which way it faces, are turned.
    uniforms.write(
        FrameConstants::from({.view_projection = glm::inverse(surface.turned), .eye = surface.eye},
                             surface.sun, lit_by.numbers()));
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
      pipeline.push(commands, {.model = surface.turned,
                               .colour = glm::vec4{surface.base, 1.0F},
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
glm::vec3 expected(const Surface &surface, const SkySeen &sky) {
  const glm::vec3 n = surface.faces();
  const glm::vec3 v = glm::normalize(surface.eye - surface.seen());
  const glm::vec3 l = glm::normalize(surface.sun.towards);
  const glm::vec3 h = glm::normalize(l + v);
  const float roughness = std::max(surface.roughness, 0.089F);
  const float a2 = std::pow(roughness, 4.0F);
  const float n_l = glm::dot(n, l);
  const float n_v = std::abs(glm::dot(n, v));
  const float n_h = glm::dot(n, h);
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

  // The surroundings, by the "split sum" of "Real Shading in Unreal Engine 4"
  // (Karis, 2013): the light, added up ahead of time, times how much of a
  // glow from all round the material sends on. The second is the fitted curve
  // from "Physically Based Shading on Mobile", as three.js r150 writes it
  // (DFGApprox). The matt part takes the light gathered from the half of the
  // world the surface faces, the shiny part the surroundings along the
  // direction a mirror would show, blurred for the roughness as asked for,
  // without the lower limit the sun's highlight needs.
  const glm::vec4 r = roughness * glm::vec4{-1.0F, -0.0275F, -0.572F, 0.022F} +
                      glm::vec4{1.0F, 0.0425F, 1.04F, -0.04F};
  const float a004 = std::min(r.x * r.x, std::exp2(-9.28F * n_v)) * r.x + r.y;
  const glm::vec2 fab = glm::vec2{-1.04F, 1.04F} * a004 + glm::vec2{r.z, r.w};
  const glm::vec3 gathered = matt_light_on(sky.matt, n);
  const glm::vec3 mirrored = 2.0F * glm::dot(n, v) * n - v;
  const glm::vec3 seen_in_it = sky.reflected(mirrored, surface.roughness);
  const float dielectric_glow = 0.04F * fab.x + fab.y;
  const glm::vec3 dielectric =
      base * (1.0F - dielectric_glow) * gathered + dielectric_glow * seen_in_it;
  const glm::vec3 metal = (base * fab.x + fab.y) * seen_in_it;
  const glm::vec3 from_surroundings = glm::mix(dielectric, metal, surface.metallic);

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
          surface.sun.surroundings = Surroundings::even({0.1F, 0.2F, 0.3F});
          const glm::vec3 drawn = lit.draw(surface);
          const glm::vec3 wanted = expected(surface, SkySeen{lit.sky});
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

namespace {

// Twenty-four directions, four through each face of a cube, none along an
// axis or a diagonal. Each goes through the middle of a pixel of a cube map
// two pixels a side, and so between the pixels of every larger one and clear
// of the faces' edges: reading along it, the GPU and CubeImage::towards blend
// the same pixels. (At an edge they differ: the GPU blends with the next face.)
std::vector<glm::vec3> through_the_faces() {
  std::vector<glm::vec3> directions;
  for (std::size_t face = 0; face < CubeImage::faces; ++face) {
    for (const float v : {0.25F, 0.75F}) {
      for (const float u : {0.25F, 0.75F}) {
        directions.push_back(cube_direction(face, u, v));
      }
    }
  }
  return directions;
}

// A surface in which the eye sees, by reflection, what lies along `mirrored`.
// Looked at straight on, or from `tilt` of the way round to one side.
Surface showing(glm::vec3 mirrored, float tilt) {
  const glm::vec3 other =
      std::abs(mirrored.y) < 0.9F ? glm::vec3{0.0F, 1.0F, 0.0F} : glm::vec3{1.0F, 0.0F, 0.0F};
  const glm::vec3 sideways = glm::normalize(glm::cross(mirrored, other));
  const glm::vec3 towards_eye = glm::normalize(mirrored + tilt * sideways);
  // A mirror faces half way between what it shows and who it shows it to.
  Surface surface{.turned = facing(mirrored + towards_eye)};
  surface.eye = surface.seen() + 4.0F * towards_eye;
  return surface;
}

} // namespace

TEST_CASE("A mirror shows the part of the surroundings it should", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  // Surroundings that are a different colour in every direction, and nowhere
  // the same on two sides, so that a face read back to front or a direction
  // turned the wrong way cannot pass.
  const auto colour_of = [](glm::vec3 direction) {
    return glm::vec3{0.6F + 0.4F * direction.x, 0.5F + 0.3F * direction.y,
                     0.7F - 0.5F * direction.z};
  };
  const SkyLight coloured{*device, make_cube(16, colour_of), 1};
  const SkyLight white{*device, Surroundings::even(glm::vec3{1.0F})};
  const SkySeen seen_sky{coloured};

  for (const glm::vec3 mirrored : through_the_faces()) {
    for (const float tilt : {0.0F, 0.7F}) {
      Surface mirror = showing(mirrored, tilt);
      mirror.base = glm::vec3{1.0F};
      mirror.metallic = 1.0F;
      mirror.roughness = 0.0F;
      mirror.sun.colour = glm::vec3{0.0F};
      CAPTURE(mirrored.x, mirrored.y, mirrored.z, tilt);

      const glm::vec3 drawn = lit.draw(mirror, &coloured);
      // By the reference, which reads the same picture back from the GPU.
      CHECK(close(drawn, expected(mirror, seen_sky)));
      // And with no reference at all: whatever a white mirror at this angle
      // makes of white surroundings, it makes the same of these, in their
      // colour. Close and not exact, the picture being sixteen pixels a side.
      const glm::vec3 of_white = lit.draw(mirror, &white);
      const glm::vec3 wanted = of_white * colour_of(mirrored);
      CHECK(glm::distance(drawn, wanted) < 0.02F);
      CHECK(of_white.g > 0.5F);
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The mesh shader lights a surface from its surroundings by the split sum",
          "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  // A sky tipped over, so that its "up" is along none of the axes. Upright,
  // it would be the same all the way round, and of the nine shapes its matt
  // light is made of only those that vary with height would be put to work.
  // Bright at both ends and dark between, and brighter at one end than the
  // other, which no sky is, but which gives every one of the nine plenty to
  // describe.
  const Surroundings upright{
      .overhead = {1.0F, 0.9F, 0.8F}, .horizon = {0.05F, 0.05F, 0.1F}, .below = {0.5F, 0.6F, 0.9F}};
  // How large each of the nine numbers gets under either sky.
  std::array<float, 9> most{};
  // Tipped two ways in turn, because a sky leans least along one axis
  // whichever way it is tipped, and the shapes that vary along that axis then
  // have little to do.
  for (const glm::vec3 leans : {glm::vec3{1.0F, 2.0F, 3.0F}, glm::vec3{3.0F, 1.0F, 2.0F}}) {
    const glm::vec3 its_up = glm::normalize(leans);
    // Plain surroundings depend only on how high a direction points, so any
    // direction as high as this one is above the tipped horizon will do.
    const auto tipped = [&](glm::vec3 from) {
      const float height = std::clamp(glm::dot(from, its_up), -1.0F, 1.0F);
      return upright.towards({std::sqrt(1.0F - height * height), height, 0.0F});
    };
    const SkyLight sky{*device, make_cube(32, tipped), 5};
    const SkySeen seen_sky{sky};
    for (std::size_t i = 0; i < most.size(); ++i) {
      most[i] = std::max(most[i], glm::length(sky.numbers().matt[i]));
    }

    for (const glm::vec3 mirrored : through_the_faces()) {
      for (const float tilt : {0.0F, 0.7F}) {
        for (const float metallic : {0.0F, 1.0F}) {
          // On a blurred copy, between two, and off either end.
          for (const float roughness : {0.0F, 0.3F, 0.5F, 0.6F, 0.75F, 1.0F}) {
            Surface surface = showing(mirrored, tilt);
            surface.metallic = metallic;
            surface.roughness = roughness;
            surface.sun.towards = {0.3F, 1.0F, 0.2F};
            const glm::vec3 drawn = lit.draw(surface, &sky);
            const glm::vec3 wanted = expected(surface, seen_sky);
            INFO("mirrored " << mirrored.x << " " << mirrored.y << " " << mirrored.z << ", tilt "
                             << tilt << ", metallic " << metallic << ", roughness " << roughness);
            INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << wanted.r
                          << " " << wanted.g << " " << wanted.b);
            CHECK(close(drawn, wanted));
          }
        }
      }
    }
  }
  // All nine are at work: under one sky or the other, none is next to nothing.
  for (const float largest : most) {
    CHECK(largest > 0.03F);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("What is round a surface shows in how it is lit", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  // Blue above, brown below, and no sun.
  const Surroundings sky{
      .overhead = {0.1F, 0.3F, 0.9F}, .horizon = {0.5F, 0.5F, 0.5F}, .below = {0.3F, 0.2F, 0.1F}};
  const glm::vec3 up{0.0F, 1.0F, 0.0F};
  const auto looked_at = [&](glm::vec3 mirrored, float metallic, float roughness) {
    Surface surface = showing(mirrored, 0.0F);
    surface.base = glm::vec3{1.0F};
    surface.metallic = metallic;
    surface.roughness = roughness;
    surface.sun.colour = glm::vec3{0.0F};
    surface.sun.surroundings = sky;
    return lit.draw(surface);
  };

  SECTION("a mirror facing up is blue, and one facing down is brown") {
    const glm::vec3 sky_side = looked_at(up, 1.0F, 0.0F);
    const glm::vec3 ground_side = looked_at(-up, 1.0F, 0.0F);
    CHECK(sky_side.b > 2.0F * sky_side.r);
    CHECK(ground_side.r > 2.0F * ground_side.b);
  }
  SECTION("the rougher a metal, the less its two sides differ") {
    float difference = std::numeric_limits<float>::max();
    for (const float roughness : {0.0F, 0.25F, 0.5F, 0.75F, 1.0F}) {
      CAPTURE(roughness);
      const float now = looked_at(up, 1.0F, roughness).b - looked_at(-up, 1.0F, roughness).b;
      CHECK(now > 0.0F);
      CHECK(now < difference);
      difference = now;
    }
  }
  SECTION("a matt surface is lit by the side of the world it faces") {
    const glm::vec3 facing_up = looked_at(up, 0.0F, 1.0F);
    const glm::vec3 facing_down = looked_at(-up, 0.0F, 1.0F);
    CHECK(facing_up.b > facing_up.r);
    CHECK(facing_down.r > facing_down.b);
    // Gathered from a whole half of the world, so neither is as strong a
    // colour as straight up or straight down.
    CHECK(facing_up.b < sky.overhead.z);
    CHECK(facing_up.r > sky.overhead.x);
  }
  SECTION("a surface in the dark beside a bright light is black, not less") {
    // One small bright patch overhead and darkness elsewhere. Nine numbers
    // describe that badly, and to one side of the patch their sum dips below
    // nothing, which must not reach the picture.
    const SkyLight lamp{
        *device,
        make_cube(32, [](glm::vec3 from) { return glm::vec3{from.y > 0.95F ? 50.0F : 0.0F}; }), 1};
    for (const glm::vec3 faces_towards : through_the_faces()) {
      Surface surface = showing(faces_towards, 0.0F);
      surface.base = glm::vec3{1.0F};
      surface.sun.colour = glm::vec3{0.0F};
      const glm::vec3 drawn = lit.draw(surface, &lamp);
      CAPTURE(faces_towards.x, faces_towards.y, faces_towards.z);
      CHECK(drawn.r >= 0.0F);
      CHECK(drawn.g >= 0.0F);
      CHECK(drawn.b >= 0.0F);
    }
  }
  SECTION("with no light round it and no sun, a surface is black") {
    Surface surface;
    surface.sun.colour = glm::vec3{0.0F};
    CHECK(lit.draw(surface) == glm::vec3{0.0F});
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
    away.sun.surroundings = Surroundings::even({0.1F, 0.2F, 0.3F});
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
