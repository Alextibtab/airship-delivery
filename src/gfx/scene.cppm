export module airship.gfx:scene;

import std;
import glm;
import vulkan;
import :device;
import :model;
import :pipeline;
import :solid;

export namespace airship::gfx {

// Everything a frame draws, in memory, on its way to becoming a Scene: models,
// each with the place it stands in the world. Like ModelSource it is plain
// data, filled in by whoever decides what is to be seen.
struct SceneSource {
  struct Item {
    ModelSource model;
    // Where the model is in the world: takes the model's own space to world
    // space.
    glm::mat4 placement{1.0F};
  };

  // Drawn in this order. With a depth buffer the order does not change the
  // picture, only how much work is thrown away: nearest first is cheapest.
  std::vector<Item> items;
};

// A scene on the GPU: what Renderer::draw_frame draws. The renderer does not
// decide what is in it.
//
// The device and the surroundings must outlive the scene. A scene may be
// destroyed at any time, even while a frame that draws it is in flight: its
// models are not destroyed with it but handed to the device's queue
// (Device::retired), which destroys them once those frames have been drawn.
class Scene {
public:
  // Copies everything in `source` to the GPU, waiting for it. Throws Error if
  // a model cannot be made (see Model). Take the surroundings from the
  // renderer that will draw the scene: Renderer::surroundings.
  Scene(const Device &device, const SceneSource &source, const ModelSurroundings &surroundings);
  ~Scene();

  Scene(const Scene &) = delete;
  Scene &operator=(const Scene &) = delete;

  [[nodiscard]] std::size_t item_count() const { return m_items.size(); }
  // How many draws a frame of this scene is: every part of every model.
  [[nodiscard]] std::size_t part_count() const;

  // Where an item is: the matrix that takes its model's own space to world
  // space. Throws Error if there is no such item.
  [[nodiscard]] const glm::mat4 &placement(std::size_t item) const;
  // Moves an item, from the next frame recorded. Nothing on the GPU changes:
  // a placement is sent again with every draw, so moving things costs nothing
  // more than leaving them still. Throws Error if there is no such item.
  void place(std::size_t item, const glm::mat4 &placement);

  // Where an item was in the last frame drawn of this scene, which is where
  // it is now unless it has been moved since. For smooth edges
  // (docs/notes/anti-aliasing.md): a thing that moves by itself has to be
  // followed from frame to frame, and the camera's own moving does not say
  // where it went. Throws Error if there is no such item.
  [[nodiscard]] const glm::mat4 &placement_before(std::size_t item) const;
  // Whether an item is anywhere other than where it was in that frame.
  [[nodiscard]] bool moved(std::size_t item) const;
  // Says that a frame showing the scene as it is now has been handed to the
  // GPU: from here on, where everything is now is where it was. The renderer
  // calls this (Renderer::draw_frame); nothing else should. A frame that was
  // not drawn does not count, so that "before" is always what the last
  // picture showed. That holds as long as nothing moves between the scene
  // being recorded and this being called, which is why a frame's overlay may
  // not move things (DrawOverlay).
  void frame_drawn();

  // Records the commands that draw every model. `pipelines` holds one for
  // each Look, in the enum's order, and the one for Look::Lit must be the
  // pipeline bound at that point.
  void draw(const vk::raii::CommandBuffer &commands,
            std::span<const Pipeline, look_count> pipelines) const;
  // Records the commands that draw the shape of every model and nothing
  // else, for a pass that keeps only depths: a shadow map. `pipeline` must
  // be the pipeline bound at that point.
  void draw_shapes(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const;
  // Records the commands that draw the shape of every model that has moved
  // since the last frame drawn (`moved`), each sent where it is and where it
  // was, and nothing for the rest: for the pass that draws how far things
  // moved (shaders/moved.slang). `pipeline` must be the pipeline bound at that
  // point, built for that pass (PipelineOptions::movement).
  void draw_moved(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const;

  // Every part's solid, placed where the part is now: what a SolidScene is
  // built from each frame, for following rays through the scene. Everything
  // that draw_shapes draws is in it, in the same order. Empty on a GPU that
  // does not follow rays.
  [[nodiscard]] std::vector<PlacedSolid> placed_solids() const;

private:
  struct Item {
    Model model;
    glm::mat4 placement;
    // Where it was in the last frame drawn.
    glm::mat4 before;
  };

  const Device *m_device;
  std::vector<Item> m_items;
};

} // namespace airship::gfx
