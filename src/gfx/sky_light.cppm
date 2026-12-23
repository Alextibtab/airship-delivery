export module airship.gfx:sky_light;

import std;
import glm;
import vulkan;
import :device;
import :environment;
import :texture;

export namespace airship::gfx {

// What a shader needs to know of the surroundings besides their picture.
struct SkyNumbers {
  // The light on a matt surface, whichever way it faces (matt_light).
  MattLight matt{};
  // How many blurred copies the picture has, the first being the picture
  // itself. A surface's roughness picks between them.
  std::uint32_t levels = 1;
};

// The rules a picture of the surroundings is read by: blending between pixels,
// and between one blurred copy and the next, so that roughness changes a
// reflection smoothly. Throws Error if it cannot be made.
[[nodiscard]] vk::raii::Sampler create_cube_sampler(const Device &device);

// The light from a scene's surroundings, on the GPU, where a shader can light
// surfaces with it: the picture and its blurred copies as a cube map, the
// rules for reading it (a sampler), and the nine numbers for matt surfaces.
// docs/notes/materials.md ("Light from the surroundings") explains the parts.
//
// The same rules as a Texture: the device must outlive it, the GPU must have
// finished with it before it is destroyed, and making one stops and waits for
// the GPU on the thread that owns the Device.
class SkyLight {
public:
  // How many pixels a side the picture made from plain Surroundings is, and
  // how many copies it is blurred into: roughness 0, 0.25, 0.5, 0.75 and 1.
  // Small, because surroundings that are three blended colours have no detail
  // to lose, and because the blurring is done on the CPU.
  static constexpr std::uint32_t plain_size = 32;
  static constexpr std::uint32_t plain_levels = 5;

  // Light from plain surroundings. When all three of their colours are the
  // same nothing is blurred, since light that is the same from everywhere
  // looks the same however blurred. Otherwise the blurring takes a moment,
  // under a tenth of a second in a debug build. Throws Error if a colour is
  // negative or not an ordinary number.
  SkyLight(const Device &device, const Surroundings &surroundings);
  // Both constructors take light brighter than 65504 times a screen's white,
  // the most the cube map's half-floats hold, as exactly that bright, for the
  // matt light and the reflections alike.
  //
  // Light from any picture of the surroundings, blurred into `levels` copies.
  // Throws Error as blurred_by_roughness does.
  SkyLight(const Device &device, const CubeImage &surroundings, std::uint32_t levels);

  [[nodiscard]] SkyNumbers numbers() const {
    return {.matt = m_matt, .levels = m_reflections.mip_levels()};
  }
  // The picture and its blurred copies.
  [[nodiscard]] const CubeTexture &reflections() const { return m_reflections; }
  // Blends between pixels and between copies.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }

private:
  SkyLight(const Device &device, std::span<const CubeImage> levels);

  MattLight m_matt;
  CubeTexture m_reflections;
  vk::raii::Sampler m_sampler{nullptr};
};

} // namespace airship::gfx
