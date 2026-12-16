module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

namespace {

bool is_light(glm::vec3 colour) {
  return std::isfinite(colour.x) && std::isfinite(colour.y) && std::isfinite(colour.z) &&
         colour.x >= 0.0F && colour.y >= 0.0F && colour.z >= 0.0F;
}

// Light no brighter than the cube map can hold. The picture is kept as
// half-floats, which stop at 65504. Brighter light is brought down to that
// here, before anything is worked out from it, so that the matt light and the
// reflections are worked out from the same surroundings: left alone, the nine
// numbers would keep the full brightness and the picture would not.
glm::vec3 holdable(glm::vec3 light) {
  return glm::min(light, glm::vec3{largest_half_float});
}

CubeImage holdable(CubeImage picture) {
  for (glm::vec3 &pixel : picture.pixels) {
    pixel = holdable(pixel);
  }
  return picture;
}

std::vector<CubeImage> plain_levels_of(const Surroundings &given) {
  if (!is_light(given.overhead) || !is_light(given.horizon) || !is_light(given.below)) {
    throw Error{"The colours of the surroundings are light: none can be negative, and each must "
                "be an ordinary number."};
  }
  const Surroundings surroundings{.overhead = holdable(given.overhead),
                                  .horizon = holdable(given.horizon),
                                  .below = holdable(given.below)};
  if (surroundings.overhead == surroundings.horizon && surroundings.horizon == surroundings.below) {
    // The same from everywhere: every blurred copy is that one colour.
    std::vector<CubeImage> levels;
    for (std::uint32_t level = 0; level < SkyLight::plain_levels; ++level) {
      levels.push_back(make_cube(SkyLight::plain_size >> level,
                                 [&](glm::vec3) { return surroundings.horizon; }));
    }
    return levels;
  }
  return blurred_by_roughness(
      make_cube(SkyLight::plain_size, [&](glm::vec3 from) { return surroundings.towards(from); }),
      SkyLight::plain_levels);
}

vk::raii::Sampler create_cube_sampler(const Device &device) {
  try {
    return vk::raii::Sampler{device.handle(),
                             vk::SamplerCreateInfo{
                                 // Blend between pixels, and between one blurred copy and the next,
                                 // so that roughness changes the reflection smoothly.
                                 .magFilter = vk::Filter::eLinear,
                                 .minFilter = vk::Filter::eLinear,
                                 .mipmapMode = vk::SamplerMipmapMode::eLinear,
                                 // A direction never falls off a cube, so these are never used;
                                 // at a face's edge the GPU blends with the face next to it.
                                 .addressModeU = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeV = vk::SamplerAddressMode::eClampToEdge,
                                 .addressModeW = vk::SamplerAddressMode::eClampToEdge,
                                 // Every copy may be read: the shader says which.
                                 .maxLod = vk::LodClampNone,
                             }};
  } catch (...) {
    rethrow_as_gfx_error("creating a sampler");
  }
}

} // namespace

SkyLight::SkyLight(const Device &device, std::span<const CubeImage> levels)
    : m_matt{matt_light(levels.front())}, m_reflections{device, levels},
      m_sampler{create_cube_sampler(device)} {}

SkyLight::SkyLight(const Device &device, const Surroundings &surroundings)
    : SkyLight{device, plain_levels_of(surroundings)} {}

SkyLight::SkyLight(const Device &device, const CubeImage &surroundings, std::uint32_t levels)
    : SkyLight{device, blurred_by_roughness(holdable(surroundings), levels)} {}

} // namespace airship::gfx
