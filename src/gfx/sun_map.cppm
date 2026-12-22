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
  // How many maps there are, each of that size: one for each of the stretches
  // a view's shadows may be divided among (Shadows::maps). At least 1.
  std::uint32_t maps = most_cascades;
  // What the pipeline is built against, as for any that draws meshes.
  vk::DescriptorSetLayout frame_layout;
  vk::DescriptorSetLayout material_layout;
};

// The sun's pictures of a scene: for each pixel, how far from the sun the
// nearest thing is. There are several, kept as one stack, so that a view's
// shadows can be divided among them (gfx::cascades). It owns the image and
// the pipeline that draws to it. docs/notes/shadows.md ("Drawing the map")
// has the reasoning.
//
// The device must outlive this, and the GPU must have finished any work that
// uses it before it is destroyed.
class SunMap {
public:
  // Throws Error if `pixels` is under least_map_pixels or over what the
  // GPU's images may have along a side, or there are no maps.
  SunMap(const Device &device, const SunMapOptions &options);

  // Records the passes that draw `scene`'s shapes into the maps: one pass
  // for each of `values`, into the first map, the second and so on. Each of
  // `values` is frame values in which the camera's matrix is the sun's for
  // that map (SunView::world_to_map), made with the frame layout this was.
  // What the maps not drawn hold afterwards is not to be relied on, unless
  // there are no `values` at all, when nothing is done.
  //
  // Called outside any other pass. The maps are left ready to be read by a
  // shader. The viewport and scissor are left as a map's, so a pass recorded
  // after this one sets its own. Throws Error if there are more `values`
  // than maps.
  //
  // The maps may be drawn by every frame in flight, like the image the scene
  // is drawn to: the GPU draws frames one after another, and each draws the
  // maps afresh before it reads them.
  void draw(const vk::raii::CommandBuffer &commands, std::span<const FrameUniforms> values,
            const Scene &scene) const;

  // The maps, as the layers of one image. Depth runs from 1, nearest the
  // sun, down to 0, which is also what a pixel nothing was drawn to holds.
  // Every map holds that everywhere until the first `draw`, so maps that
  // were never drawn say nothing is in shadow.
  [[nodiscard]] const Image &depths() const { return m_depths; }
  // The maps as a shader that lights surfaces reads them: a stack, read by a
  // place and which map. The sampler does the comparison: handed a place on
  // a map and a depth, it answers how much of what it read there is no
  // nearer the sun than that, from 0 to 1. Off the edge of a map it reads 0,
  // the furthest there is, so nothing there is in shadow.
  [[nodiscard]] ShadowSource source() const {
    return {.depths = m_depths.view(), .sampler = *m_sampler};
  }
  [[nodiscard]] std::uint32_t pixels() const { return m_depths.extent().width; }
  [[nodiscard]] std::uint32_t maps() const { return m_depths.layers(); }
  // Each map as a grey picture, for showing (the debug panel): white nearest
  // the sun, black furthest. Read without comparing, in the layout a shader
  // reads, which the maps are in whenever no pass is drawing them. They are
  // to be read through a sampler that blends neighbouring pixels; on a GPU
  // that cannot blend depths there are none.
  [[nodiscard]] std::span<const vk::ImageView> pictures() const { return m_shown_handles; }

private:
  // A pass for each of the first `count` maps, with `shapes` called in the
  // middle of each, told which map it is, to draw what there is.
  void record(const vk::raii::CommandBuffer &commands, std::uint32_t count,
              const std::function<void(std::uint32_t)> &shapes) const;

  Pipeline m_pipeline;
  Image m_depths;
  // Each map on its own, to draw to: each has a pass of its own, and the
  // image's own view is of the whole stack. (Vulkan can draw to several
  // layers in one pass, with a geometry shader or multiview to say which
  // triangle goes to which. A pass for each needs neither.)
  std::vector<vk::raii::ImageView> m_each;
  // The same, read as grey (pictures), and their plain handles.
  std::vector<vk::raii::ImageView> m_shown;
  std::vector<vk::ImageView> m_shown_handles;
  vk::raii::Sampler m_sampler;
};

} // namespace airship::gfx
