export module airship.gfx:air_in_front;

import std;
import glm;
import vulkan;
import :atmosphere;
import :compute;
import :device;
import :frame;
import :memory;
import :sky;

export namespace airship::gfx {

// What the pass that works out the air in front of the scene reads each
// frame: a uniform buffer, laid out as AirInFrontValues in
// shaders/air-in-front.slang.
struct AirInFrontValues {
  // The way back from the screen, measured from the camera
  // (from_screen_about in frame.cppm).
  glm::mat4 from_screen{1.0F};
  AtmosphereConstants air{};
  // The camera, in the world (metres), and in w its distance from the
  // planet's centre in km.
  glm::vec4 eye{0.0F};
  // Towards the sun, a length of 1, and in w how far the table reaches, km.
  glm::vec4 towards_sun{0.0F, 1.0F, 0.0F, 0.0F};
  // The sun's light arriving above the air, as the sky is drawn with it.
  glm::vec4 sun_light{0.0F};
  // Towards the moon, and in w how much of the air's colouring shows in its
  // light (Moon::air_colour).
  glm::vec4 towards_moon{0.0F, -1.0F, 0.0F, 0.0F};
  // The moon's light, nothing if there is no moon.
  glm::vec4 moon_light{0.0F};
};

struct AirInFrontOptions {
  // shaders/air-in-front.slang, compiled.
  std::span<const std::uint32_t> code;
  // How many sets of values to keep: one for each frame that may be in
  // flight at once, so that one frame's are not overwritten while the GPU
  // still reads them.
  std::size_t slots = 2;
};

// The camera and how far to look, for AirInFront::fill.
struct AirInFrontView {
  glm::mat4 view_projection{1.0F};
  // Where the camera is, in metres, its height being y.
  glm::vec3 eye{0.0F};
  // How far from the camera the table reaches, in metres. Anything further
  // has the air of this far in front of it. Held to at least a metre.
  float reach = 60'000.0F;
};

// The air in front of the scene ("aerial perspective", docs/notes/sky.md):
// a small 3D picture over what the camera sees. Across and down are the
// screen; in is the distance from the camera, out to a reach. Each place
// holds how bright the air between there and the camera is: the light it
// sends to the camera for each part of what is behind it that it hides (red,
// green, blue). A shader that draws a surface works out how much the air
// hides at its own pixel (air_lets_through in frame.cppm), dims the surface
// by that and adds that much of the brightness. In alpha is how much gets
// through, the three colours' average, which the tests read and the scene
// does not.
//
// A compute pass fills it from a Sky's tables, every frame, since it changes
// with the camera and the sun. It knows about the planet's ground and
// nothing else in the scene: air in a mountain's shadow is lit as if the
// mountain were not there.
//
// The device and the tables must outlive it, and the GPU must have finished
// any work that uses it before it is destroyed.
class AirInFront {
public:
  // The table is 32 squares across and down and 32 slices in, as Hillaire's.
  static constexpr std::uint32_t side = 32;
  static constexpr std::uint32_t slices = 32;

  // Throws Error if there are no slots, or if the table or the pass cannot
  // be made.
  AirInFront(const Device &device, const SkyTables &tables, const AirInFrontOptions &options);

  // Records the pass that fills the table for `view`, in `air`, under `sun`
  // and its moon if it has one, using the values kept for frame `slot`. The
  // tables must have been drawn for this air (SkyTables::draw). Not while
  // drawing. Afterwards the table is in the layout for being read by a
  // shader. Throws Error if the slot is not one of those the table was made
  // with, or if the sun has no direction.
  void fill(const vk::raii::CommandBuffer &commands, std::size_t slot, const Atmosphere &air,
            const AirInFrontView &view, const Sun &sun);

  // Where in the table, from 0 at its front to 1 at its back, the air in
  // front of something `distance` away is read. The slices are thin near the
  // camera and thick far off, each one's far end at the square of its share
  // of the way to the reach, and a slice holds what is true at its far end:
  // so that distance is read at the slice's middle, and one between two far
  // ends is a blend of the two slices. The shader that reads the table works
  // this out the same way.
  // Nearer than the first slice's far end there is no slice in front to
  // blend with, and the first is read as it is. That is safe because of what
  // the table holds: how bright the air is for each part it hides, which is
  // much the same right in front of the camera as a slice away. How much
  // the air hides is worked out for each pixel by itself (air_lets_through).
  [[nodiscard]] static float depth_of(float distance, float reach);

  // The table: red, green and blue how bright the air is, alpha what gets
  // through.
  [[nodiscard]] const Image &table() const { return m_table; }
  // A sampler that blends between the table's places and holds to its
  // edges.
  [[nodiscard]] vk::Sampler sampler() const { return *m_sampler; }
  // The two together, as the frame's values take them (FrameUniforms).
  [[nodiscard]] AirSource source() const {
    return {.table = m_table.view(), .sampler = *m_sampler};
  }

  // The table brought back from the GPU: the place `across`, `down`, `in` is
  // at (in * side + down) * side + across. It must have been filled. Waits
  // for the GPU, so it is for tests and for looking at.
  [[nodiscard]] std::vector<glm::vec4> read_back() const;

private:
  const Device *m_device;
  Image m_table;
  vk::raii::Sampler m_sampler{nullptr};
  vk::raii::DescriptorSetLayout m_layout{nullptr};
  ComputePass m_pass;
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSets m_sets{nullptr};
  std::vector<Buffer> m_values;
};

// The air in front of the scene given as numbers, the same across the whole
// screen: one place for each slice, nearest first, each how bright the air is
// (red, green, blue) and how much gets through (alpha), as AirInFront holds
// them.
//
// Given none, it is no air at all: one slice that adds no light and lets
// everything through. That is what the scene's shaders are pointed at where
// there is no air, so that they need no second way of working. Given some,
// it is a table whose every number is known, for tests.
//
// The device must outlive it, and the GPU must have finished any work that
// uses it before it is destroyed.
class PlainAir {
public:
  // Throws Error if the table cannot be made.
  explicit PlainAir(const Device &device, std::span<const glm::vec4> slices = {});

  [[nodiscard]] AirSource source() const {
    return {.table = m_table.view(), .sampler = *m_sampler};
  }

private:
  Image m_table;
  vk::raii::Sampler m_sampler{nullptr};
};

} // namespace airship::gfx
