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
  if (surroundings.white == nullptr) {
    throw Error{"A model needs the white texture, for the pictures its meshes do not have."};
  }
  // Checked before anything is copied to the GPU, so that a model that cannot
  // be drawn costs nothing.
  for (const ModelSource::Part &part : source.parts) {
    if (part.mesh >= source.meshes.size()) {
      throw Error{std::format("A model part uses mesh {}, and the model has {}.", part.mesh,
                              source.meshes.size())};
    }
  }
  // A picture of colours is stored so that the GPU turns its numbers into
  // real brightness on reading them; one of plain numbers must be left alone.
  // Using either as the other draws without complaint and looks wrong, so it
  // is refused here.
  const auto check = [&](std::optional<std::size_t> texture, ColourSpace wanted,
                         std::string_view use) {
    if (!texture) {
      return;
    }
    if (*texture >= source.textures.size()) {
      throw Error{std::format("A model mesh uses texture {}, and the model has {}.", *texture,
                              source.textures.size())};
    }
    if (source.textures[*texture].colour_space != wanted) {
      throw Error{std::format("A model mesh uses texture {} for {}, which needs a texture of {}.",
                              *texture, use,
                              wanted == ColourSpace::Srgb ? "colours (ColourSpace::Srgb)"
                                                          : "plain numbers (ColourSpace::Linear)")};
    }
  };
  for (const ModelSource::Mesh &mesh : source.meshes) {
    check(mesh.texture, ColourSpace::Srgb, "its colour");
    check(mesh.metal_rough_texture, ColourSpace::Linear, "how metallic and rough it is");
    check(mesh.normal_texture, ColourSpace::Linear, "which way its surface faces");
    if (mesh.normal_texture && !std::isfinite(mesh.normal_scale)) {
      throw Error{"A model mesh applies its picture of bumps by an amount that is not a number."};
    }
  }

  // Reserved so that each of these vectors gets its memory once. A Material
  // refers to its Textures' images on the GPU, not to the Texture objects, so
  // the objects may be moved about freely.
  m_meshes.reserve(source.meshes.size());
  m_surfaces.reserve(source.meshes.size());
  if (device.traces_rays()) {
    m_solids.reserve(source.meshes.size());
  }
  m_textures.reserve(source.textures.size());
  for (const TextureSource &texture : source.textures) {
    m_textures.emplace_back(
        device, texture.pixels,
        TextureOptions{.extent = texture.extent, .colour_space = texture.colour_space});
  }
  // A material is made for each different set of pictures, not for each
  // mesh: meshes that use the same ones share it. The key is the pictures'
  // indices, with nothing where the white pixel stands in.
  using Pictures = std::array<std::optional<std::size_t>, 3>;
  std::map<Pictures, std::size_t> made;
  const auto picture = [&](std::optional<std::size_t> texture) -> const Texture & {
    return texture ? m_textures[*texture] : *surroundings.white;
  };
  for (const ModelSource::Mesh &mesh : source.meshes) {
    m_meshes.emplace_back(device, mesh.vertices, mesh.indices);
    // Its shape for following rays through, where the GPU can: built here,
    // once, like the mesh itself.
    if (device.traces_rays()) {
      m_solids.emplace_back(device, m_meshes.back());
    }
    std::optional<std::size_t> material;
    if (mesh.texture || mesh.metal_rough_texture || mesh.normal_texture) {
      const auto [found, is_new] =
          made.try_emplace(Pictures{mesh.texture, mesh.metal_rough_texture, mesh.normal_texture},
                           m_materials.size());
      if (is_new) {
        m_materials.emplace_back(device, surroundings.material_layout,
                                 MaterialPictures{.base_colour = picture(mesh.texture),
                                                  .metal_rough = picture(mesh.metal_rough_texture),
                                                  .normal = picture(mesh.normal_texture)},
                                 surroundings.sampler);
      }
      material = found->second;
    }
    m_surfaces.push_back({
        .colour = mesh.colour,
        // With no picture of bumps, none are applied, whatever the mesh says.
        .made_of = {mesh.metallic, mesh.roughness, mesh.normal_texture ? mesh.normal_scale : 0.0F,
                    0.0F},
        .emissive = glm::vec4{mesh.emissive, 0.0F},
        .material = material,
        .look = mesh.look == Look::Lit && !mesh.double_sided ? Look::LitFrontOnly : mesh.look,
    });
  }
}

vk::Format Model::texture_format(std::size_t texture) const {
  if (texture >= m_textures.size()) {
    throw Error{
        std::format("A model of {} textures has no texture {}.", m_textures.size(), texture)};
  }
  return m_textures[texture].format();
}

namespace {

// Whether a placement mirrors what it places: it turns a triangle's corners
// the other way round, and so which side of it is its front.
bool mirrors(const glm::mat4 &placement) {
  return glm::determinant(glm::mat3{placement}) < 0.0F;
}

} // namespace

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
    const glm::mat4 placed = placement * part.transform;
    pipeline.sides(commands, surface.look == Look::LitFrontOnly, mirrors(placed));
    pipeline.push(commands, {.model = placed,
                             .colour = surface.colour,
                             .material = surface.made_of,
                             .emissive = surface.emissive});
    const Material &material = surface.material ? m_materials[*surface.material] : *m_plain;
    material.bind(commands, pipeline.layout());
    m_meshes[part.mesh].draw(commands);
  }
}

void Model::draw_shapes(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline,
                        const glm::mat4 &placement) const {
  for (const ModelSource::Part &part : m_parts) {
    // The rest of the constants are for shaders that colour things in.
    pipeline.push(commands, DrawConstants{.model = placement * part.transform});
    m_meshes[part.mesh].draw(commands);
  }
}

void Model::place_solids(const glm::mat4 &placement, std::vector<PlacedSolid> &into) const {
  if (m_solids.empty()) {
    return;
  }
  for (const ModelSource::Part &part : m_parts) {
    into.push_back(
        {.solid = m_solids[part.mesh].address(), .placement = placement * part.transform});
  }
}

void Model::draw_moved(const vk::raii::CommandBuffer &commands, const Pipeline &pipeline,
                       const glm::mat4 &placement, const glm::mat4 &before) const {
  for (const ModelSource::Part &part : m_parts) {
    // Its sides as the scene's pass drew them, so that what was not drawn
    // there writes nothing here.
    const glm::mat4 placed = placement * part.transform;
    pipeline.sides(commands, m_surfaces[part.mesh].look == Look::LitFrontOnly, mirrors(placed));
    // A part keeps its place in the model, so it moved as the model did.
    pipeline.push(commands,
                  MovedConstants{.model = placed, .model_before = before * part.transform});
    m_meshes[part.mesh].draw(commands);
  }
}

} // namespace airship::gfx
