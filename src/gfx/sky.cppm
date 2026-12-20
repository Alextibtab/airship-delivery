export module airship.gfx:sky;

import std;
import glm;
import vulkan;
import :atmosphere;
import :device;
import :memory;
import :screen;

export namespace airship::gfx {

// The tables the sky is drawn from, worked out on the GPU from an
// Atmosphere (docs/notes/sky.md). So far there is one: the transmittance
// table, how much light gets from each place and direction in the air to the
// top of it.

// The air as the shaders are sent it: push constants, which must match
// AtmosphereConstants in shaders/atmosphere.slang. Each three-number colour
// is followed by one number, which fills out its sixteen bytes as the
// shader's layout wants.
struct AtmosphereConstants {
  glm::vec3 rayleigh_scattering{};
  float rayleigh_height = 0.0F;
  glm::vec3 ozone_absorption{};
  float mie_height = 0.0F;
  float ground_radius = 0.0F;
  float top_radius = 0.0F;
  float mie_scattering = 0.0F;
  float mie_absorption = 0.0F;
  float ozone_centre = 0.0F;
  float ozone_half_width = 0.0F;
};

// An atmosphere's numbers, laid out for the shaders.
[[nodiscard]] AtmosphereConstants atmosphere_constants(const Atmosphere &atmosphere);

// The transmittance table's size, Hillaire's: 256 directions by 64 heights.
// shaders/transmittance.slang has the same numbers. Across and down are as
// transmittance_table_spot says, with the middles of the first and last
// pixels at 0 and 1.
inline constexpr vk::Extent2D transmittance_table_extent{.width = 256, .height = 64};

// The tables' pixels: four 16-bit floats, red, green, blue and one unused.
// Half floats hold a transmittance to about a thousandth.
inline constexpr vk::Format sky_table_format = vk::Format::eR16G16B16A16Sfloat;

// What SkyTables are built from.
struct SkyTablesOptions {
  // Compiled shaders/transmittance.slang (see load_spirv).
  std::span<const std::uint32_t> transmittance_code;
};

// The tables, and the passes that fill them.
//
// The device must outlive them, and the GPU must have finished any work that
// uses them before they are destroyed.
class SkyTables {
public:
  // Throws Error if the tables or the passes cannot be made.
  SkyTables(const Device &device, const SkyTablesOptions &options);

  // Records the passes that fill the tables for an atmosphere. Whatever the
  // tables held is dropped. No rendering may be going on. Each table is left
  // in the layout for being read by a fragment shader, which the commands
  // after these may do. Throws Error if the atmosphere fails `check`.
  //
  // The passes take a fixed number of steps along each ray, as Hillaire's
  // method does, which suits air like the Earth's. Layers much thinner than
  // a kilometre fall between the steps (docs/notes/sky.md).
  void draw(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere) const;

  // The transmittance table. It can be read by a shader and copied out of.
  [[nodiscard]] const Image &transmittance() const { return m_transmittance; }

private:
  ScreenPass m_transmittance_pass;
  Image m_transmittance;
};

} // namespace airship::gfx
