export module airship.gfx:screen;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// A full-screen pass draws to the whole of one image while reading another:
// it is how a finished picture is copied, or changed, on its way from one
// image to the next. These three pieces are to it what the sampler, the
// material layout, Material and Pipeline are to drawing a mesh.
// docs/notes/vulkan.md ("Passes") has the longer explanation.

// The rules for reading the picture a pass is given. Source and target are
// the same size, so each pixel drawn reads exactly one pixel: the nearest is
// taken, nothing is blended, and beyond the edge the edge is repeated.
[[nodiscard]] vk::raii::Sampler create_screen_sampler(const Device &device);

// Describes what a ScreenSource gives the shader: `pictures` pictures, each
// with its sampler, read by the fragment shader as bindings 0, 1 and so on of
// set 0. Most passes read one. Throws Error if there are to be none.
[[nodiscard]] vk::raii::DescriptorSetLayout create_screen_source_layout(const Device &device,
                                                                        std::uint32_t pictures = 1);

// The picture or pictures for a full-screen pass to read: the descriptor set
// that points at them.
//
// The device, the pictures behind the views and the sampler must outlive it, and
// the GPU must have finished any work that uses it before it is destroyed.
class ScreenSource {
public:
  // `layout` comes from create_screen_source_layout. The picture must be in
  // the layout for being read by a shader whenever a pass that reads it runs.
  ScreenSource(const Device &device, vk::DescriptorSetLayout layout, vk::ImageView view,
               vk::Sampler sampler);
  // Several pictures, in the order of their bindings: as many as the layout
  // was made for. Throws Error if there are none.
  ScreenSource(const Device &device, vk::DescriptorSetLayout layout,
               std::span<const vk::ImageView> views, vk::Sampler sampler);

  [[nodiscard]] vk::DescriptorSet set() const { return *m_set; }

private:
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

// What a pass's colour does to what the image already holds.
enum class ScreenBlend : std::uint8_t {
  // It is written over it.
  Replace,
  // It is laid over it like a veil: what was there is multiplied by the
  // colour's alpha, and the colour's red, green and blue are added. A pass
  // that draws something part see-through in front of the picture, such as a
  // cloud, gives the light the thing sends and how much gets through it.
  // The image's own alpha is left as it was.
  Veil,
  // The same, onto an image that is itself a veil and not a picture: its
  // alpha, the share that gets through what is in it so far, is multiplied
  // by the colour's alpha too. One veil laid on another like this is the
  // veil of both together. The image begins as no veil at all: no light,
  // and an alpha of 1.
  VeilOnVeil,
};

// What a ScreenPass is built from.
struct ScreenPassOptions {
  // Compiled shader code holding both entry points (see load_spirv).
  std::span<const std::uint32_t> code;
  const char *vertex_entry = "vertex_main";
  const char *fragment_entry = "fragment_main";
  // The pixel format of the image that will be drawn to.
  vk::Format target_format = vk::Format::eUndefined;
  // From create_screen_source_layout. Must outlive the pass. Left out for a
  // pass that reads no picture, such as one that works out a table from its
  // settings alone: that pass is drawn without a ScreenSource.
  vk::DescriptorSetLayout source_layout{};
  // How many bytes of settings the fragment shader is sent with each draw, as
  // push constants (the struct it marks `[[vk::push_constant]]`). None for a
  // shader that has no settings.
  std::uint32_t constants_size = 0;
  // For a pass that reads the frame's values as the shaders that draw meshes
  // do (shaders/frame-inputs.slang): from create_frame_layout, and it must
  // outlive the pass. The frame's values are then set 0 and the pictures
  // set 1, and the frame's values must be bound before a draw
  // (FrameUniforms::bind with layout()). Needs a source layout too.
  vk::DescriptorSetLayout frame_layout{};
  ScreenBlend blend = ScreenBlend::Replace;
};

// The pipeline of a full-screen pass. It has no vertex buffer and no depth
// test: one triangle that covers the image, made up by the vertex shader from
// the corners' numbers (shaders/display.slang explains how).
//
// It must be used while drawing to one colour image of target_format, with no
// depth image.
class ScreenPass {
public:
  // The device must outlive the pass. The shader code is only needed during
  // construction. Throws Error if it is given a frame layout and no source
  // layout, or if the pipeline cannot be made.
  ScreenPass(const Device &device, const ScreenPassOptions &options);

  [[nodiscard]] vk::Format target_format() const { return m_target_format; }
  // What the frame's values are bound against, for a pass that reads them.
  [[nodiscard]] vk::PipelineLayout layout() const { return *m_layout; }

  // Fills the image being drawn to, reading `source`. The viewport and the
  // scissor must have been set. `constants` are the shader's settings: as many
  // bytes as the pass was built for, laid out as the shader's struct is.
  // Throws Error if there are more or fewer.
  void draw(const vk::raii::CommandBuffer &commands, const ScreenSource &source,
            std::span<const std::byte> constants = {}) const;
  // The same with a descriptor set made elsewhere against the pass's source
  // layout, for a pass whose layout holds more than pictures (a uniform
  // buffer, say), which a ScreenSource does not make.
  void draw(const vk::raii::CommandBuffer &commands, vk::DescriptorSet set,
            std::span<const std::byte> constants = {}) const;
  // The same for a pass built with no source layout, which reads no picture.
  // Each of the two throws Error if used for the other kind of pass.
  void draw(const vk::raii::CommandBuffer &commands, std::span<const std::byte> constants) const;

private:
  vk::raii::PipelineLayout m_layout{nullptr};
  vk::raii::Pipeline m_pipeline{nullptr};
  vk::Format m_target_format;
  std::uint32_t m_constants_size;
  bool m_reads_pictures;
  // Which set the pictures are: 0, or 1 after the frame's values.
  std::uint32_t m_source_set;
};

} // namespace airship::gfx
