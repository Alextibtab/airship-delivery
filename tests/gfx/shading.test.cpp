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
  // How strongly the material's picture of bumps is applied
  // (DrawConstants::material): none, unless a test has such a picture.
  float bumps = 0.0F;
  glm::vec3 emissive{0.0F};
  // Dark surroundings unless a test says otherwise.
  Sun sun{
      .towards = {0.0F, 0.0F, 1.0F}, .colour = {2.0F, 1.5F, 1.0F}, .surroundings = Surroundings{}};
  glm::vec3 eye{0.0F, 0.0F, 5.0F};
  // Turns the surface, and the point of it that is looked at, to face another
  // way. The eye and the sun stay where they are.
  glm::mat4 turned{1.0F};
  // For the reference only, which knows nothing of pictures: the way the
  // surface faces at the point looked at, in the world, once a picture of
  // bumps has tilted it. Nothing means the way the flat surface faces.
  std::optional<glm::vec3> tilted{};

  [[nodiscard]] glm::vec3 seen() const;
  [[nodiscard]] glm::vec3 faces() const;
  // The way the surface lies, whatever a picture of bumps makes of it.
  [[nodiscard]] glm::vec3 lies() const;
};

// Before it is turned, the surface lies in the plane z = 0.5 and faces +Z;
// this is the one point of it that is looked at.
constexpr glm::vec3 seen{0.0F, 0.0F, 0.5F};
constexpr glm::vec3 faces{0.0F, 0.0F, 1.0F};

glm::vec3 Surface::seen() const {
  return glm::vec3{turned * glm::vec4{::seen, 1.0F}};
}
glm::vec3 Surface::lies() const {
  return glm::normalize(glm::vec3{turned * glm::vec4{::faces, 0.0F}});
}
glm::vec3 Surface::faces() const {
  return tilted ? *tilted : lies();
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

  // Where on a cube a direction points: which face, and how far across it
  // and down it, each from 0 to 1. This is the GPU's rule for reading a cube
  // map (the Vulkan specification's "Cube Map Face Selection"), written out
  // here and not taken from cube_direction, which is the same rule backwards.
  struct Place {
    std::size_t face{};
    float u{};
    float v{};
  };
  [[nodiscard]] static Place place_of(glm::vec3 direction) {
    const glm::vec3 size = glm::abs(direction);
    const bool positive = [&] {
      if (size.x >= size.y && size.x >= size.z) {
        return direction.x > 0.0F;
      }
      return size.y >= size.z ? direction.y > 0.0F : direction.z > 0.0F;
    }();
    Place place;
    float a = 0.0F;
    float b = 0.0F;
    if (size.x >= size.y && size.x >= size.z) {
      place.face = positive ? 0 : 1;
      a = (positive ? -direction.z : direction.z) / size.x;
      b = -direction.y / size.x;
    } else if (size.y >= size.z) {
      place.face = positive ? 2 : 3;
      a = direction.x / size.y;
      b = (positive ? direction.z : -direction.z) / size.y;
    } else {
      place.face = positive ? 4 : 5;
      a = (positive ? direction.x : -direction.x) / size.z;
      b = -direction.y / size.z;
    }
    place.u = (a + 1.0F) / 2.0F;
    place.v = (b + 1.0F) / 2.0F;
    return place;
  }

  // One copy of the surroundings as the GPU reads it along `direction`:
  // blended from the four pixels round that point, by how near each is. Near
  // the edge of a face some of the four lie on the face next door, which is
  // what keeps the edges from showing. Such a pixel is found by carrying on
  // across this face's plane to where its middle would be and asking which
  // pixel of the cube lies that way. (CubeImage::towards stops at the edge
  // instead, which is a different answer over much of a small face.)
  [[nodiscard]] static glm::vec3 blended(const CubeImage &image, glm::vec3 direction) {
    const auto size = static_cast<float>(image.size);
    const auto last = static_cast<float>(image.size - 1);
    const Place place = place_of(direction);
    const float across = place.u * size - 0.5F;
    const float down = place.v * size - 0.5F;
    const float left = std::floor(across);
    const float top = std::floor(down);
    const auto pixel = [&](float x, float y) {
      Place at{.face = place.face, .u = (x + 0.5F) / size, .v = (y + 0.5F) / size};
      if (x < 0.0F || x > last || y < 0.0F || y > last) {
        at = place_of(cube_direction(at.face, at.u, at.v));
      }
      return image.at(at.face, static_cast<std::uint32_t>(std::clamp(at.u * size, 0.0F, last)),
                      static_cast<std::uint32_t>(std::clamp(at.v * size, 0.0F, last)));
    };
    return glm::mix(
        glm::mix(pixel(left, top), pixel(left + 1.0F, top), across - left),
        glm::mix(pixel(left, top + 1.0F), pixel(left + 1.0F, top + 1.0F), across - left),
        down - top);
  }

  // The surroundings as a surface of this roughness shows them along
  // `direction`: from the blurred copy for that roughness, or blended from
  // the two it falls between.
  [[nodiscard]] glm::vec3 reflected(glm::vec3 direction, float roughness) const {
    const float level = std::clamp(roughness, 0.0F, 1.0F) * static_cast<float>(levels.size() - 1);
    const auto sharper = static_cast<std::size_t>(level);
    const std::size_t blurrier = std::min(sharper + 1, levels.size() - 1);
    return glm::mix(blended(levels[sharper], direction), blended(levels[blurrier], direction),
                    level - static_cast<float>(sharper));
  }
};

// What a draw uses in place of the harness's own (Lit, below).
struct With {
  // Lights the surface, whatever surroundings the surface says it has.
  const SkyLight *sky = nullptr;
  // In place of the plain material, which is white pixels.
  const Material *material = nullptr;
  // In place of the square whose corners are all at the pictures' (0, 0).
  const Mesh *square = nullptr;
  // A model drawn in place of the square, with its own materials, colour and
  // numbers. Only how the surface is turned, what lights it and where the eye
  // is are then taken from the Surface. `pipelines` are what it is drawn with
  // (Lit::pipelines_for_a_model).
  const Model *model = nullptr;
  const std::array<Pipeline, look_count> *pipelines = nullptr;
  // What the frame applies every material's bumps by (View::bump_strength).
  float bump_strength = 1.0F;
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
  // The sun's map. Nothing is drawn to it, and a map nothing was drawn to
  // puts nothing in shadow.
  SunMap shadows;
  FrameUniforms uniforms;
  Mesh square;
  Image colour;
  Image depth;
  Buffer copy;

  explicit Lit(const Device &gpu)
      : device{&gpu}, frame_layout{create_frame_layout(gpu)},
        material_layout{create_material_layout(gpu)}, sampler{create_sampler(gpu)},
        pixel{gpu, white, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
        plain{gpu,
              *material_layout,
              {.base_colour = pixel, .metal_rough = pixel, .normal = pixel},
              *sampler},
        pipeline{gpu,
                 {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv"),
                  .target_format = format,
                  .frame_layout = *frame_layout,
                  .material_layout = *material_layout}},
        sky{gpu, surroundings},
        shadows{gpu,
                {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "shadow.spv"),
                 .pixels = 16,
                 .frame_layout = *frame_layout,
                 .material_layout = *material_layout}},
        uniforms{gpu, *frame_layout, sky, shadows.source()}, square{square_at(gpu, {0.0F, 0.0F})},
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

