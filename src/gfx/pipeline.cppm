export module airship.gfx:pipeline;

import std;
import glm;
import vulkan;
import :device;

export namespace airship::gfx {

// What a Pipeline is built from.
// Which shaders a mesh is drawn with. Everything in the game is Lit; the
// others are the moving colours of the first test scenes
// (shaders/effects.slang), which take no notice of the light. Each is a
// pipeline of its own, since which shaders run is part of what a pipeline is.
enum class Look : std::uint8_t {
  Lit = 0,
  Rings = 1,
  Plasma = 2,
};
inline constexpr std::size_t look_count = 3;

// How much of each corner of a mesh (gfx::Vertex) a vertex shader reads. A
// pipeline should offer a shader only the inputs it declares: the validation
// layers report one that is offered and not read, since the GPU would fetch
// it for nothing. So a shader says here how much it has a use for.
enum class Corners : std::uint8_t {
  // Everything. Only shaders that apply a picture of bumps read the last
  // field, the tangent.
  Whole,
  // Everything but the tangent.
  WithoutTangents,
  // Where the corner is, and nothing else: a shader that draws only depths.
  PlacesOnly,
};

struct PipelineOptions {
  // Compiled shader code holding both entry points (see load_spirv).
  std::span<const std::uint32_t> code;
  const char *vertex_entry = "vertex_main";
  const char *fragment_entry = "fragment_main";
  Corners reads = Corners::Whole;
  // A pipeline that draws depths and no colours, for a shadow map: the code
  // needs no fragment shader, and `fragment_entry` and `target_format` are
  // not looked at. It must be used while drawing to a depth image alone.
  bool depth_only = false;
  // Pushes every depth drawn away from the eye, by this many times as much
  // as the depth changes across one pixel of the image drawn to: nothing for
  // a surface seen face on, more the more it is tilted. A shadow map is
  // drawn with it (docs/notes/shadows.md, "Reading the map").
  float slope_bias = 0.0F;
  // The pixel format of the image that will be drawn to.
  vk::Format target_format = vk::Format::eUndefined;
  // What the shaders are given for the whole frame (create_frame_layout) and
  // what the materials drawn with this pipeline hold (create_material_layout).
  // Both must outlive the pipeline.
  vk::DescriptorSetLayout frame_layout;
  vk::DescriptorSetLayout material_layout;
};

// The values a draw can change without needing another pipeline. They travel as
// "push constants": a few bytes recorded in the command buffer next to the draw
// command, which is the cheapest way to give a shader a small amount of data.
// The shader declares the same struct (DrawConstants in shaders/mesh.slang), and
// the two must be changed together.
struct DrawConstants {
  // Takes a position on the mesh to its place in the world (the "model
  // matrix"). The shader then applies the frame's view and projection
  // (FrameConstants), which are the same for every draw.
  glm::mat4 model{1.0F};
  // Linear red, green, blue, alpha. Every vertex's colour is multiplied by
  // this, so one mesh can be drawn in any colour, and white leaves it as it
  // is. A glTF material's base colour arrives here.
  glm::vec4 colour{1.0F};
  // What the surface is made of. The first number is how metallic it is, from
  // 0 (not metal) to 1 (bare metal), and the second how rough, from 0 (a
  // mirror) to 1 (chalk). The third is how strongly the material's picture
  // of bumps tilts the surface: 1 as the picture says, more to exaggerate,
  // and 0 for a material with no such picture, which then needs no tangents.
  // The fourth is padding.
  glm::vec4 material{0.0F, 1.0F, 0.0F, 0.0F};
  // Light the surface gives off by itself: linear red, green and blue, and
  // one of padding.
  glm::vec4 emissive{0.0F};
};

// A graphics pipeline: the complete recipe for turning vertices into pixels.
// It fixes which shaders run and every setting between them (how triangles are
// assembled and filled, blending, the format of the image drawn to). The GPU
// driver compiles all of that into one object up front, which takes a while, so
// that drawing with it is fast. Anything that must differ between two draws
// needs a second pipeline, with the exception of the few settings left
// "dynamic", here the viewport and scissor, which are set while drawing.
//
// This one draws filled triangles from meshes of gfx::Vertex, with a depth
// test and no blending. It must be used while drawing to a colour image of
// target_format and a depth image of depth_format, or to the depth image
// alone if it was built with depth_only. docs/notes/vulkan.md has the longer explanation.
class Pipeline {
public:
  // The device must outlive the pipeline. The shader code is only needed during
  // construction.
  Pipeline(const Device &device, const PipelineOptions &options);

  [[nodiscard]] vk::Format target_format() const { return m_target_format; }
  // Needed to bind a material for this pipeline's draws (Material::bind).
  [[nodiscard]] vk::PipelineLayout layout() const { return *m_layout; }

  // Makes this the pipeline that the draw commands recorded after it use.
  void bind(const vk::raii::CommandBuffer &commands) const;
  // Sets the values the draw commands recorded after it see.
  void push(const vk::raii::CommandBuffer &commands, const DrawConstants &constants) const;

private:
  // Describes the data a pipeline's shaders read from outside: the push
  // constants and the two descriptor sets.
  vk::raii::PipelineLayout m_layout{nullptr};
  vk::raii::Pipeline m_pipeline{nullptr};
  vk::Format m_target_format;
};

} // namespace airship::gfx

// Not exported: the numbers of the two descriptor sets, for the classes that
// bind them. A set's number is the second argument of `[[vk::binding(b, s)]]`
// in shaders/mesh.slang. What changes least often goes first: binding a set
// leaves the lower-numbered ones in place.
namespace airship::gfx {

inline constexpr std::uint32_t frame_set = 0;
inline constexpr std::uint32_t material_set = 1;

} // namespace airship::gfx
