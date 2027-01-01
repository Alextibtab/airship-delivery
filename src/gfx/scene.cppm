export module airship.gfx:scene;

import std;
import glm;
import vulkan;
import :device;
import :model;
import :pipeline;
import :sea_bed;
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
    // The same thing made of fewer, larger triangles, to be drawn in the
    // model's place when it is too far off for the difference to show: a
    // far island drawn with a triangle for every pixel costs far more than
    // it shows. None, for a model that is always drawn as it is.
    struct Coarser {
      ModelSource model{};
      // How many metres across its smallest features are: the spacing of
      // its points. It is drawn once that is no more than a few pixels
      // (coarse_grain_pixels).
      float grain = 0.0F;
    };
    // Finer first.
    std::vector<Coarser> coarser{};
  };

  // Drawn in this order. With a depth buffer the order does not change the
  // picture, only how much work is thrown away: nearest first is cheapest.
  std::vector<Item> items;
  // The ground the scene has near its sea, for the sea to know how deep it
  // is (SeaBed). None, for a scene whose sea meets no ground.
  SeaBedSource sea_bed{};
};

// A scene on the GPU: what Renderer::draw_frame draws. The renderer does not
// decide what is in it.
//
// The device and the surroundings must outlive the scene. A scene may be
// destroyed at any time, even while a frame that draws it is in flight: its
// models are not destroyed with it but handed to the device's queue
// (Device::retired), which destroys them once those frames have been drawn.
// How many pixels the smallest features of a coarser copy may cover before
// the copy is too coarse to stand in for the model (Scene::choose).
inline constexpr float coarse_grain_pixels = 5.0F;

// A ball round something: everything of it is within `radius` of `middle`.
struct Bounds {
  glm::vec3 middle{0.0F};
  float radius = 0.0F;
};

// The smallest ball about the middle of a model's box that holds every
// corner of every part, in the model's own space. Nothing, at the origin,
// for a model with nothing in it.
[[nodiscard]] Bounds bounds_of(const ModelSource &model);

// The same ball once the model is placed in the world: moved with it, and
// as much larger as the placement makes its largest side.
[[nodiscard]] Bounds placed(const Bounds &bounds, const glm::mat4 &placement);

// Whether any of a ball can be in the picture: false only if all of it lies
// beyond one of the picture's four sides. `view_projection` takes the world
// to clip space. How near or far it is does not count, so a ball behind a
// hill is still in view, and one behind the camera is not.
[[nodiscard]] bool in_view(const glm::mat4 &view_projection, const Bounds &bounds);

// How many pixels a metre covers at the nearest point of a ball to the
// camera, in a picture `pixels_high` pixels high. Endless for a camera
// inside the ball.
[[nodiscard]] float pixels_a_metre(const glm::mat4 &view_projection, glm::vec3 eye,
                                   const Bounds &bounds, float pixels_high);

// Which copy of a thing to draw: 0 for the thing itself, or one more than
// the place in `grains` of the coarsest copy whose grain still covers no
// more than coarse_grain_pixels. `grains` are the copies' grains in metres,
// finer first.
[[nodiscard]] std::size_t copy_to_draw(std::span<const float> grains, float pixels_a_metre);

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
  // The ground under the scene's sea on the GPU, or nothing if the scene
  // gave none.
  [[nodiscard]] const SeaBed *sea_bed() const { return m_bed ? &*m_bed : nullptr; }
  // Decides, for the frame about to be drawn, which copy of each item is
  // drawn and whether it is drawn at all: the coarsest copy that still
  // shows no coarser than coarse_grain_pixels from `eye`, and nothing for
  // an item none of which can be in the picture. Everything drawn until the
  // next call goes by it. What is out of the picture is left out of draw
  // and draw_moved only: its shadow may still fall into the picture, so
  // draw_shapes and placed_solids keep it. Until this is first called,
  // every item is drawn as it is.
  void choose(const glm::mat4 &view_projection, glm::vec3 eye, float pixels_high);
  // Which copy of an item was chosen, 0 for the model itself, and whether
  // the item is in the picture. Throws Error if there is no such item.
  [[nodiscard]] std::size_t copy_drawn(std::size_t item) const;
  [[nodiscard]] bool drawn(std::size_t item) const;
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
    // The model itself, then its coarser copies, finer first.
    std::vector<Model> copies;
    // The coarser copies' grains: one fewer than there are copies.
    std::vector<float> grains;
    // The ball round the model, in its own space.
    Bounds bounds;
    glm::mat4 placement{1.0F};
    // Where it was in the last frame drawn.
    glm::mat4 before{1.0F};
    // What choose() decided last: which copy is drawn, and whether any of
    // it can be in the picture.
    std::size_t copy = 0;
    bool in_view = true;

    [[nodiscard]] const Model &model() const { return copies[copy]; }
  };

  const Device *m_device;
  std::vector<Item> m_items;
  std::optional<SeaBed> m_bed;
};

} // namespace airship::gfx
