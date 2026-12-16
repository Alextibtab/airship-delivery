export module airship.gfx:material;

import std;
import vulkan;
import :device;
import :texture;

export namespace airship::gfx {

// A sampler is the set of rules for reading a texture: what to return between
// two pixels, between two mip levels, and beyond the picture's edge. This one
// blends smoothly in all three senses, repeats the picture beyond its edge, and
// keeps textures sharp when seen at a shallow angle (anisotropic filtering).
// One sampler serves any number of textures.
[[nodiscard]] vk::raii::Sampler create_sampler(const Device &device);

// Describes what a Material gives the shaders: its pictures, each with the
// sampler, read by the fragment shader. A pipeline is built against this
// description, and every material drawn with that pipeline is made from the
// same one. docs/notes/vulkan.md ("Giving a shader a texture") explains the
// parts.
[[nodiscard]] vk::raii::DescriptorSetLayout create_material_layout(const Device &device);

// The pictures a material is made of. All of them are laid over the mesh the
// same way, by its corners' places on the texture, and each is multiplied
// with a number sent with the draw (DrawConstants), so one white pixel stands
// for "no picture": it leaves the number as it is.
struct MaterialPictures {
  // The surface's colour. A picture of colours: ColourSpace::Srgb.
  const Texture &base_colour;
  // What the surface is made of at each place on it, packed as glTF packs it:
  // green is how rough and blue is how metallic, each from 0 to 1. Red and
  // alpha are not read. These are plain numbers, not colours, so the picture
  // is ColourSpace::Linear; read as a colour, a half would come out as about
  // a fifth.
  const Texture &metal_rough;
  // Which way the surface faces at each place on it, to give a flat triangle
  // bumps, scratches and seams that catch the light (a "normal map"). Red,
  // green and blue from 0 to 1 stand for a direction's three parts from -1
  // to 1: along the mesh's tangent, along the third direction (see
  // Vertex::tangent), and straight out of the surface. So a flat place is a
  // pale blue, about (0.5, 0.5, 1). Plain numbers: ColourSpace::Linear. It
  // is read only when the draw says how strongly to apply it
  // (DrawConstants::material), so the white pixel can stand in here too.
  const Texture &normal;
};

// What a surface is drawn with: its pictures.
//
// The device, textures and sampler must outlive the material, and the GPU
// must have finished any work that uses it before it is destroyed.
class Material {
public:
  // `layout` comes from create_material_layout.
  Material(const Device &device, vk::DescriptorSetLayout layout, const MaterialPictures &pictures,
           vk::Sampler sampler);

  // Makes this the material that the draw commands recorded after it use.
  // `pipeline_layout` is that of the pipeline they are drawn with.
  void bind(const vk::raii::CommandBuffer &commands, vk::PipelineLayout pipeline_layout) const;

private:
  // Descriptor sets are allocated from a pool, as command buffers are. A pool
  // per material is wasteful and will not last, but there are two materials.
  vk::raii::DescriptorPool m_pool{nullptr};
  vk::raii::DescriptorSet m_set{nullptr};
};

} // namespace airship::gfx
