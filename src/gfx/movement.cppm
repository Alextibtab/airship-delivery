export module airship.gfx:movement;

import std;
import vulkan;
import :commands;
import :device;
import :frame;
import :memory;
import :pipeline;
import :scene;

export namespace airship::gfx {

struct MovementOptions {
  // shaders/moved.slang, compiled.
  std::span<const std::uint32_t> code;
  // The depths of the scene the picture is of: an image of depth_format that
  // can be drawn to. The picture is made the same size. It must outlive this.
  const Image *depths = nullptr;
  // What the pipeline is built against, as for any that draws meshes.
  vk::DescriptorSetLayout frame_layout;
  vk::DescriptorSetLayout material_layout;
};

// The picture of how far each thing that moves by itself went across the
// screen since the last frame, and the pass that draws it. With smooth edges
// each frame is mixed into the ones before it, read from where each place
// was; for most of the picture the camera's two views say where that is, and
// this says what to add for a thing that did not stay where it was.
// docs/notes/anti-aliasing.md ("Things that move by themselves") has the
// reasoning.
//
// The device must outlive this, and the GPU must have finished any work that
// uses it before it is destroyed.
class Movement {
public:
  // Throws Error if there are no depths or they are not of depth_format.
  Movement(const Device &device, const MovementOptions &options);

  // Records the pass: the picture is emptied, and every thing in `scene`
  // that has moved since the last frame drawn (Scene::moved) is drawn into
  // it where it is in view.
  //
  // Called outside any other pass, after the pass that drew `scene` to the
  // depths, with the depths kept and still in the layout they were drawn in
  // (eDepthAttachmentOptimal). They are read and left as they were. `values`
  // are the frame values the scene was drawn with: its `view_projection`, to
  // the last digit, so that the depths agree, and in `view_before` the
  // camera's matrix for the last frame drawn. They must have been made with
  // the frame layout this was.
  //
  // The picture is left ready to be read by a shader, and the viewport and
  // scissor as the picture's.
  void draw(const vk::raii::CommandBuffer &commands, const FrameUniforms &values,
            const Scene &scene) const;

  // The picture. Each pixel holds how far the thing seen there moved by
  // itself: across in the first number and down in the second, counted in
  // pictures, so that 1 is the picture's whole width or height. It is what a
  // place on the thing has to have added to where the camera's two views say
  // it was, to give where it really was. Where nothing that moved is in
  // view it holds nothing, 0 and 0; and `not_in_view` where the place was
  // behind the camera. Until the first `draw` it holds anything.
  [[nodiscard]] const Image &picture() const { return m_picture; }

private:
  Pipeline m_pipeline;
  const Image *m_depths;
  Image m_picture;
};

} // namespace airship::gfx
