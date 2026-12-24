export module airship.gfx:sky;

import std;
import glm;
import vulkan;
import :atmosphere;
import :device;
import :frame;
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
  // The same for the moon's light, into a table of its own: the air lit by
  // the moon as the sky view is by the sun.
  void draw_moon_view(const vk::raii::CommandBuffer &commands, const Atmosphere &atmosphere,
                      float height, float cos_moon) const;

  // The tables. Each can be read by a shader and copied out of.
  [[nodiscard]] const Image &transmittance() const { return m_transmittance; }
  [[nodiscard]] const Image &multiple_scattering() const { return m_multiple_scattering; }
  [[nodiscard]] const Image &sky_view() const { return m_sky_view; }
  [[nodiscard]] const Image &moon_view() const { return m_moon_view; }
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
  Image m_moon_view;
  // What the sky-view pass reads: the transmittance and multiple-scattering
  // tables.
  ScreenSource m_both_sources;
};

// The sun's radius as seen from the Earth, in radians: a little over a
// quarter of a degree.
inline constexpr float sun_angular_radius = 0.004651F;
// The moon's, a little smaller.
inline constexpr float moon_angular_radius = 0.004520F;

// What the pass that draws the sky reads (shaders/sky.slang), from a uniform
// buffer of the Sky's own, one for each frame in flight. Only groups of four
// numbers and matrices, which a uniform buffer lays out as C++ does.
struct SkyValues {
  // The way back from the screen, measured from the camera
  // (from_screen_about in frame.cppm).
  glm::mat4 from_screen{1.0F};
  // The camera in the world, in metres, and in w its distance from the
  // planet's centre in km.
  glm::vec4 eye{0.0F};
  // Towards the sun, a length of 1, and in w the cosine of its disc's radius
  // as drawn.
  glm::vec4 towards_sun{0.0F};
  // What the sky-view table is multiplied by: the sun's light above the air,
  // times the style's sky brightness and tint. In w the ground's radius.
  glm::vec4 sky_light{0.0F};
  // How bright the sun's disc is, above the air (per steradian), times the
  // style's disc brightness. In w the top of the air's radius.
  glm::vec4 disc_light{0.0F};
  // The moon: towards it, and in w the cosine of its disc's radius; what its
  // sky-view table is multiplied by, and in w 1 if there is a moon; how
  // bright its disc is, and in w how much it shows its phase.
  glm::vec4 moon_towards{0.0F, 1.0F, 0.0F, 1.0F};
  glm::vec4 moon_sky{0.0F};
  glm::vec4 moon_disc{0.0F};
  // In x, how much of the air's colouring shows in the moon's light in the
  // sky (Moon::air_colour).
  glm::vec4 moon_air{1.0F, 0.0F, 0.0F, 0.0F};
  // The stars: how bright (with how much of them shows), how many cells to
  // a side of each face of the cube they are laid out on, the chance a cell
  // has one, and how much they twinkle; their tint, and in w how fast they
  // twinkle; and in x of the last, the scene's time in seconds.
  glm::vec4 stars{0.0F};
  glm::vec4 star_tint{0.0F};
  glm::vec4 time{0.0F};
};

// What a Sky is built from.
struct SkyOptions {
  // Compiled shaders/transmittance.slang, multiple-scattering.slang,
  // sky-view.slang and sky.slang (see load_spirv).
  std::span<const std::uint32_t> transmittance_code;
  std::span<const std::uint32_t> multiple_scattering_code;
  std::span<const std::uint32_t> sky_view_code;
  std::span<const std::uint32_t> sky_code;
  // The pixel format of the picture the sky is drawn to.
  vk::Format target_format = vk::Format::eUndefined;
  // How many frames may be in flight at once, each with values of its own
  // (Sky::draw's `slot`).
  std::size_t slots = 2;
};

// The light the sun's sky-view table is multiplied by to give the sky's own
// light (and that its disc is made of), and the moon's: the light of each
// arriving above the air, which is pi times its `colour` (the light on a
// white surface, which gives back one part in pi of what arrives). The sky's
// style and the moon's glow (Moon::sky_glow) are not in them: they change
// how the sky looks, not the light it gives. No light for a moon there is
// not.
[[nodiscard]] glm::vec3 sky_light_of(const Sun &sun);
[[nodiscard]] glm::vec3 moon_sky_light_of(const Sun &sun);
// The same two as the sky is drawn with them: with the sky's style, and for
// the moon its glow. The air in front of the scene is drawn with these too,
// so that what is far away fades into the sky that is on screen.
[[nodiscard]] glm::vec3 sky_light_as_drawn(const Sun &sun);
[[nodiscard]] glm::vec3 moon_sky_light_as_drawn(const Sun &sun);

// The sky drawn from an atmosphere: the tables, and the pass that draws it
// behind a scene (docs/notes/sky.md, "Drawing the sky").
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class Sky {
public:
  // Throws Error if the tables or the passes cannot be made.
  Sky(const Device &device, const SkyOptions &options);

  // Records what has to be done before the sky is drawn, outside any
  // rendering: the transmittance and multiple-scattering tables, if `air` is
  // not the air they were last made for, and the sky view for a camera at
  // `eye` (in metres, its height being y) and a sun `towards_sun`, and for a
  // moon `towards_moon` if there is one. The passes set the viewport and the
  // scissor to the tables' sizes. Throws Error if the air fails `check`.
  //
  // Which air the tables hold is settled here, when the passes are recorded.
  // So the commands must be run; if a recording is thrown away instead, call
  // `forget`.
  void prepare(const vk::raii::CommandBuffer &commands, const Atmosphere &air, glm::vec3 eye,
               glm::vec3 towards_sun, std::optional<glm::vec3> towards_moon = std::nullopt);
  // Makes the next `prepare` remake the tables whatever the air.
  void forget() { m_made_for.reset(); }

  // Draws the sky over the whole of the picture being rendered to, which
  // must be of the target format, with the viewport and the scissor set to
  // it. `view_projection` is the camera's; the sun's light is its light
  // above the air, and its style says how the disc and the sky look. Uses
  // what the last `prepare` made, which must have come first.
  //
  // `slot` is the frame in flight these commands are for, less than the
  // options' `slots`: its values are written now, so the GPU must have
  // finished the last commands recorded for the same slot, as it has when
  // the renderer records a frame. Throws Error for a slot there is not.
  // The sun's moon and stars are drawn too, if it has them; `time` is the
  // scene's seconds, which the stars twinkle by.
  void draw(const vk::raii::CommandBuffer &commands, std::size_t slot,
            const glm::mat4 &view_projection, glm::vec3 eye, const Sun &sun, float time = 0.0F);

  [[nodiscard]] const SkyTables &tables() const { return m_tables; }

private:
  SkyTables m_tables;
  std::optional<Atmosphere> m_made_for;
  // What the pass reads: the sky-view and transmittance tables (bindings 0
  // and 1) and its values (binding 2), one set and one buffer for each slot.
  vk::raii::DescriptorSetLayout m_layout;
  ScreenPass m_pass;
  vk::raii::DescriptorPool m_pool{nullptr};
  std::vector<Buffer> m_values;
  std::vector<vk::raii::DescriptorSet> m_sets;
};

} // namespace airship::gfx
