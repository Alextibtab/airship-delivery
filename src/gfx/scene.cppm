export module airship.gfx:scene;

import std;
import glm;
import vulkan;
import :device;
import :model;
import :pipeline;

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
// destroyed at any time, because it first waits for the GPU to finish any
// frame that draws it. (That wait stops everything, which is fine for a scene
// that is replaced now and then, and is what issue #39 will make unnecessary.)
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

  // Records the commands that draw every model with `pipeline`, which must be
  // the pipeline bound at that point.
  void draw(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline) const;

private:
  struct Item {
    Model model;
    glm::mat4 placement;
  };

  const Device *m_device;
  std::vector<Item> m_items;
};

} // namespace airship::gfx