  // The square that is drawn, every corner of it at one place on the
  // material's pictures, so that the one pixel drawn reads them exactly
  // there. With no camera matrix, positions are the screen's own: x and y
  // from -1 to 1 cover it. The corners go anticlockwise as the screen sees
  // them, y pointing down, so that this is the surface's front.
  [[nodiscard]] static std::array<Vertex, 4>
  corners_at(std::array<float, 2> uv, std::array<float, 4> tangent = {1.0F, 0.0F, 0.0F, 1.0F}) {
    const auto corner = [&](float x, float y) {
      return Vertex{
          .position = {x, y, seen.z}, .colour = {1.0F, 1.0F, 1.0F}, .uv = uv, .tangent = tangent};
    };
    return {corner(-1.0F, -1.0F), corner(-1.0F, 1.0F), corner(1.0F, 1.0F), corner(1.0F, -1.0F)};
  }
  static constexpr std::array<std::uint32_t, 6> square_indices{0, 1, 2, 0, 2, 3};
  // The same square with its corners in the other order, which the GPU takes
  // for its back.
  static constexpr std::array<std::uint32_t, 6> back_indices{0, 2, 1, 0, 3, 2};
  [[nodiscard]] static Mesh square_at(const Device &gpu, std::array<float, 2> uv) {
    return Mesh{gpu, corners_at(uv), square_indices};
  }

  // A model asks for a pipeline for each Look. The ones it is given here all
  // light surfaces, which is the only look these tests draw.
  [[nodiscard]] std::array<Pipeline, look_count> pipelines_for_a_model() const {
    const auto another = [&] {
      return Pipeline{
          *device,
          {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv"),
           .target_format = format,
           .frame_layout = *frame_layout,
           .material_layout = *material_layout}};
    };
    return {another(), another(), another()};
  }

