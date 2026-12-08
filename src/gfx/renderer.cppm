export module airship.gfx:renderer;

import std;
import glm;
import vulkan;
import airship.core;
import :device;
import :frame;
import :material;
import :memory;
import :mesh;
import :model;
import :pipeline;
import :swapchain;
import :texture;

export namespace airship::gfx {

// A colour in linear light, each part from 0 to 1. Lighting maths only works on
// linear values, so that is what the renderer uses throughout.
struct Colour {
  float red{};
  float green{};
  float blue{};
  float alpha = 1.0F;

  // Converts from the 0 to 255 sRGB values that colour pickers and image files
  // use. sRGB is not linear: 128 is about 22% as bright as 255, not half.
  [[nodiscard]] static Colour from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue);
};

// Something that adds its own drawing on top of a frame, such as the debug UI.
// It is called while the frame is being recorded and is given the command buffer
// to record into. Rendering to the window's image has already begun.
//
// It is also told the pixel format of that image, every time, because the format
// is not fixed: there is none until the window first has an area, and a rebuilt
// swapchain may come back with a different one. A pipeline is built for one
// format, so the overlay must check this before it draws.
//
// If it throws, the frame is abandoned and the exception leaves draw_frame.
using DrawOverlay = std::function<void(vk::CommandBuffer commands, vk::Format target_format)>;

// Draws frames to the window. For now a frame is two flat squares that pass
// through each other and a model in the distance behind them, on a plain
// background, seen through a camera.
class Renderer {
public:
  // The device must have been created with a surface, and must outlive this.
  // The compiled shaders are read from shader_directory. `test_texture` is the
  // picture drawn on one of the squares and `airship` the model drawn behind
  // them. Both are copied to the GPU and are not needed afterwards.
  Renderer(const Device &device, core::Extent size, const std::filesystem::path &shader_directory,
           const TextureSource &test_texture, const ModelSource &airship);
  // Waits for the GPU to finish before the Vulkan objects are destroyed.
  ~Renderer();

  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  // Tells the renderer the window's new size in pixels. The swapchain is rebuilt
  // at the start of the next frame.
  void resize(core::Extent size);

  // Draws and presents one frame, waiting for the display's refresh. Returns
  // false if nothing could be drawn: the window has no area or is hidden, or the
  // swapchain has to be rebuilt first. The caller should then wait a little itself.
  //
  // view_projection takes world positions to clip space: a camera's projection
  // matrix multiplied by its view matrix (see airship.scene). `sun` lights
  // everything drawn.
  bool draw_frame(Colour clear, const glm::mat4 &view_projection, const Sun &sun,
                  const DrawOverlay &overlay = {});

private:
  // The pipeline and the depth image are handed over, not read from the
  // members: draw_frame has just made sure both exist, and a reference says so
  // where an optional member would have to be taken on trust.
  void record(const Swapchain::Image &target, const Pipeline &pipeline, const Image &depth,
              Colour clear, const DrawOverlay &overlay);

  const Device *m_device;
  Swapchain m_swapchain;
  core::Extent m_size;
  bool m_rebuild = false;

  // Commands are recorded into a buffer and submitted to the GPU as a batch.
  // Buffers are allocated from a pool, which owns their memory.
  vk::raii::CommandPool m_pool{nullptr};
  vk::raii::CommandBuffer m_commands{nullptr};
  // A semaphore orders work on the GPU; a fence lets the CPU wait for the GPU.
  vk::raii::Semaphore m_image_available{nullptr};
  vk::raii::Fence m_frame_done{nullptr};

  // The shader code is kept, because the pipeline is built for one image format
  // and has to be built again if the swapchain's format changes.
  std::vector<std::uint32_t> m_shader_code;
  std::optional<Pipeline> m_pipeline;
  // What every draw of a frame shares: the camera's matrix, written afresh
  // each frame.
  vk::raii::DescriptorSetLayout m_frame_layout;
  FrameUniforms m_frame;
  // The scene so far: a square with a colour at each corner, and a larger one
  // standing across it that shows the test texture.
  Mesh m_coloured_square;
  Mesh m_white_square;
  // Every draw reads a texture, because there is one pipeline. A square with
  // no picture of its own uses a single white pixel, which changes nothing
  // when multiplied in.
  vk::raii::Sampler m_sampler;
  vk::raii::DescriptorSetLayout m_material_layout;
  Texture m_white_texture;
  Texture m_test_texture;
  Material m_plain;
  Material m_textured;
  // The placeholder airship, some way off behind the squares.
  Model m_airship;
  // One depth per pixel of the window: how far away the nearest thing drawn
  // there so far is. Made to match the swapchain's size, and made again when
  // that changes.
  std::optional<Image> m_depth;
};

} // namespace airship::gfx
