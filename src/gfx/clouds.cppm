export module airship.gfx:clouds;

import std;
import glm;
import vulkan;
import :cloud_cover;
import :cloud_noise;
import :device;
import :frame;
import :screen;

export namespace airship::gfx {

// What the cloud's shader is sent with each draw (shaders/clouds.slang's
// CloudConstants: same fields, same order).
struct CloudConstants {
  // The middle of the cloud's box; w: the share of light lost in a metre.
  glm::vec4 centre;
  // Half the box's size; w: how much the edges are eaten away.
  glm::vec4 half_size;
  // x: which cloud; y: how many steps the walk takes; z: what the light
  // scattered many times is multiplied by; w: 0 for one cloud, 1 for a
  // layer.
  glm::vec4 shape;
  // For a layer. x: the share of the sky that is cloud; y: how far across a
  // small cloud is; z, w: how fast the clouds drift east and south.
  glm::vec4 layer{0.0F};

  // A cloud's numbers as the shader wants them, each held to what it can
  // draw: a box of some size, nothing below nothing. Throws Error if any of
  // them is not a number or is infinite.
  [[nodiscard]] static CloudConstants from(const Cloud &cloud);
  // A layer's: its base and height as the box's bottom and top, a cover
  // from 0 to 1, clouds of some size. Throws Error as one cloud's does.
  [[nodiscard]] static CloudConstants from(const CloudLayer &layer);
};

class Clouds;

// What a draw of the clouds reads besides the frame's values: the depths of
// what the scene drew, the noise, and the map of where a layer's clouds are. One is made for each
// picture of depths, so again when the window changes size.
//
// The clouds it was made by and the depths must outlive it, and the GPU must
// have finished any work that uses it before it is destroyed.
class CloudSource {
public:
  // `depths` must be in the layout for being read by a shader whenever the
  // clouds are drawn with this. `sampler` is how they are read: the shader
  // takes one pixel's depth as it is, so any will do.
  CloudSource(const Device &device, const Clouds &clouds, vk::ImageView depths,
              vk::Sampler sampler);

  [[nodiscard]] vk::DescriptorSet set() const { return *m_set; }

private:
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

struct CloudsOptions {
  // Compiled shaders/clouds.slang and shaders/cloud-noise.slang (see
  // load_spirv).
  std::span<const std::uint32_t> code;
  std::span<const std::uint32_t> noise_code;
  // The format of the picture the clouds are drawn over. It must be one that
  // can be blended into, which every format the scene is drawn in is.
  vk::Format target_format = vk::Format::eUndefined;
  // From create_frame_layout. Must outlive the clouds.
  vk::DescriptorSetLayout frame_layout{};
};

// Draws a cloud over the scene's picture (docs/notes/clouds.md): a
// full-screen pass that walks through the cloud along each pixel's line of
// sight, and lays what it finds over the picture like a veil
// (ScreenBlend::Veil).
//
// Constructing it fills the noise, which waits for the GPU. The device must
// outlive it.
class Clouds {
public:
  // How many steps the walk through the cloud takes at most.
  static constexpr int steps = 160;

  Clouds(const Device &device, const CloudsOptions &options);

  // The smallest a layer's clouds can be asked to be, in metres across.
  static constexpr float least_cloud_size = 100.0F;

  [[nodiscard]] const CloudNoise &noise() const { return m_noise; }
  [[nodiscard]] const CloudCover &cover() const { return m_cover; }
  // What a CloudSource is made against.
  [[nodiscard]] vk::DescriptorSetLayout source_layout() const { return *m_source_layout; }

  // Draws `cloud` over the picture being drawn to, which must be the one
  // whose depths `source` reads, with no depth image of its own in the pass.
  // The viewport and the scissor must have been set, and `frame` written
  // with this frame's values.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const Cloud &cloud) const;
  // The same for a layer of clouds over the whole sky.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const CloudLayer &layer) const;

private:
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &frame,
            const CloudSource &source, const CloudConstants &constants) const;

  CloudNoise m_noise;
  CloudCover m_cover;
  vk::raii::DescriptorSetLayout m_source_layout;
  ScreenPass m_pass;
};

} // namespace airship::gfx
