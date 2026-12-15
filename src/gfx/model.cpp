module airship.gfx;

import std;
import glm;
import vulkan;

namespace airship::gfx {

Model::Model(const Device &device, const ModelSource &source, const ModelSurroundings &surroundings)
    : m_plain{surroundings.plain}, m_parts{source.parts} {
  if (m_plain == nullptr) {
    throw Error{"A model needs the plain material, for its meshes that have no texture."};
  }
  // Checked before anything is copied to the GPU, so that a model that cannot
  // be drawn costs nothing.
  for (const ModelSource::Part &part : source.parts) {
    if (part.mesh >= source.meshes.size()) {
      throw Error{std::format("A model part uses mesh {}, and the model has {}.", part.mesh,
                              source.meshes.size())};
    }
  }
  for (const ModelSource::Mesh &mesh : source.meshes) {
    if (mesh.texture && *mesh.texture >= source.textures.size()) {
      throw Error{std::format("A model mesh uses texture {}, and the model has {}.", *mesh.texture,
                              source.textures.size())};
    }
  }

  // Reserved so that each vector gets its memory once. A Material refers to
  // its Texture's image on the GPU, not to the Texture object, so the objects
  // may be moved about freely.
  m_meshes.reserve(source.meshes.size());
  m_surfaces.reserve(source.meshes.size());
  m_textures.reserve(source.textures.size());
  m_materials.reserve(source.textures.size());
  for (const TextureSource &texture : source.textures) {
    m_textures.emplace_back(device, texture.pixels, TextureOptions{.extent = texture.extent});
    m_materials.emplace_back(device, surroundings.material_layout, m_textures.back(),
                             surroundings.sampler);
  }
  for (const ModelSource::Mesh &mesh : source.meshes) {
    m_meshes.emplace_back(device, mesh.vertices, mesh.indices);
    m_surfaces.push_back({
        .colour = mesh.colour,
        .made_of = {mesh.metallic, mesh.roughness, 0.0F, 0.0F},
        .emissive = glm::vec4{mesh.emissive, 0.0F},
        .material = mesh.texture,
        .look = mesh.look,
    });
  }
}

void Model::draw(const vk::raii::CommandBuffer &commands,
                 std::span<const Pipeline, look_count> pipelines, Look &bound,
                 const glm::mat4 &placement) const {
  for (const ModelSource::Part &part : m_parts) {
    const Surface &surface = m_surfaces[part.mesh];
    const Pipeline &pipeline = pipelines[static_cast<std::size_t>(surface.look)];
    // Parts are drawn in the model's order and not sorted by look. Changing
    // pipeline costs the GPU's driver a little each time, which will matter
    // when a scene mixes many looks; nothing does yet.
    if (surface.look != bound) {
      pipeline.bind(commands);
      bound = surface.look;
    }
    pipeline.push(commands, {.model = placement * part.transform,
                             .colour = surface.colour,
                             .material = surface.made_of,
                             .emissive = surface.emissive});
    const Material &material = surface.material ? m_materials[*surface.material] : *m_plain;
    material.bind(commands, pipeline.layout());
    m_meshes[part.mesh].draw(commands);
  }
}

} // namespace airship::gfx
