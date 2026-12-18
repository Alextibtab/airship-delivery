export module airship.gfx:sun_map;

import std;
import vulkan;
import :commands;
import :device;
import :frame;
import :memory;
import :pipeline;
import :scene;

export namespace airship::gfx {

struct SunMapOptions {
  // shaders/shadow.slang, compiled.
  std::span<const std::uint32_t> code;
  // How many pixels the map has along each side. More gives sharper shadows
  // and costs more to draw and to keep: a map of 2048 is 16 megabytes.
  std::uint32_t pixels = 2048;
  // What the pipeline is built against, as for any that draws meshes.
  vk::DescriptorSetLayout frame_layout;
  vk::DescriptorSetLayout material_layout;
};

// The sun's picture of a scene: for each pixel, how far from the sun the
// nearest thing is. It owns the image and the pipeline that draws to it.
// docs/notes/shadows.md ("Drawing the map") has the reasoning.
//
// The device must outlive this, and the GPU must have finished any work that
// uses it before it is destroyed.
class SunMap {
public:
  // Throws Error if `pixels` is under least_map_pixels.
  SunMap(const Device &device, const SunMapOptions &options);

  // Records the pass that draws `scene`'s shapes into the map, replacing
  // whatever was there. `values` are frame values in which the camera's
  // matrix is the sun's (SunView::world_to_map), made with the frame layout
  // this was.
  //
  // Called outside any other pass. The map is left ready to be read by a
  // shader. The viewport and scissor are left as the map's, so a pass
  // recorded after this one sets its own.
  //
  // One map may be drawn by every frame in flight, like the image the scene
  // is drawn to: the GPU draws frames one after another, and each draws the
  // map afresh before it reads it.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &values,
            const Scene &scene) const;

  // The map. Depth runs from 1, nearest the sun, down to 0, which is also
  // what a pixel nothing was drawn to holds. It holds that everywhere until
  // the first `draw`, so a map that was never drawn says nothing is in
  // shadow.
  [[nodiscard]] const Image &depths() const { return m_depths; }
  // The map as a shader that lights surfaces reads it. The sampler does the
  // comparison: handed a place on the map and a depth, it answers how much
  // of what it read there is no nearer the sun than that, from 0 to 1. Off
  // the edge of the map it reads 0, the furthest there is, so nothing there
  // is in shadow.
  [[nodiscard]] ShadowSource source() const {
    return {.depths = m_depths.view(), .sampler = *m_sampler};
  }
  [[nodiscard]] std::uint32_t pixels() const { return m_depths.extent().width; }

private:
  // The pass, with `shapes` called in the middle of it to draw what there is.
  void record(const vk::raii::CommandBuffer &commands, const std::function<void()> &shapes) const;

  Pipeline m_pipeline;
  Image m_depths;
  vk::raii::Sampler m_sampler;
};

} // namespace airship::gfx