  // Under the surface's own surroundings unless `with` gives a sky.
  [[nodiscard]] glm::vec3 draw(const Surface &surface, const With &with = {}) {
    // Every draw waits for the GPU to finish, so the sky can be changed here.
    if (with.sky == nullptr && surface.sun.surroundings != surroundings) {
      surroundings = surface.sun.surroundings;
      sky = SkyLight{*device, surroundings};
    }
    const SkyLight &lit_by = with.sky != nullptr ? *with.sky : sky;
    uniforms.show(lit_by);
    // The square the shader is given covers the screen as it is. Turning it
    // with the draw's matrix would take it off the screen, so the camera's
    // matrix turns it back: where it is drawn is unchanged, and where the
    // shader thinks it is in the world, and which way it faces, are turned.
    uniforms.write(FrameConstants::from({.view_projection = glm::inverse(surface.turned),
                                         .eye = surface.eye,
                                         .bump_strength = with.bump_strength},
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
      if (with.model != nullptr) {
        // Told that some other look is bound, the model binds its own
        // pipeline for this one, as it would in the middle of a scene.
        Look bound = Look::Rings;
        with.model->draw(commands, *with.pipelines, bound, surface.turned);
      } else {
        pipeline.push(commands,
                      {.model = surface.turned,
                       .colour = glm::vec4{surface.base, 1.0F},
                       .material = {surface.metallic, surface.roughness, surface.bumps, 0.0F},
                       .emissive = glm::vec4{surface.emissive, 0.0F}});
        (with.material != nullptr ? *with.material : plain).bind(commands, pipeline.layout());
        (with.square != nullptr ? *with.square : square).draw(commands);
      }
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
  const glm::vec3 base = surface.base;

  // A picture of bumps can tilt a surface until a mirror in it would show
  // what is behind the surface itself. What is mirrored then goes by a
  // normal turned back towards the surface as it lies, until the mirrored
  // direction clears it (Cycles' ensure_valid_specular_reflection). The
  // shader works the turn out in one step; here it is found by halving, so
  // that a slip in the algebra shows. The matt light goes by the tilted
  // normal as it is.
  //
  // The side of the surface that counts is the one the tilted surface is on:
  // seen from behind, both turn round. And an eye that is behind that side
  // of the surface, as it can be at the rim of a curved mesh, is taken to be
  // level with it: the surface is tipped towards the eye until it is.
  const glm::dvec3 eye{v};
  const glm::dvec3 lies = [&] {
    const glm::dvec3 sided{glm::dot(surface.lies(), n) < 0.0F ? -surface.lies() : surface.lies()};
    const double behind = glm::dot(sided, eye);
    return behind < 0.0 ? glm::normalize(sided - behind * eye) : sided;
  }();
  glm::vec3 s = n;
  if (surface.tilted) {
    const glm::dvec3 tilted{n};
    const auto height = [&](const glm::dvec3 &normal) {
      return glm::dot(2.0 * glm::dot(normal, eye) * normal - eye, lies);
    };
    const double clear = std::min(0.9 * std::max(glm::dot(eye, lies), 0.0), 0.01);
    const glm::dvec3 across = tilted - glm::dot(tilted, lies) * lies;
    if (height(tilted) < clear && glm::length(across) > 1e-6) {
      const glm::dvec3 sideways = glm::normalize(across);
      const auto at = [&](double angle) {
        return std::cos(angle) * lies + std::sin(angle) * sideways;
      };
      double least = 0.0;
      double most = std::acos(std::clamp(glm::dot(tilted, lies), -1.0, 1.0));
      for (int step = 0; step < 60; ++step) {
        const double middle = 0.5 * (least + most);
        (height(at(middle)) >= clear ? least : most) = middle;
      }
      s = glm::vec3{at(least)};
    }
  }
  const float n_l = glm::dot(n, l);
  const float s_l = glm::dot(s, l);
  const float s_v = std::abs(glm::dot(s, v));
  const float s_h = glm::dot(s, h);
  // A rough surface mirrors a spread of directions, and a tilted one keeps
  // only the part of the spread that clears the surface as it lies. A facet
  // that leans by an angle turns what it mirrors by twice that, so the part
  // above a plane is the facets that lean towards it by less than half the
  // mirrored direction's angle above it. Of GGX's facets, with the roughness
  // squared for a width, the share that lean less than an angle one way is
  //     1/2 + 1/2 sin(atan(tan(angle) / width)).
  // The blurred copy of the surroundings was made for a surface that faces
  // the way the turned-back normal does, so what is kept is the share above
  // the surface over the share above that normal's own plane.
  float kept = 1.0F;
  if (surface.tilted) {
    const double width = std::pow(std::clamp(static_cast<double>(surface.roughness), 0.0, 1.0), 2);
    const glm::dvec3 shiny{s};
    const glm::dvec3 shown = 2.0 * glm::dot(shiny, eye) * shiny - eye;
    const auto above = [&](const glm::dvec3 &plane) {
      const double half = 0.5 * std::asin(std::clamp(glm::dot(shown, plane), -1.0, 1.0));
      return 0.5 + 0.5 * std::sin(std::atan2(std::tan(half), width));
    };
    kept = static_cast<float>(std::clamp(above(lies) / above(shiny), 0.0, 1.0));
  }

  // The specular part times the cosine of its own normal, and the diffuse
  // part times the cosine of its own.
  float specular = 0.0F;
  if (s_l > 0.0F) {
    const float d = a2 / (pi * std::pow(s_h * s_h * (a2 - 1.0F) + 1.0F, 2.0F));
    const float vis = 1.0F / (2.0F * (s_v * std::sqrt(a2 + (1.0F - a2) * s_l * s_l) +
                                      s_l * std::sqrt(a2 + (1.0F - a2) * s_v * s_v)));
    specular = d * vis * s_l;
  }
  const float fresnel_w = std::pow(1.0F - std::abs(glm::dot(v, h)), 5.0F);
  const glm::vec3 diffuse = base / pi * std::max(n_l, 0.0F);
  const float dielectric_fresnel = 0.04F + (1.0F - 0.04F) * fresnel_w;
  const glm::vec3 dielectric_sun = glm::mix(diffuse, glm::vec3{specular}, dielectric_fresnel);
  const glm::vec3 metal_sun = (base + (1.0F - base) * fresnel_w) * specular;
  // Sun::colour is the light on a white surface that faces the sun, which is
  // the light arriving divided by pi.
  const glm::vec3 from_sun =
      glm::mix(dielectric_sun, metal_sun, surface.metallic) * (pi * surface.sun.colour);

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
  const float a004 = std::min(r.x * r.x, std::exp2(-9.28F * s_v)) * r.x + r.y;
  const glm::vec2 fab = glm::vec2{-1.04F, 1.04F} * a004 + glm::vec2{r.z, r.w};
  const glm::vec3 gathered = matt_light_on(sky.matt, n);
  const glm::vec3 mirrored = 2.0F * glm::dot(s, v) * s - v;
  const glm::vec3 seen_in_it = sky.reflected(mirrored, surface.roughness) * kept;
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

      const glm::vec3 drawn = lit.draw(mirror, {.sky = &coloured});
      // By the reference, which reads the same picture back from the GPU.
      CHECK(close(drawn, expected(mirror, seen_sky)));
      // And with no reference at all: whatever a white mirror at this angle
      // makes of white surroundings, it makes the same of these, in their
      // colour. Close and not exact, the picture being sixteen pixels a side.
      const glm::vec3 of_white = lit.draw(mirror, {.sky = &white});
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
            const glm::vec3 drawn = lit.draw(surface, {.sky = &sky});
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
      const glm::vec3 drawn = lit.draw(surface, {.sky = &lamp});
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

namespace {

// A material with a picture of what the surface is made of, and a white
// pixel for its colour.
struct MadeOf {
  Texture numbers;
  Material material;

  // `pixels` holds four bytes for each pixel, row after row from the top:
  // anything, how rough, how metallic, anything.
  MadeOf(const Lit &lit, std::span<const std::byte> pixels, vk::Extent2D extent)
      : numbers{*lit.device, pixels, {.extent = extent, .colour_space = ColourSpace::Linear}},
        material{*lit.device,
                 *lit.material_layout,
                 {.base_colour = lit.pixel, .metal_rough = numbers, .normal = lit.pixel},
                 *lit.sampler} {}
};

// A surface on which both numbers show: coloured, so that metal looks unlike
// paint; seen from one side with the sun low on the other, so that there is a
// highlight for roughness to spread; and under a sky of three colours, so
// that roughness also decides how blurred the reflection is.
Surface made_of(float metallic, float roughness) {
  Surface surface;
  surface.base = {0.9F, 0.5F, 0.2F};
  surface.metallic = metallic;
  surface.roughness = roughness;
  surface.eye = {3.0F, 0.0F, 2.0F};
  surface.sun.towards = {-3.0F, 0.0F, 1.5F};
  surface.sun.surroundings = {
      .overhead = {0.1F, 0.3F, 0.9F}, .horizon = {0.8F, 0.8F, 0.7F}, .below = {0.3F, 0.2F, 0.1F}};
  return surface;
}

float as_number(std::byte stored) {
  return static_cast<float>(std::to_integer<int>(stored)) / 255.0F;
}

// A material with a picture of bumps, and a white pixel for its others.
struct Bumps {
  Texture picture;
  Material material;

  // One pixel: how far the surface leans along the tangent, along the third
  // direction, and how much it faces straight out, each from 0 for -1 to 255
  // for 1; then anything.
  Bumps(const Lit &lit, std::span<const std::byte> pixel)
      : picture{*lit.device,
                pixel,
                {.extent = {.width = 1, .height = 1}, .colour_space = ColourSpace::Linear}},
        material{*lit.device,
                 *lit.material_layout,
                 {.base_colour = lit.pixel, .metal_rough = lit.pixel, .normal = picture},
                 *lit.sampler} {}
};

// The way the harness's square faces in the world once a pixel of a picture
// of bumps has tilted it, worked out from what the glTF 2.0 specification
// says the numbers mean (section 3.9.3 for the picture and its strength,
// 3.7.2.1 for the tangent and the third direction) and not from the shader.
glm::vec3 tilted_by(std::span<const std::byte> pixel, float strength, std::array<float, 4> tangent,
                    const glm::mat4 &turned) {
  const glm::vec3 normal = faces;
  // A tangent need not be at right angles to the normal when it arrives.
  const glm::vec3 given{tangent[0], tangent[1], tangent[2]};
  const glm::vec3 t = glm::normalize(given - normal * glm::dot(normal, given));
  const glm::vec3 bitangent = glm::cross(normal, t) * tangent[3];
  const glm::vec3 stored{as_number(pixel[0]), as_number(pixel[1]), as_number(pixel[2])};
  const glm::vec3 scaled = (stored * 2.0F - 1.0F) * glm::vec3{strength, strength, 1.0F};
  const glm::vec3 on_the_mesh =
      glm::normalize(scaled.x * t + scaled.y * bitangent + scaled.z * normal);
  // None of the tests' matrices stretches, so a direction is turned by the
  // matrix as it is.
  return glm::normalize(glm::mat3{turned} * on_the_mesh);
}

} // namespace

TEST_CASE("A picture says how metallic and how rough each place on a surface is",
          "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};

  SECTION("each number is the draw's own times the picture's") {
    // How rough and how metallic, as bytes. No pair has the two the same, so
    // that reading them the wrong way round cannot pass, and 128 and 64 are
    // there because a half and a quarter are what a picture read as colours
    // would turn into about a fifth and a twentieth.
    const std::array<std::array<std::byte, 2>, 5> pictures{{
        {std::byte{255}, std::byte{0}},
        {std::byte{128}, std::byte{255}},
        {std::byte{64}, std::byte{191}},
        {std::byte{0}, std::byte{128}},
        {std::byte{230}, std::byte{64}},
    }};
    for (const auto &[rough, metal] : pictures) {
      // Red and alpha hold numbers that would be noticed if they were read.
      const std::array pixel{std::byte{37}, rough, metal, std::byte{11}};
      const MadeOf made{lit, pixel, {.width = 1, .height = 1}};
      for (const auto &[metallic, roughness] :
           {std::pair{1.0F, 1.0F}, std::pair{0.5F, 0.8F}, std::pair{0.0F, 0.3F}}) {
        const glm::vec3 drawn =
            lit.draw(made_of(metallic, roughness), {.material = &made.material});
        // The reference knows nothing of pictures: it is given the numbers
        // the surface should end up with.
        const glm::vec3 wanted = expected(
            made_of(metallic * as_number(metal), roughness * as_number(rough)), SkySeen{lit.sky});
        CAPTURE(std::to_integer<int>(rough), std::to_integer<int>(metal), metallic, roughness);
        INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << wanted.r
                      << " " << wanted.g << " " << wanted.b);
        CHECK(close(drawn, wanted));
      }
    }
  }
  SECTION("the picture's red and alpha are not read") {
    const std::array none{std::byte{0}, std::byte{128}, std::byte{64}, std::byte{0}};
    const std::array full{std::byte{255}, std::byte{128}, std::byte{64}, std::byte{255}};
    const MadeOf without{lit, none, {.width = 1, .height = 1}};
    const MadeOf with{lit, full, {.width = 1, .height = 1}};
    CHECK(lit.draw(made_of(1.0F, 1.0F), {.material = &without.material}) ==
          lit.draw(made_of(1.0F, 1.0F), {.material = &with.material}));
  }
  SECTION("it is read at the mesh's own place on it") {
    // Four pixels, two by two, each a different surface: top left, top
    // right, bottom left, bottom right.
    const std::array four{
        std::byte{0}, std::byte{255}, std::byte{0},   std::byte{0},
        std::byte{0}, std::byte{128}, std::byte{255}, std::byte{0},
        std::byte{0}, std::byte{64},  std::byte{128}, std::byte{0},
        std::byte{0}, std::byte{200}, std::byte{64},  std::byte{0},
    };
    const MadeOf made{lit, four, {.width = 2, .height = 2}};
    for (const std::size_t down : {0U, 1U}) {
      for (const std::size_t across : {0U, 1U}) {
        // The middle of a pixel, where blending with its neighbours leaves
        // it as it is.
        const Mesh square = Lit::square_at(*device, {0.25F + 0.5F * static_cast<float>(across),
                                                     0.25F + 0.5F * static_cast<float>(down)});
        const std::size_t pixel = 4 * (2 * down + across);
        const glm::vec3 drawn =
            lit.draw(made_of(1.0F, 1.0F), {.material = &made.material, .square = &square});
        const glm::vec3 wanted = expected(
            made_of(as_number(four[pixel + 2]), as_number(four[pixel + 1])), SkySeen{lit.sky});
        CAPTURE(across, down);
        INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << wanted.r
                      << " " << wanted.g << " " << wanted.b);
        CHECK(close(drawn, wanted));
      }
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A model draws each of its meshes with that mesh's own pictures", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  const std::array<Pipeline, look_count> pipelines = lit.pipelines_for_a_model();
  const ModelSurroundings shared{.material_layout = *lit.material_layout,
                                 .sampler = *lit.sampler,
                                 .white = &lit.pixel,
                                 .plain = &lit.plain};

  // One pixel each. The colour is made of bytes that mean the same whether
  // read as colours or as numbers, so that only the pictures of numbers say
  // anything about how they were read.
  const std::array yellow{std::byte{255}, std::byte{255}, std::byte{0}, std::byte{255}};
  const std::array half_rough_metal{std::byte{0}, std::byte{128}, std::byte{255}, std::byte{0}};
  const std::array smooth_part_metal{std::byte{0}, std::byte{64}, std::byte{128}, std::byte{0}};
  const std::array leaning_along{std::byte{200}, std::byte{128}, std::byte{220}, std::byte{0}};
  const std::array leaning_across{std::byte{128}, std::byte{60}, std::byte{230}, std::byte{0}};
  const vk::Extent2D one{.width = 1, .height = 1};

  // Every mesh is the same square, and differs in which pictures it has:
  // ways of having or lacking each, and two different pictures of each kind
  // of numbers, so that a mesh given another's material cannot pass.
  struct Has {
    std::optional<std::size_t> colour{};
    std::optional<std::size_t> numbers{};
    std::optional<std::size_t> bumps{};
  };
  const std::array<Has, 10> meshes{{
      {},
      {.colour = 0},
      {.numbers = 1},
      {.colour = 0, .numbers = 1},
      {.numbers = 2},
      {.colour = 0, .numbers = 2},
      {.bumps = 3},
      {.colour = 0, .numbers = 1, .bumps = 3},
      {.numbers = 1, .bumps = 4},
      {.colour = 0, .numbers = 2, .bumps = 4},
  }};
  ModelSource source;
  source.textures = {
      TextureSource{.extent = one, .pixels = yellow},
      TextureSource{.extent = one, .pixels = half_rough_metal, .colour_space = ColourSpace::Linear},
      TextureSource{
          .extent = one, .pixels = smooth_part_metal, .colour_space = ColourSpace::Linear},
      TextureSource{.extent = one, .pixels = leaning_along, .colour_space = ColourSpace::Linear},
      TextureSource{.extent = one, .pixels = leaning_across, .colour_space = ColourSpace::Linear},
  };
  const auto corners = Lit::corners_at({0.0F, 0.0F});
  for (const Has &has : meshes) {
    source.meshes.push_back({
        .vertices = {corners.begin(), corners.end()},
        .indices = {Lit::square_indices.begin(), Lit::square_indices.end()},
        .colour = {0.9F, 0.5F, 0.2F, 1.0F},
        .texture = has.colour,
        .metallic = 0.8F,
        .roughness = 0.9F,
        .metal_rough_texture = has.numbers,
        .normal_texture = has.bumps,
        // Every mesh says this. Those with no picture of bumps must be
        // drawn flat all the same.
        .normal_scale = 0.75F,
    });
  }

  for (std::size_t mesh = 0; mesh < meshes.size(); ++mesh) {
    // The whole model each time, with one mesh placed: the others are there
    // to be mixed up with.
    source.parts = {{.mesh = mesh}};
    const Model model{*device, source, shared};
    CHECK(model.material_count() == 9);

    const glm::vec3 drawn =
        lit.draw(made_of(0.0F, 0.0F), {.model = &model, .pipelines = &pipelines});
    const std::span<const std::byte> numbers = meshes[mesh].numbers
                                                   ? source.textures[*meshes[mesh].numbers].pixels
                                                   : std::span<const std::byte>{Lit::white};
    Surface wanted = made_of(0.8F * as_number(numbers[2]), 0.9F * as_number(numbers[1]));
    wanted.base = glm::vec3{0.9F, 0.5F, 0.2F} *
                  (meshes[mesh].colour ? glm::vec3{1.0F, 1.0F, 0.0F} : glm::vec3{1.0F});
    if (const std::optional<std::size_t> bumps = meshes[mesh].bumps) {
      wanted.tilted =
          tilted_by(source.textures[*bumps].pixels, 0.75F, corners.front().tangent, wanted.turned);
    }
    const glm::vec3 reference = expected(wanted, SkySeen{lit.sky});
    CAPTURE(mesh);
    INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << reference.r
                  << " " << reference.g << " " << reference.b);
    CHECK(close(drawn, reference));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A picture of bumps tilts the way each place on a surface faces", "[gfx][shading]") {
  const auto device = open_device({.validation = Validation::Required});
  Lit lit{*device};
  const auto compared = [&](const Surface &drawn_as, const Surface &wanted_as, const With &with) {
    const glm::vec3 drawn = lit.draw(drawn_as, with);
    const glm::vec3 wanted = expected(wanted_as, SkySeen{lit.sky});
    // Unscoped, so that it is still there when the check that called this
    // fails.
    UNSCOPED_INFO("drawn " << drawn.r << " " << drawn.g << " " << drawn.b << ", wanted " << wanted.r
                           << " " << wanted.g << " " << wanted.b);
    return close(drawn, wanted);
  };
  // Two surfaces, each of which shows a tilt in its own way, both under a sky
  // of three colours. The first is part metal and fairly smooth, so the
  // sun's highlight moves and the reflection is of another part of the sky.
  // The second is matt, where the light gathered depends on which way the
  // surface faces.
  const auto surface = [](bool matt, float strength, const glm::mat4 &turned = glm::mat4{1.0F}) {
    Surface result = matt ? made_of(0.0F, 1.0F) : made_of(0.3F, 0.5F);
    result.bumps = strength;
    result.turned = turned;
    return result;
  };
  using Pixel = std::array<std::byte, 4>;
  using Tangent = std::array<float, 4>;

  SECTION("as the picture's numbers say, whichever way the tangent runs") {
    const std::array<Pixel, 4> pixels{{
        // Flat, or as near as a byte comes to a half.
        {std::byte{128}, std::byte{128}, std::byte{255}, std::byte{0}},
        {std::byte{200}, std::byte{128}, std::byte{220}, std::byte{0}},
        {std::byte{128}, std::byte{60}, std::byte{230}, std::byte{0}},
        {std::byte{90}, std::byte{190}, std::byte{200}, std::byte{255}},
    }};
    const std::array<Tangent, 5> tangents{{
        {1.0F, 0.0F, 0.0F, 1.0F},
        // The picture laid on mirrored.
        {1.0F, 0.0F, 0.0F, -1.0F},
        {0.0F, 1.0F, 0.0F, 1.0F},
        {0.6F, -0.8F, 0.0F, -1.0F},
        // Not at right angles to the normal, as one blended across a curved
        // triangle is not.
        {0.8F, 0.0F, 0.6F, 1.0F},
    }};
    for (const Tangent &tangent : tangents) {
      const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::square_indices};
      for (const Pixel &pixel : pixels) {
        const Bumps bumps{lit, pixel};
        for (const float strength : {1.0F, 0.5F, 2.0F}) {
          for (const glm::mat4 &turned : {glm::mat4{1.0F}, facing({1.0F, 2.0F, 3.0F})}) {
            for (const bool matt : {false, true}) {
              Surface wanted = surface(matt, 0.0F, turned);
              wanted.tilted = tilted_by(pixel, strength, tangent, turned);
              CAPTURE(tangent[0], tangent[1], tangent[2], tangent[3], strength, matt,
                      std::to_integer<int>(pixel[0]), std::to_integer<int>(pixel[1]),
                      std::to_integer<int>(pixel[2]), turned[0][0]);
              CHECK(compared(surface(matt, strength, turned), wanted,
                             {.material = &bumps.material, .square = &square}));
            }
          }
        }
      }
    }
  }
  SECTION("and what a surface mirrors never comes from behind the surface itself") {
    using Strengths = std::initializer_list<float>;
    const Pixel leaning{std::byte{200}, std::byte{128}, std::byte{220}, std::byte{0}};
    // How far the picture tilts the surface: the cosine of the angle.
    const auto cosine_of = [](const Pixel &pixel, float strength) {
      const glm::vec2 lean =
          strength * (glm::vec2{as_number(pixel[0]), as_number(pixel[1])} * 2.0F - 1.0F);
      const float out = as_number(pixel[2]) * 2.0F - 1.0F;
      return out / std::sqrt(glm::dot(lean, lean) + out * out);
    };

    // What it mirrors. A white mirror with no sun, straight in front of the
    // eye, under surroundings that are a different colour in every
    // direction. Tilted by more than 45 degrees it would mirror something
    // behind itself; instead the direction stops just above the surface, in
    // the direction of the tilt, and stays there however much further the
    // picture tilts it. So two tilts past the limit are drawn alike, which
    // they would not be if the surroundings were read where each points,
    // and a tilt short of it is drawn as something else.
    const SkyLight coloured{*device,
                            make_cube(16,
                                      [](glm::vec3 direction) {
                                        return glm::vec3{0.6F + 0.4F * direction.x,
                                                         0.5F + 0.3F * direction.y,
                                                         0.7F - 0.5F * direction.z};
                                      }),
                            1};
    const SkyLight white{*device, Surroundings::even(glm::vec3{1.0F})};
    const auto white_mirror = [](float strength) {
      Surface result = made_of(1.0F, 0.0F);
      result.base = glm::vec3{1.0F};
      result.bumps = strength;
      result.eye = {0.0F, 0.0F, 5.0F};
      result.sun.colour = glm::vec3{0.0F};
      return result;
    };
    for (const Tangent &tangent :
         {Tangent{1.0F, 0.0F, 0.0F, 1.0F}, Tangent{0.6F, -0.8F, 0.0F, -1.0F}}) {
      CAPTURE(tangent[0], tangent[1]);
      const Bumps bumps{lit, leaning};
      const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::square_indices};
      const auto drawn = [&](float strength) {
        return lit.draw(white_mirror(strength),
                        {.sky = &coloured, .material = &bumps.material, .square = &square});
      };
      // 38, 58, 72 and 88 degrees.
      REQUIRE(cosine_of(leaning, 1.0F) > 0.75F);
      REQUIRE(cosine_of(leaning, 2.0F) < 0.6F);
      const glm::vec3 at_the_limit = drawn(30.0F);
      CHECK(close(drawn(2.0F), at_the_limit));
      CHECK(close(drawn(4.0F), at_the_limit));
      CHECK_FALSE(close(drawn(1.0F), at_the_limit));
      // And it is the surroundings just above the surface, the way the
      // picture leans it: red leans it along the tangent. Whatever a white
      // mirror at this angle makes of white surroundings, it makes the same
      // of these, in their colour. (A mirror has no spread to lose a part
      // of.)
      const glm::vec3 of_white = lit.draw(
          white_mirror(30.0F), {.sky = &white, .material = &bumps.material, .square = &square});
      const glm::vec3 along = glm::normalize(glm::vec3{tangent[0], tangent[1], 0.0F});
      const glm::vec3 shown = SkySeen{coloured}.reflected(
          glm::normalize(std::sqrt(1.0F - 0.01F * 0.01F) * along + glm::vec3{0.0F, 0.0F, 0.01F}),
          0.0F);
      CHECK(close(at_the_limit, of_white * shown));
    }

    // How much of it. A rough surface mirrors a spread of directions, and
    // the part of the spread that would come through the surface is left
    // out. Under surroundings of one colour, with no sun, a metal at a
    // roughness of 1 sends on the same share of them whichever way it faces
    // (the fitted curve for the share has no angle left in it), so the light
    // from a tilted surface over the light from a flat one is the part kept,
    // and nothing else.
    //
    // At a roughness of 1 the facets lean every way alike, and of those the
    // share that lean less than an angle one way is 1/2 + 1/2 sin(angle). A
    // facet turns what it mirrors by twice its lean, so the share of the
    // spread above a plane is that of half the mirrored direction's angle
    // above the plane. The copy of the surroundings that is read was blurred
    // for a surface facing the way the normal does, so the part kept is the
    // share above the surface over the share above the normal's own plane.
    //
    // With the eye straight in front, a surface tilted by an angle mirrors a
    // direction cos(2 angle) above the surface, which is 2 cos(angle)^2 - 1,
    // and cos(angle) above its own plane. Past the limit the normal is
    // turned back until the first is a hundredth, and then the cosine of
    // its own tilt is that of half the angle between the eye and what it
    // mirrors: the root of (1 + 0.01) / 2.
    const auto rough_metal = [](float strength) {
      Surface result = made_of(1.0F, 1.0F);
      result.bumps = strength;
      result.eye = {0.0F, 0.0F, 5.0F};
      result.sun.colour = glm::vec3{0.0F};
      result.sun.surroundings = Surroundings::even(glm::vec3{0.9F, 0.7F, 0.5F});
      return result;
    };
    const auto above = [](float height) {
      return 0.5F + 0.5F * std::sin(0.5F * std::asin(height));
    };
    const auto past_the_limit = [&](const Pixel &pixel, float strength) {
      const float cosine = cosine_of(pixel, strength);
      return 2.0F * cosine * cosine - 1.0F < 0.01F;
    };
    const auto kept_by = [&](const Pixel &pixel, float strength) {
      const float cosine = cosine_of(pixel, strength);
      return past_the_limit(pixel, strength) ? above(0.01F) / above(std::sqrt(0.5F * 1.01F))
                                             : above(2.0F * cosine * cosine - 1.0F) / above(cosine);
    };
    const glm::vec3 flat = lit.draw(rough_metal(0.0F));
    REQUIRE(flat.r > 0.1F);
    int turned = 0;
    for (const Pixel &pixel :
         {leaning, Pixel{std::byte{128}, std::byte{40}, std::byte{200}, std::byte{0}},
          Pixel{std::byte{70}, std::byte{180}, std::byte{240}, std::byte{0}}}) {
      const Bumps bumps{lit, pixel};
      for (const Tangent &tangent :
           {Tangent{1.0F, 0.0F, 0.0F, 1.0F}, Tangent{0.6F, -0.8F, 0.0F, -1.0F}}) {
        const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::square_indices};
        for (const float strength : Strengths{0.5F, 1.0F, 1.5F, 2.0F, 4.0F, 30.0F}) {
          const float kept = kept_by(pixel, strength);
          turned += past_the_limit(pixel, strength) ? 1 : 0;
          CAPTURE(std::to_integer<int>(pixel[0]), std::to_integer<int>(pixel[1]), tangent[0],
                  strength, kept);
          const glm::vec3 drawn =
              lit.draw(rough_metal(strength), {.material = &bumps.material, .square = &square});
          CHECK(close(drawn, flat * kept));
          // Whatever the tilt, nothing goes dark: no less than a half is
          // ever kept, since a direction along the surface has half its
          // spread above it.
          CHECK(drawn.r > 0.5F * flat.r);
        }
      }
    }
    // Enough of them were tilted far enough to tell.
    CHECK(turned >= 12);
    // Seen from behind, the back of the surface is the side that counts, and
    // the same tilt keeps the same part. (The square with its corners the
    // other way round is how the GPU sees one looked at from behind, and the
    // eye is put behind it to match.)
    const Bumps bumps{lit, leaning};
    const Mesh back{*device, Lit::corners_at({0.0F, 0.0F}, {1.0F, 0.0F, 0.0F, 1.0F}),
                    Lit::back_indices};
    for (const float strength : Strengths{1.0F, 2.0F, 4.0F}) {
      CAPTURE(strength);
      Surface behind = rough_metal(strength);
      behind.eye = {0.0F, 0.0F, -5.0F};
      CHECK(close(lit.draw(behind, {.material = &bumps.material, .square = &back}),
                  flat * kept_by(leaning, strength)));
    }
    // The numbers themselves: a surface the picture does not tilt keeps
    // everything, and one turned back keeps 0.5025 / 0.6925.
    CHECK(kept_by(leaning, 0.0F) == 1.0F);
    CHECK(std::abs(kept_by(leaning, 30.0F) - 0.7256F) < 0.0005F);

    // An eye behind the surface that can still see it. At the rim of a
    // curved mesh the blended normal leans past the camera while the
    // triangle still faces it; here the eye is put below a square that is
    // drawn facing the screen whatever the eye. The surface is taken to be
    // tipped until the eye is level with it, and the rules go on from there:
    // the same as the reference, for pictures that lean towards the eye and
    // away from it.
    const Mesh level{*device, Lit::corners_at({0.0F, 0.0F}, {1.0F, 0.0F, 0.0F, 1.0F}),
                     Lit::square_indices};
    // The two surfaces of the other sections, and a rough metal, which is
    // nearly all reflection of the surroundings and shows how much is kept.
    const auto one_of = [&](int which, float strength) {
      Surface result = which == 2 ? made_of(1.0F, 1.0F) : surface(which == 1, strength);
      result.bumps = strength;
      return result;
    };
    const auto as_the_reference = [&](const Pixel &pixel, glm::vec3 eye) {
      const Bumps under{lit, pixel};
      bool alike = true;
      for (const float strength : Strengths{1.0F, 4.0F, 30.0F}) {
        for (const int which : {0, 1, 2}) {
          Surface drawn = one_of(which, strength);
          drawn.eye = eye;
          Surface wanted = one_of(which, 0.0F);
          wanted.eye = eye;
          wanted.tilted = tilted_by(pixel, strength, {1.0F, 0.0F, 0.0F, 1.0F}, glm::mat4{1.0F});
          UNSCOPED_INFO("strength " << strength << ", surface " << which);
          alike = compared(drawn, wanted, {.material = &under.material, .square = &level}) && alike;
        }
      }
      return alike;
    };
    // The eye is on the sun's side: opposite the sun, the direction half
    // way between the two, which the highlight goes by, is the difference
    // of two nearly equal numbers and no fair thing to compare.
    const Pixel towards{std::byte{56}, std::byte{128}, std::byte{220}, std::byte{0}};
    const Pixel away{std::byte{200}, std::byte{128}, std::byte{220}, std::byte{0}};
    const Pixel hardly_any{std::byte{128}, std::byte{128}, std::byte{255}, std::byte{0}};
    for (const Pixel &pixel : {towards, away, hardly_any}) {
      for (const float below : {0.02F, 0.3F, 1.2F}) {
        CAPTURE(std::to_integer<int>(pixel[0]), below);
        CHECK(as_the_reference(pixel, {-3.0F, 0.0F, seen.z - below}));
      }
    }
    // The same with the eye in front and the tilt across the line to it,
    // from high up and from nearly along the surface. Then the eye has
    // little part in the plane the normal is turned in, which the other
    // checks, with the eye in that plane, do not try.
    const Pixel to_one_side{std::byte{128}, std::byte{200}, std::byte{220}, std::byte{0}};
    const Pixel to_the_other{std::byte{120}, std::byte{56}, std::byte{220}, std::byte{0}};
    for (const Pixel &pixel : {to_one_side, to_the_other}) {
      for (const float above_it : {2.0F, 0.4F, 0.05F}) {
        CAPTURE(std::to_integer<int>(pixel[0]), std::to_integer<int>(pixel[1]), above_it);
        CHECK(as_the_reference(pixel, {4.0F, 0.0F, seen.z + above_it}));
      }
    }
    // And a picture that tilts such a place by next to nothing changes next
    // to nothing: a polished metal under surroundings of one colour, seen
    // from a hair behind, is as bright with it as without. (Before the
    // surface was tipped, a lean of half a degree towards the eye turned
    // what it mirrored right round and took two fifths of the light.)
    const Pixel hardly{std::byte{129}, std::byte{128}, std::byte{255}, std::byte{0}};
    const Bumps barely{lit, hardly};
    Surface polished = made_of(1.0F, 0.05F);
    polished.eye = {5.0F, 0.0F, seen.z - 0.005F};
    polished.sun.colour = glm::vec3{0.0F};
    polished.sun.surroundings = Surroundings::even(glm::vec3{0.9F, 0.7F, 0.5F});
    const glm::vec3 without = lit.draw(polished, {.square = &level});
    polished.bumps = 1.0F;
    const glm::vec3 with_it = lit.draw(polished, {.material = &barely.material, .square = &level});
    REQUIRE(without.r > 0.1F);
    CHECK(close(with_it, without));
  }
  SECTION("as strongly as the material and the frame say between them") {
    // The frame's strength multiplies the material's: a surface drawn with
    // the two is the one the glTF rules give for their product.
    const Pixel pixel{std::byte{90}, std::byte{190}, std::byte{200}, std::byte{255}};
    const Tangent tangent{0.6F, -0.8F, 0.0F, -1.0F};
    const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::square_indices};
    const Bumps bumps{lit, pixel};
    const glm::mat4 turned = facing({1.0F, 2.0F, 3.0F});
    for (const float of_material : {1.0F, 0.5F}) {
      for (const float of_frame : {0.25F, 1.0F, 2.0F, 4.0F}) {
        for (const bool matt : {false, true}) {
          Surface wanted = surface(matt, 0.0F, turned);
          wanted.tilted = tilted_by(pixel, of_material * of_frame, tangent, turned);
          CAPTURE(of_material, of_frame, matt);
          CHECK(compared(
              surface(matt, of_material, turned), wanted,
              {.material = &bumps.material, .square = &square, .bump_strength = of_frame}));
        }
      }
    }
    // A frame that applies them by nothing draws the surface flat: the same
    // light, to the last bit, as with no picture of bumps at all.
    for (const bool matt : {false, true}) {
      CAPTURE(matt);
      const glm::vec3 flat = lit.draw(surface(matt, 0.0F, turned), {.square = &square});
      const glm::vec3 bumpy =
          lit.draw(surface(matt, 1.0F, turned), {.material = &bumps.material, .square = &square});
      const glm::vec3 pressed_flat =
          lit.draw(surface(matt, 1.0F, turned),
                   {.material = &bumps.material, .square = &square, .bump_strength = 0.0F});
      CHECK(pressed_flat == flat);
      // Which is not what the picture gives when it is applied.
      CHECK_FALSE(close(bumpy, flat));
    }
    // And a surface with no such picture is the same whatever the frame says.
    const Surface plain = surface(false, 0.0F, turned);
    CHECK(lit.draw(plain, {.square = &square, .bump_strength = 4.0F}) ==
          lit.draw(plain, {.square = &square}));
  }
  SECTION("red leans it along the tangent and green along the third direction") {
    // No reference here: only which way is which. A matt surface is
    // brightest facing the sun, so one that leans towards the sun is brighter
    // than the flat one and one that leans away is darker.
    const auto brightness = [&](std::uint8_t red, std::uint8_t green, glm::vec3 sun,
                                const Tangent &tangent) {
      const Pixel pixel{std::byte{red}, std::byte{green}, std::byte{220}, std::byte{0}};
      const Bumps bumps{lit, pixel};
      const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::square_indices};
      Surface matt;
      matt.bumps = 1.0F;
      matt.sun.towards = sun;
      return lit.draw(matt, {.material = &bumps.material, .square = &square}).r;
    };
    const Tangent along_x{1.0F, 0.0F, 0.0F, 1.0F};
    const Tangent mirrored{1.0F, 0.0F, 0.0F, -1.0F};
    const glm::vec3 from_plus_x{1.0F, 0.0F, 1.0F};
    const glm::vec3 from_plus_y{0.0F, 1.0F, 1.0F};
    // The tangent is +X here, so red above a half leans the surface to +X.
    CHECK(brightness(200, 128, from_plus_x, along_x) >
          1.1F * brightness(128, 128, from_plus_x, along_x));
    CHECK(brightness(56, 128, from_plus_x, along_x) <
          0.9F * brightness(128, 128, from_plus_x, along_x));
    // The surface faces +Z, and cross(+Z, +X) is +Y: green above a half
    // leans it to +Y, unless the tangent's fourth number says the picture is
    // mirrored, when it leans it to -Y.
    CHECK(brightness(128, 200, from_plus_y, along_x) >
          1.1F * brightness(128, 128, from_plus_y, along_x));
    CHECK(brightness(128, 200, from_plus_y, mirrored) <
          0.9F * brightness(128, 128, from_plus_y, mirrored));
    // And red does nothing for a sun to one side of it.
    CHECK(close(glm::vec3{brightness(200, 128, from_plus_y, along_x)},
                glm::vec3{brightness(56, 128, from_plus_y, along_x)}));
  }
  SECTION("on a mirrored mesh, and seen from behind") {
    const Pixel pixel{std::byte{200}, std::byte{60}, std::byte{220}, std::byte{0}};
    const Tangent tangent{0.6F, 0.8F, 0.0F, 1.0F};
    const Bumps bumps{lit, pixel};
    // The square with its corners the other way round, which is how the GPU
    // sees one that a matrix has mirrored, or one looked at from behind.
    const Mesh back{*device, Lit::corners_at({0.0F, 0.0F}, tangent), Lit::back_indices};
    const With with{.material = &bumps.material, .square = &back};
    const glm::mat4 turn = facing({1.0F, 2.0F, 3.0F});

    // Mirrored: every direction on the mesh goes where the matrix sends it,
    // the bumps with the rest.
    const glm::mat4 mirror = turn * glm::scale(glm::mat4{1.0F}, glm::vec3{-1.0F, 1.0F, 1.0F});
    for (const bool matt : {false, true}) {
      CAPTURE(matt);
      Surface mirrored = surface(matt, 0.0F, mirror);
      mirrored.tilted = tilted_by(pixel, 1.0F, tangent, mirror);
      CHECK(compared(surface(matt, 1.0F, mirror), mirrored, with));

      // From behind: a bump is a dent, so the tilted direction turns round
      // whole. The sun and the eye are put behind too, each straight through
      // the point looked at: the sun to light that side, and the eye because
      // what a bumped surface mirrors depends on which side it is seen from.
      Surface behind = surface(matt, 0.0F, turn);
      behind.tilted = -tilted_by(pixel, 1.0F, tangent, turn);
      behind.sun.towards = -behind.sun.towards;
      behind.eye = 2.0F * behind.seen() - behind.eye;
      Surface drawn = surface(matt, 1.0F, turn);
      drawn.sun.towards = behind.sun.towards;
      drawn.eye = behind.eye;
      CHECK(compared(drawn, behind, with));
    }
  }
  SECTION("it is read at the mesh's own place on it") {
    // Two pixels by two, each leaning another way: top left, top right,
    // bottom left, bottom right.
    const std::array four{
        std::byte{200}, std::byte{128}, std::byte{220}, std::byte{0},
        std::byte{128}, std::byte{200}, std::byte{220}, std::byte{0},
        std::byte{60},  std::byte{128}, std::byte{220}, std::byte{0},
        std::byte{128}, std::byte{60},  std::byte{220}, std::byte{0},
    };
    const Texture picture{
        *device, four, {.extent = {.width = 2, .height = 2}, .colour_space = ColourSpace::Linear}};
    const Material material{*device,
                            *lit.material_layout,
                            {.base_colour = lit.pixel, .metal_rough = lit.pixel, .normal = picture},
                            *lit.sampler};
    const Tangent tangent{1.0F, 0.0F, 0.0F, 1.0F};
    for (const std::size_t down : {0U, 1U}) {
      for (const std::size_t across : {0U, 1U}) {
        const Mesh square{*device,
                          Lit::corners_at({0.25F + 0.5F * static_cast<float>(across),
                                           0.25F + 0.5F * static_cast<float>(down)},
                                          tangent),
                          Lit::square_indices};
        Surface wanted = surface(true, 0.0F);
        wanted.tilted = tilted_by(std::span{four}.subspan(4 * (2 * down + across), 4), 1.0F,
                                  tangent, wanted.turned);
        CAPTURE(across, down);
        CHECK(compared(surface(true, 1.0F), wanted, {.material = &material, .square = &square}));
      }
    }
  }
  SECTION("where the tangent gives no direction the place is left flat") {
    // A picture that leans a long way, on a surface that has one and no way
    // to lay it: no tangent, a tangent along the normal either way and of any
    // length, and one that is not a number. Each is drawn as if there were no
    // picture, and none lights the pixel with numbers that are not numbers.
    const Pixel pixel{std::byte{230}, std::byte{40}, std::byte{180}, std::byte{0}};
    const Bumps bumps{lit, pixel};
    const float not_a_number = std::numeric_limits<float>::quiet_NaN();
    for (const glm::mat4 &turned : {glm::mat4{1.0F}, facing({1.0F, 2.0F, 3.0F})}) {
      for (const bool matt : {false, true}) {
        const glm::vec3 flat = lit.draw(surface(matt, 0.0F, turned));
        for (const Tangent &useless :
             {Tangent{0.0F, 0.0F, 0.0F, 0.0F}, Tangent{0.0F, 0.0F, 1.0F, 1.0F},
              Tangent{0.0F, 0.0F, -250.0F, -1.0F}, Tangent{0.0F, 0.0F, 1e-4F, 1.0F},
              Tangent{not_a_number, 0.0F, 0.0F, 1.0F}}) {
          CAPTURE(useless[0], useless[2], useless[3], matt, turned[0][0]);
          const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, useless), Lit::square_indices};
          const glm::vec3 drawn = lit.draw(surface(matt, 2.0F, turned),
                                           {.material = &bumps.material, .square = &square});
          CHECK(std::isfinite(drawn.r));
          CHECK(drawn == flat);
        }
        // A tangent that leans only a little out of the normal still gives a
        // direction, and so does a very short one: the picture is laid by
        // each as by any other.
        for (const Tangent &steep :
             {Tangent{0.01F, 0.0F, 1.0F, 1.0F}, Tangent{0.0F, -2.0F, 300.0F, -1.0F},
              Tangent{1e-4F, 0.0F, 0.0F, 1.0F}}) {
          CAPTURE(steep[0], steep[1], steep[2], matt, turned[0][0]);
          const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, steep), Lit::square_indices};
          Surface wanted = surface(matt, 0.0F, turned);
          wanted.tilted = tilted_by(pixel, 2.0F, steep, turned);
          CHECK(compared(surface(matt, 2.0F, turned), wanted,
                         {.material = &bumps.material, .square = &square}));
          CHECK_FALSE(close(lit.draw(surface(matt, 2.0F, turned),
                                     {.material = &bumps.material, .square = &square}),
                            flat));
        }
      }
    }
  }
  SECTION("a material without one needs no tangents") {
    // Tangents that would be no use: none at all, and one along the normal.
    for (const Tangent &useless :
         {Tangent{0.0F, 0.0F, 0.0F, 0.0F}, Tangent{0.0F, 0.0F, 1.0F, 1.0F}}) {
      const Mesh square{*device, Lit::corners_at({0.0F, 0.0F}, useless), Lit::square_indices};
      const glm::vec3 drawn = lit.draw(surface(false, 0.0F), {.square = &square});
      CHECK(std::isfinite(drawn.r));
      CHECK(drawn == lit.draw(surface(false, 0.0F)));
    }
    // And a picture applied by no amount changes nothing.
    const Pixel pixel{std::byte{200}, std::byte{60}, std::byte{220}, std::byte{0}};
    const Bumps bumps{lit, pixel};
    CHECK(lit.draw(surface(false, 0.0F), {.material = &bumps.material}) ==
          lit.draw(surface(false, 0.0F)));
  }
  CHECK(device->validation_message_count() == 0);
}
