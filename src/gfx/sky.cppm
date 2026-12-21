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
// Atmosphere (docs/notes/sky.md). So far there are two: the transmittance
// table, how much light gets from each place and direction in the air to the
// top of it, and the multiple-scattering table, the light that reaches each
// height after scattering more than once, for each height of the sun.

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
  float ground_albedo = 0.0F;
  float mie_asymmetry = 0.0F;
};

// What the sky-view pass is sent: the air, the camera's distance from the
// planet's centre in km, and the cosine of the sun's angle from straight up
// at the camera. Must match SkyViewConstants in shaders/sky-view.slang.
struct SkyViewConstants {
  AtmosphereConstants air{};
  float radius = 0.0F;
  float cos_sun = 0.0F;
};

// An atmosphere's numbers, laid out for the shaders.
[[nodiscard]] AtmosphereConstants atmosphere_constants(const Atmosphere &atmosphere);

// The transmittance table's size, Hillaire's: 256 directions by 64 heights.
// shaders/transmittance.slang has the same numbers. Across and down are as
// transmittance_table_spot says, with the middles of the first and last
// pixels at 0 and 1.
inline constexpr vk::Extent2D transmittance_table_extent{.width = 256, .height = 64};

// The multiple-scattering table's size, Hillaire's. Across is the cosine of
// the sun from straight up, from -1 to 1; down, the height, from the ground
// to the top. The first and last pixels' middles are the ends.
inline constexpr vk::Extent2D multiple_scattering_table_extent{.width = 32, .height = 32};

// The sky-view table's size, Hillaire's: the light reaching the camera from
// every direction, round from the sun across and from straight up to
// straight down, both spread unevenly (shaders/atmosphere.slang,
// sky_view_direction).
inline constexpr vk::Extent2D sky_view_table_extent{.width = 192, .height = 108};

// The tables' pixels: four 16-bit floats, red, green, blue and one unused.
// Half floats hold a transmittance to about a thousandth.
inline constexpr vk::Format sky_table_format = vk::Format::eR16G16B16A16Sfloat;

// What SkyTables are built from.
struct SkyTablesOptions {
  // Compiled shaders/transmittance.slang, shaders/multiple-scattering.slang
  // and shaders/sky-view.slang (see load_spirv).
  std::span<const std::uint32_t> transmittance_code;
  std::span<const std::uint32_t> multiple_scattering_code;
  std::span<const std::uint32_t> sky_view_code;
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

  // Records the pass that fills the sky-view table: the sky as seen from
  // `height` km above the ground, with the sun at `cos_sun` from straight
  // up. It reads the other two tables, which `draw` must have filled for the
  // same atmosphere first, in these commands or earlier ones. Made every
  // frame, since the camera and the sun move. Leaves the table as `draw`
  // leaves the others.
  void draw_view(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere,
                 float height, float cos_sun) const;

  // The tables. Each can be read by a shader and copied out of.
  [[nodiscard]] const Image &transmittance() const { return m_transmittance; }
  [[nodiscard]] const Image &multiple_scattering() const { return m_multiple_scattering; }
  [[nodiscard]] const Image &sky_view() const { return m_sky_view; }
  // How the sky's passes read the tables: blending between pixels, and
  // holding to the edge beyond it.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }

private:
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorSetLayout m_one_table;
  ScreenPass m_transmittance_pass;
  Image m_transmittance;
  ScreenPass m_multiple_scattering_pass;
  Image m_multiple_scattering;
  // What the multiple-scattering pass reads: the transmittance table.
  ScreenSource m_transmittance_source;
  vk::raii::DescriptorSetLayout m_two_tables;
  ScreenPass m_sky_view_pass;
  Image m_sky_view;
  // What the sky-view pass reads: the transmittance and multiple-scattering
  // tables.
  ScreenSource m_both_sources;
};

} // namespace airship::gfx
