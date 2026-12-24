export module airship.gfx:sky_picture;

import std;
import glm;
import vulkan;
import :atmosphere;
import :device;
import :frame;
import :memory;
import :screen;
import :sky;
import :texture;

export namespace airship::gfx {

// What the pass that draws the sky all round is given each frame: a uniform
// block, which must match SkyPictureValues in shaders/sky-cube.slang.
struct SkyPictureValues {
  // Towards the sun, a length of 1, and in w the camera's distance from the
  // planet's centre in km.
  glm::vec4 towards_sun{0.0F, 1.0F, 0.0F, 0.0F};
  // What the sun's table is multiplied by: the sun's light above the air. In
  // w the ground's radius.
  glm::vec4 sun_light{0.0F};
  // Towards the moon, and in w the top of the air's radius.
  glm::vec4 towards_moon{0.0F, -1.0F, 0.0F, 0.0F};
  // What the moon's table is multiplied by, nothing if there is no moon. In
  // w, how much of the air's colouring shows in it.
  glm::vec4 moon_light{0.0F};
};

// What the pass is sent for each face: push constants, which must match
// SkyFaceConstants in the same shader.
struct SkyFaceConstants {
  std::uint32_t face = 0;
  float size = 0.0F;
};

// What a SkyPicture is built from.
struct SkyPictureOptions {
  // Compiled shaders/sky-cube.slang (see load_spirv).
  std::span<const std::uint32_t> code;
  // How many pixels a side each face is.
  std::uint32_t size = 64;
  // How many frames may be in flight at once, each with values of its own
  // (SkyPicture::draw's `slot`).
  std::size_t slots = 2;
};

// The sky all round a place, as a cube map: the picture of the surroundings
// that a scene under that sky is lit by (docs/notes/sky.md, "The sky lights
// the scene"). It is drawn from a Sky's tables, every frame, since the sky
// changes with the sun. A LightCube and a GatheredLight turn it into what the
// shader that lights surfaces reads.
//
// It holds the air's light and the planet's ground below the horizon. The
// sun's and the moon's discs are left out, since they light the scene as
// lights of their own, and so are the stars and the sky's style.
//
// The device and the tables must outlive it, and the GPU must have finished
// any work that uses it before it is destroyed.
class SkyPicture {
public:
  // Throws Error if there is no size or no slot, or if the picture or the
  // pass cannot be made.
  SkyPicture(const Device &device, const SkyTables &tables, const SkyPictureOptions &options);

  // Records the passes that draw the sky all round a camera at `eye` (in
  // metres, its height being y), in `air`, under `sun` and its moon if it
  // has one. The tables must hold the sky view for the same camera and sun:
  // Sky::prepare, earlier in the same commands. No rendering may be going on.
  // The picture is left in the layout for being read by a fragment shader.
  // The passes set the viewport and the scissor.
  //
  // `slot` is the frame in flight these commands are for, less than the
  // options' `slots`: its values are written now, so the GPU must have
  // finished the last commands recorded for the same slot. Throws Error for a
  // slot there is not, or a sun whose `towards` has no length.
  void draw(const vk::raii::CommandBuffer &commands, std::size_t slot, const Atmosphere &air,
            glm::vec3 eye, const Sun &sun);

  // One level, `size` pixels a side: for a shader to read once `draw` has
  // run, and for a test to copy back.
  [[nodiscard]] const CubeTexture &picture() const { return m_cube; }

private:
  CubeTexture m_cube;
  std::vector<vk::raii::ImageView> m_faces;
  // What the pass reads: the sun's and the moon's sky-view tables (bindings
  // 0 and 1) and its values (binding 2), one set and one buffer for each
  // slot.
  vk::raii::DescriptorSetLayout m_layout;
  ScreenPass m_pass;
  vk::raii::DescriptorPool m_pool{nullptr};
  std::vector<Buffer> m_values;
  std::vector<vk::raii::DescriptorSet> m_sets;
};

} // namespace airship::gfx
