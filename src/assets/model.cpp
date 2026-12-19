module;

// fastgltf reads the glTF file format: it unpacks the file and turns its
// description of the model into C++ structures. What it does not do is promise
// that the numbers in a damaged file are safe to follow, so every index and
// every range of bytes is checked here before it is used. This is the only
// file that includes it.
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <fastgltf/types.hpp>

module airship.assets;

import std;
import glm;
import :file;

namespace airship::assets {

namespace {

// The file being decoded and the name to call it in error messages.
struct Source {
  const fastgltf::Asset &asset;
  std::string_view name;
};

[[noreturn]] void refuse(std::string_view name, std::string_view problem) {
  throw Error{std::format("{} {}.", name, problem)};
}

[[noreturn]] void refuse_damaged(std::string_view name) {
  refuse(name, "is damaged: it refers to data that is not in the file");
}

// A glTF file keeps its numbers in "buffers" (for a .glb, one block at the end
// of the file), divided into "buffer views" (a range of bytes), which are read
// through "accessors" (so many values of such a type, starting here).
//
// fastgltf asks this for a buffer view's bytes each time it reads an accessor.
// Its own version trusts the file; this one checks that the range is inside
// the buffer.
struct CheckedBytes {
  std::string_view name;

  std::span<const std::byte> operator()(const fastgltf::Asset &asset, std::size_t index) const {
    if (index >= asset.bufferViews.size()) {
      refuse_damaged(name);
    }
    const fastgltf::BufferView &view = asset.bufferViews[index];
    if (view.bufferIndex >= asset.buffers.size()) {
      refuse_damaged(name);
    }
    // The data of a buffer can be in several places. In a .glb it is in the
    // file itself, which fastgltf presents in one of these three ways.
    const std::span<const std::byte> bytes = std::visit(
        fastgltf::visitor{
            [](const fastgltf::sources::Array &array) -> std::span<const std::byte> {
              return {array.bytes.data(), array.bytes.size_bytes()};
            },
            [](const fastgltf::sources::Vector &vector) -> std::span<const std::byte> {
              return {vector.bytes.data(), vector.bytes.size()};
            },
            [](const fastgltf::sources::ByteView &bytes_in_file) -> std::span<const std::byte> {
              return {bytes_in_file.bytes.data(), bytes_in_file.bytes.size()};
            },
            [this](const auto &) -> std::span<const std::byte> {
              refuse(name, "keeps some of its data in another file; only a .glb that holds "
                           "everything itself is read");
            },
        },
        asset.buffers[view.bufferIndex].data);
    if (view.byteOffset > bytes.size() || view.byteLength > bytes.size() - view.byteOffset) {
      refuse_damaged(name);
    }
    return bytes.subspan(view.byteOffset, view.byteLength);
  }
};

// The accessor with this index, having checked that it holds values of the
// expected shape and that all of them are inside the file. `what` names the
// values in the message.
//
// After this the accessor's count can be believed: that many values really
// are there, so the count is at most the size of the file. Callers size their
// vectors by it, and must not do that with a number the file merely claims.
const fastgltf::Accessor &checked_accessor(const Source &source, std::size_t index,
                                           fastgltf::AccessorType type, std::string_view what) {
  const fastgltf::Asset &asset = source.asset;
  if (index >= asset.accessors.size()) {
    refuse_damaged(source.name);
  }
  const fastgltf::Accessor &accessor = asset.accessors[index];
  if (accessor.type != type) {
    refuse(source.name, std::format("has {} of the wrong kind", what));
  }
  // A "sparse" accessor stores only the values that differ from a base. No
  // exporter we use writes them for meshes.
  if (accessor.sparse.has_value() || !accessor.bufferViewIndex.has_value()) {
    refuse(source.name, std::format("stores its {} sparsely, which is not read", what));
  }
  // The view's bytes, which CheckedBytes refuses to give unless the whole view
  // is inside the data the file really has. The view's own length is only what
  // the file says.
  const std::span<const std::byte> bytes =
      CheckedBytes{source.name}(asset, *accessor.bufferViewIndex);
  const fastgltf::BufferView &view = asset.bufferViews[*accessor.bufferViewIndex];
  // Values are `stride` bytes apart and each is `element` bytes long. The
  // arithmetic is arranged so that no number from the file is multiplied or
  // added before it has been compared with the number of bytes.
  const std::size_t element = fastgltf::getElementByteSize(accessor.type, accessor.componentType);
  const std::size_t stride = view.byteStride.has_value() ? *view.byteStride : element;
  if (element == 0 || stride < element || accessor.count == 0 ||
      accessor.byteOffset > bytes.size()) {
    refuse_damaged(source.name);
  }
  const std::size_t room = bytes.size() - accessor.byteOffset;
  if (room < element || accessor.count - 1 > (room - element) / stride) {
    refuse_damaged(source.name);
  }
  return accessor;
}

// Takes `count` things of `each` bytes out of `room`, the memory the decoded
// model may still use, and refuses the file if there is not that much left.
void take(std::size_t &room, std::size_t count, std::size_t each, std::string_view name) {
  if (count > room / each) {
    refuse(name, "is too large: decoded, it would take more memory than a model may");
  }
  room -= count * each;
}

// The bytes of one of the file's pictures, still encoded (as a PNG, say).
std::span<const std::byte> image_bytes(const Source &source, const fastgltf::Image &image) {
  const std::string_view name = source.name;
  // glTF knows several picture formats. Ours is PNG; `None` means the file
  // did not say, and the decoder will find out.
  const auto check_format = [name](fastgltf::MimeType format) {
    if (format != fastgltf::MimeType::PNG && format != fastgltf::MimeType::None) {
      refuse(name, "has a picture that is not a PNG; only PNG pictures are read");
    }
  };
  return std::visit(
      fastgltf::visitor{
          // The usual case in a .glb: the picture is a range of the file's data.
          [&](const fastgltf::sources::BufferView &view) -> std::span<const std::byte> {
            check_format(view.mimeType);
            return CheckedBytes{name}(source.asset, view.bufferViewIndex);
          },
          // fastgltf can also hand over a picture's bytes themselves. That
          // is how a picture written into the description as text arrives,
          // and a file with one of those is refused before it is parsed
          // (see decode_model), so these two are not expected here.
          [&](const fastgltf::sources::Array &array) -> std::span<const std::byte> {
            check_format(array.mimeType);
            return {array.bytes.data(), array.bytes.size_bytes()};
          },
          [&](const fastgltf::sources::Vector &vector) -> std::span<const std::byte> {
            check_format(vector.mimeType);
            return {vector.bytes.data(), vector.bytes.size()};
          },
          [&](const auto &) -> std::span<const std::byte> {
            refuse(name, "keeps a picture in another file; only a .glb that holds everything "
                         "itself is read");
          },
      },
      image.data);
}

// Reads the file's materials. Pictures are decoded the first time a material
// uses one, so that two materials with the same picture share it. What they
// take is taken out of `room`.
void read_materials(const Source &source, Model &model, std::size_t &room) {
  const fastgltf::Asset &asset = source.asset;
  // Every picture must be a PNG kept inside the file, whether or not a
  // material uses it, so that a model which breaks the rule is refused
  // wherever it breaks it. This looks only at where each picture is kept and
  // what it says it is; nothing is decoded.
  for (const fastgltf::Image &image : asset.images) {
    static_cast<void>(image_bytes(source, image));
  }
  // For each picture in the file, where it went in model.images.
  std::vector<std::optional<std::size_t>> decoded(asset.images.size());
  // A material names a "texture", which names a picture and the rules for
  // reading it. The rules are not read: the renderer has one sampler. This
  // gives the picture's place in model.images, decoding it if this is its
  // first use.
  const auto picture_of = [&](const fastgltf::TextureInfo &texture) {
    if (texture.texCoordIndex != 0) {
      refuse(source.name, "has a material that uses a second set of texture coordinates, "
                          "which is not read");
    }
    if (texture.textureIndex >= asset.textures.size()) {
      refuse_damaged(source.name);
    }
    const auto &image = asset.textures[texture.textureIndex].imageIndex;
    if (!image.has_value()) {
      refuse(source.name, "has a texture whose picture is not a PNG");
    }
    if (*image >= asset.images.size()) {
      refuse_damaged(source.name);
    }
    if (!decoded[*image].has_value()) {
      Image picture = decode_image(image_bytes(source, asset.images[*image]),
                                   std::format("Picture {} in {}", *image, source.name));
      // A PNG can unpack to thousands of times its size in the file, so a
      // model's pictures count too. This one is counted once it is decoded,
      // which is when its size is known; decode_image has its own limit on
      // what a single picture may be.
      take(room, 1, sizeof(Image), source.name);
      take(room, picture.pixels.size(), 1, source.name);
      decoded[*image] = model.images.size();
      model.images.push_back(std::move(picture));
    }
    return *decoded[*image];
  };
  for (const fastgltf::Material &material : asset.materials) {
    const auto &colour = material.pbrData.baseColorFactor;
    const auto &glow = material.emissiveFactor;
    ModelMaterial result{
        .name = std::string{material.name},
        .base_colour = {colour.x(), colour.y(), colour.z(), colour.w()},
        .base_colour_image = std::nullopt,
        .metallic = static_cast<float>(material.pbrData.metallicFactor),
        .roughness = static_cast<float>(material.pbrData.roughnessFactor),
        .metal_rough_image = std::nullopt,
        .normal_image = std::nullopt,
        .normal_scale = 1.0F,
        .emissive = {glow.x(), glow.y(), glow.z()},
        .double_sided = material.doubleSided,
    };
    // The format says both run from 0 to 1, and the lighting maths divides by
    // expressions of them. Written this way round so that a value that is not
    // a number at all, which compares false with everything, is refused too.
    const auto from_zero_to_one = [](float value) { return value >= 0.0F && value <= 1.0F; };
    if (!from_zero_to_one(result.metallic) || !from_zero_to_one(result.roughness)) {
      refuse(source.name, "has a material whose metalness or roughness is not between 0 and 1");
    }
    const auto is_light = [](float value) { return value >= 0.0F && std::isfinite(value); };
    if (!is_light(result.emissive.r) || !is_light(result.emissive.g) ||
        !is_light(result.emissive.b)) {
      refuse(source.name, "has a material that gives off a negative or endless amount of light");
    }
    if (const auto &texture = material.pbrData.baseColorTexture; texture.has_value()) {
      result.base_colour_image = picture_of(*texture);
    }
    if (const auto &texture = material.pbrData.metallicRoughnessTexture; texture.has_value()) {
      result.metal_rough_image = picture_of(*texture);
    }
    if (const auto &texture = material.normalTexture; texture.has_value()) {
      result.normal_image = picture_of(*texture);
      result.normal_scale = static_cast<float>(texture->scale);
      if (!std::isfinite(result.normal_scale)) {
        refuse(source.name, "has a material whose bump map is applied by an amount that is not "
                            "a number");
      }
    }
    take(room, 1, sizeof(ModelMaterial), source.name);
    take(room, material.name.size(), 1, source.name);
    model.materials.push_back(std::move(result));
  }
}

// glTF calls this a "primitive": a set of triangles with one material. What
// the mesh takes is taken out of `room` before it is set aside.
ModelMesh read_mesh(const Source &source, const fastgltf::Primitive &primitive, std::size_t &room) {
  const std::string_view name = source.name;
  if (primitive.type != fastgltf::PrimitiveType::Triangles) {
    refuse(name, "has a mesh that is not made of separate triangles");
  }
  // The values each corner has are called "attributes", and are found by name.
  const auto attribute = [&](std::string_view attribute_name, fastgltf::AccessorType type,
                             std::string_view what) -> const fastgltf::Accessor * {
    const auto *const found = primitive.findAttribute(attribute_name);
    return found == primitive.attributes.end()
               ? nullptr
               : &checked_accessor(source, found->accessorIndex, type, what);
  };
  const auto *const positions = attribute("POSITION", fastgltf::AccessorType::Vec3, "positions");
  const auto *const normals = attribute("NORMAL", fastgltf::AccessorType::Vec3, "normals");
  const auto *const uvs =
      attribute("TEXCOORD_0", fastgltf::AccessorType::Vec2, "texture coordinates");
  const auto *const tangents = attribute("TANGENT", fastgltf::AccessorType::Vec4, "tangents");
  if (positions == nullptr) {
    refuse(name, "has a mesh with no positions");
  }
  // The format lets a file leave normals out and have the reader work them
  // out. We do not, yet: every exporter can write them.
  if (normals == nullptr) {
    refuse(name, "has a mesh with no normals; export it with normals");
  }
  if (normals->count != positions->count || (uvs != nullptr && uvs->count != positions->count) ||
      (tangents != nullptr && tangents->count != positions->count)) {
    refuse(name, "has a mesh whose corners do not all have the same values");
  }

  ModelMesh mesh;
  if (primitive.materialIndex.has_value()) {
    if (*primitive.materialIndex >= source.asset.materials.size()) {
      refuse_damaged(name);
    }
    // Materials are read in the file's order, so the index means the same.
    mesh.material = *primitive.materialIndex;
    // A bump map says which way the surface leans "to the right across the
    // picture", and only tangents say which way that is on the mesh. The
    // format lets a file leave them out and have the reader work them out,
    // by a method that takes a library of its own (MikkTSpace). We do not,
    // yet: Blender's exporter can write them.
    if (source.asset.materials[*primitive.materialIndex].normalTexture.has_value() &&
        tangents == nullptr) {
      refuse(name, "has a mesh with a bump map and no tangents; export it with tangents");
    }
  }
  take(room, positions->count, sizeof(ModelVertex), name);
  mesh.vertices.resize(positions->count);
  const CheckedBytes bytes{name};
  // fastgltf converts whatever number type the file used into floats.
  using fastgltf::math::fvec2;
  using fastgltf::math::fvec3;
  fastgltf::iterateAccessorWithIndex<fvec3>(
      source.asset, *positions,
      [&](const fvec3 &value, std::size_t i) {
        mesh.vertices[i].position = {value.x(), value.y(), value.z()};
      },
      bytes);
  fastgltf::iterateAccessorWithIndex<fvec3>(
      source.asset, *normals,
      [&](const fvec3 &value, std::size_t i) {
        mesh.vertices[i].normal = {value.x(), value.y(), value.z()};
      },
      bytes);
  if (uvs != nullptr) {
    fastgltf::iterateAccessorWithIndex<fvec2>(
        source.asset, *uvs,
        [&](const fvec2 &value, std::size_t i) { mesh.vertices[i].uv = {value.x(), value.y()}; },
        bytes);
  }
  if (tangents != nullptr) {
    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(
        source.asset, *tangents,
        [&](const fastgltf::math::fvec4 &value, std::size_t i) {
          const glm::vec4 tangent{value.x(), value.y(), value.z(), value.w()};
          // The first three are a direction, which nothing is not, and the
          // fourth only ever says "as it is" or "mirrored". A file that
          // breaks either rule was made wrongly. The shader would cope, by
          // leaving the place flat or stretching the bumps, but without a
          // word; so the file is refused, and says why.
          const float length = glm::length(glm::vec3{tangent});
          if (!(length > 1e-6F) || !std::isfinite(length) ||
              (tangent.w != 1.0F && tangent.w != -1.0F)) {
            refuse(name, "has a mesh with a tangent that has no length, or whose fourth number "
                         "is neither 1 nor -1");
          }
          mesh.vertices[i].tangent = tangent;
        },
        bytes);
  }

  if (primitive.indicesAccessor.has_value()) {
    const fastgltf::Accessor &indices = checked_accessor(source, *primitive.indicesAccessor,
                                                         fastgltf::AccessorType::Scalar, "indices");
    // The format allows three number types for indices, all whole and never
    // negative. fastgltf does not check this, and would convert anything else
    // to an index: a fraction would be cut short without a word, and for a
    // float too large to fit the conversion is undefined.
    using fastgltf::ComponentType;
    if (indices.componentType != ComponentType::UnsignedByte &&
        indices.componentType != ComponentType::UnsignedShort &&
        indices.componentType != ComponentType::UnsignedInt) {
      refuse(name, "has indices of the wrong kind");
    }
    take(room, indices.count, sizeof(std::uint32_t), name);
    mesh.indices.reserve(indices.count);
    fastgltf::iterateAccessor<std::uint32_t>(
        source.asset, indices, [&](std::uint32_t index) { mesh.indices.push_back(index); }, bytes);
  } else {
    // No indices means the vertices are already in drawing order.
    take(room, mesh.vertices.size(), sizeof(std::uint32_t), name);
    mesh.indices.resize(mesh.vertices.size());
    std::ranges::iota(mesh.indices, 0U);
  }
  if (mesh.indices.size() % 3 != 0) {
    refuse(name, "has a mesh whose indices do not make whole triangles");
  }
  if (std::ranges::any_of(mesh.indices,
                          [&](std::uint32_t index) { return index >= mesh.vertices.size(); })) {
    refuse(name, "has a mesh with a triangle that uses a vertex that is not there");
  }
  return mesh;
}

// Both libraries store a matrix column by column, so this is a plain copy.
glm::mat4 to_glm(const fastgltf::math::fmat4x4 &matrix) {
  glm::mat4 result{};
  for (int column = 0; column < 4; ++column) {
    for (int row = 0; row < 4; ++row) {
      result[column][row] = matrix[static_cast<std::size_t>(column)][static_cast<std::size_t>(row)];
    }
  }
  return result;
}

// Checks that the file's nodes are trees: no node has two parents and none is
// its own ancestor. Every node is checked, those outside the scene that is
// read as well, so that a file which breaks the format's rule is refused
// wherever it breaks it.
void check_node_trees(const Source &source) {
  const auto &nodes = source.asset.nodes;
  std::vector<bool> has_parent(nodes.size(), false);
  for (const fastgltf::Node &node : nodes) {
    for (const std::size_t child : node.children) {
      if (child >= nodes.size()) {
        refuse_damaged(source.name);
      }
      if (has_parent[child]) {
        refuse(source.name, "is damaged: one of its nodes has two parents");
      }
      has_parent[child] = true;
    }
  }
  // Now that no node has two parents, walking down from the nodes that have
  // none reaches every node that is part of a tree, once each. A node that is
  // not reached has a parent and yet hangs from no root: it is on a loop.
  std::vector<std::size_t> pending;
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    if (!has_parent[i]) {
      pending.push_back(i);
    }
  }
  std::size_t reached = 0;
  while (!pending.empty()) {
    const std::size_t next = pending.back();
    pending.pop_back();
    ++reached;
    pending.append_range(nodes[next].children);
  }
  if (reached != nodes.size()) {
    refuse(source.name, "is damaged: one of its nodes is its own ancestor");
  }
}

// A file's camera, placed by `transform`, or nothing for one without
// perspective.
std::optional<ModelCamera> read_camera(const Source &source, const fastgltf::Camera &camera,
                                       const glm::mat4 &transform) {
  const auto *const perspective = std::get_if<fastgltf::Camera::Perspective>(&camera.camera);
  if (perspective == nullptr) {
    return std::nullopt;
  }
  // The format's own checks (validate) do not look at the numbers.
  // A number too large for a float arrives as one without end, which the
  // comparisons let through, so those are asked after by name.
  if (!(perspective->yfov > 0.0F && perspective->yfov < glm::pi<float>()) ||
      !(perspective->znear > 0.0F) || !std::isfinite(perspective->znear) ||
      (perspective->zfar.has_value() &&
       (!(*perspective->zfar > perspective->znear) || !std::isfinite(*perspective->zfar))) ||
      (perspective->aspectRatio.has_value() &&
       (!(*perspective->aspectRatio > 0.0F) || !std::isfinite(*perspective->aspectRatio)))) {
    refuse(source.name, "has a camera that cannot see anything");
  }
  return ModelCamera{
      .name = std::string{camera.name},
      .transform = transform,
      .vertical_fov = perspective->yfov,
      .aspect = perspective->aspectRatio.has_value()
                    ? std::optional<float>{*perspective->aspectRatio}
                    : std::nullopt,
      .near = perspective->znear,
      .far =
          perspective->zfar.has_value() ? std::optional<float>{*perspective->zfar} : std::nullopt,
  };
}

// A file's light, placed by `transform`.
ModelLight read_light(const Source &source, const fastgltf::Light &light,
                      const glm::mat4 &transform) {
  const glm::vec3 colour{light.color[0], light.color[1], light.color[2]};
  if (!glm::all(glm::greaterThanEqual(colour, glm::vec3{0.0F})) ||
      !std::isfinite(colour.r + colour.g + colour.b) || !(light.intensity >= 0.0F) ||
      !std::isfinite(light.intensity)) {
    refuse(source.name, "has a light whose colour or brightness is not a number of light");
  }
  const LightKind kind = light.type == fastgltf::LightType::Directional ? LightKind::Directional
                         : light.type == fastgltf::LightType::Spot      ? LightKind::Spot
                                                                        : LightKind::Point;
  return ModelLight{.name = std::string{light.name},
                    .kind = kind,
                    .colour = colour,
                    .intensity = light.intensity,
                    .transform = transform};
}

// Walks the tree of nodes from the scene's roots, multiplying each node's
// transform onto its parent's, and records the nodes that have a mesh, and
// the cameras and lights the nodes place, in `model`. `meshes_of[i]` lists
// the Model::meshes made from the file's mesh i. What they take is taken out
// of `room`.
void read_nodes(const Source &source, const std::vector<std::vector<std::size_t>> &meshes_of,
                Model &model, std::size_t &room) {
  const fastgltf::Asset &asset = source.asset;
  if (asset.scenes.empty()) {
    refuse(source.name, "has no scene");
  }
  const std::size_t scene = asset.defaultScene.has_value() ? *asset.defaultScene : 0;
  if (scene >= asset.scenes.size()) {
    refuse_damaged(source.name);
  }

  // A list of nodes still to visit takes the place of a function that calls
  // itself, which a long enough chain of nodes could run out of stack. The
  // children go on in reverse so that they come off in the file's order.
  struct Pending {
    std::size_t node;
    glm::mat4 parent;
  };
  std::vector<Pending> pending;
  for (const std::size_t root : asset.scenes[scene].nodeIndices | std::views::reverse) {
    pending.push_back({.node = root, .parent = glm::mat4{1.0F}});
  }
  // The nodes are known to be trees (check_node_trees), so a node can only be
  // reached twice if the scene itself is wrong: it names a node twice, or one
  // that hangs from another.
  std::vector<bool> seen(asset.nodes.size(), false);
  std::vector<ModelNode> &nodes = model.nodes;
  while (!pending.empty()) {
    const Pending next = pending.back();
    pending.pop_back();
    if (next.node >= asset.nodes.size()) {
      refuse_damaged(source.name);
    }
    if (seen[next.node]) {
      refuse(source.name, "is damaged: its scene names a node twice, or one that has a parent");
    }
    seen[next.node] = true;

    const fastgltf::Node &node = asset.nodes[next.node];
    const glm::mat4 transform = next.parent * to_glm(fastgltf::getLocalTransformMatrix(node));
    if (node.meshIndex.has_value()) {
      if (*node.meshIndex >= meshes_of.size()) {
        refuse_damaged(source.name);
      }
      // Each node keeps its own copy of the list, so many nodes using one
      // mesh of many parts would add up to far more than the file's size.
      const std::vector<std::size_t> &meshes = meshes_of[*node.meshIndex];
      take(room, 1, sizeof(ModelNode), source.name);
      take(room, meshes.size(), sizeof(std::size_t), source.name);
      take(room, node.name.size(), 1, source.name);
      nodes.push_back({
          .name = std::string{node.name},
          .transform = transform,
          .meshes = meshes,
      });
    }
    if (node.cameraIndex.has_value()) {
      if (*node.cameraIndex >= asset.cameras.size()) {
        refuse_damaged(source.name);
      }
      if (std::optional<ModelCamera> camera =
              read_camera(source, asset.cameras[*node.cameraIndex], transform)) {
        take(room, 1, sizeof(ModelCamera) + camera->name.size(), source.name);
        model.cameras.push_back(std::move(*camera));
      }
    }
    if (node.lightIndex.has_value()) {
      if (*node.lightIndex >= asset.lights.size()) {
        refuse_damaged(source.name);
      }
      ModelLight light = read_light(source, asset.lights[*node.lightIndex], transform);
      take(room, 1, sizeof(ModelLight) + light.name.size(), source.name);
      model.lights.push_back(std::move(light));
    }
    for (const std::size_t child : node.children | std::views::reverse) {
      pending.push_back({.node = child, .parent = transform});
    }
  }
}

// fastgltf's own check of the file, validate(), follows a few of the file's
// indexes without first asking whether they are in range (seen in version
// 0.9.1): the two buffer views of a sparse accessor, and an animation's
// samplers and their accessors. This checks those, and runs before it. The
// loader reads none of them itself; the point is only that validate() must
// not be what reads outside an array.
void check_what_validation_follows(const Source &source) {
  const fastgltf::Asset &asset = source.asset;
  for (const fastgltf::Accessor &accessor : asset.accessors) {
    if (accessor.sparse.has_value() &&
        (accessor.sparse->indicesBufferView >= asset.bufferViews.size() ||
         accessor.sparse->valuesBufferView >= asset.bufferViews.size())) {
      refuse_damaged(source.name);
    }
  }
  for (const fastgltf::Animation &animation : asset.animations) {
    for (const fastgltf::AnimationChannel &channel : animation.channels) {
      if (channel.samplerIndex >= animation.samplers.size()) {
        refuse_damaged(source.name);
      }
    }
    for (const fastgltf::AnimationSampler &sampler : animation.samplers) {
      if (sampler.inputAccessor >= asset.accessors.size() ||
          sampler.outputAccessor >= asset.accessors.size()) {
        refuse_damaged(source.name);
      }
    }
  }
}

// The description of the model: the JSON text that follows a .glb file's
// twelve-byte header and the eight-byte header of its first part. Empty if the
// file is not laid out like that, in which case fastgltf refuses it.
std::string_view description_of(std::span<const std::byte> file) {
  constexpr std::size_t start = 20;
  constexpr std::uint32_t json_part = 0x4E4F534A; // The letters "JSON".
  if (file.size() < start) {
    return {};
  }
  // Numbers in the file are stored lowest byte first.
  const auto number_at = [&](std::size_t offset) {
    std::uint32_t number = 0;
    for (std::size_t i = 0; i < 4; ++i) {
      number |= std::to_integer<std::uint32_t>(file[offset + i]) << (8 * i);
    }
    return number;
  };
  if (number_at(16) != json_part) {
    return {};
  }
  const std::span<const std::byte> text =
      file.subspan(start, std::min<std::size_t>(number_at(12), file.size() - start));
  return {reinterpret_cast<const char *>(text.data()), text.size()};
}

// Whether any quoted text in a piece of JSON begins with `prefix`. JSON lets
// any character be written as an escape (\u0064 is the letter d), so each text
// is compared with its escapes undone.
bool has_text_beginning(std::string_view json, std::string_view prefix) {
  // What an escape that cannot be part of the prefix is turned into.
  constexpr unsigned no_match = 0x110000;
  std::size_t i = 0;
  while (i < json.size()) {
    if (json[i++] != '"') {
      continue;
    }
    // Inside a text, up to the next quote that is not escaped.
    std::size_t matched = 0;
    bool matches = true;
    while (i < json.size() && json[i] != '"') {
      unsigned character = static_cast<unsigned char>(json[i++]);
      if (character == '\\' && i < json.size()) {
        character = static_cast<unsigned char>(json[i++]);
        if (character == 'u') {
          // Four digits in base sixteen give the character's number.
          const std::string_view digits = json.substr(i, 4);
          const char *const end = digits.data() + digits.size();
          unsigned number = 0;
          const auto result = std::from_chars(digits.data(), end, number, 16);
          const bool read = digits.size() == 4 && result.ec == std::errc{} && result.ptr == end;
          character = read ? number : no_match;
          i += digits.size();
        } else if (character != '"' && character != '\\' && character != '/') {
          // The rest (\n and so on) stand for characters that are not letters.
          character = no_match;
        }
      }
      if (matches && matched < prefix.size()) {
        matches = character == static_cast<unsigned char>(prefix[matched]);
        matched += matches ? 1 : 0;
      }
    }
    if (matches && matched == prefix.size()) {
      return true;
    }
    ++i;
  }
  return false;
}

} // namespace

Model decode_model(std::span<const std::byte> file, std::string_view name,
                   std::size_t decoded_byte_limit) {
  if (file.empty()) {
    refuse(name, "is empty");
  }
  if (file.size() > max_model_file_bytes) {
    refuse(name, std::format("is too large to be a model: {} bytes", file.size()));
  }
  // A description may hold data written out as text, in a "data:" URI.
  // fastgltf decodes those while it parses, before anything here can check
  // them, and its decoder (0.9.1) trusts the length of the text: one that is
  // too short makes it write past the end of its own memory. So a file with
  // one never reaches it. Nothing is lost: a .glb keeps its data in its binary
  // part. Any text at all that begins "data:" counts, which errs towards
  // refusing.
  if (has_text_beginning(description_of(file), "data:")) {
    refuse(name, "keeps some of its data as text in its description; only a .glb that holds "
                 "all of it in its binary part is read");
  }
  // fastgltf reports failure through an error code in the value it returns,
  // not by throwing.
  // Its messages end with a full stop, and ours put them in brackets.
  const auto reason = [](fastgltf::Error error) {
    std::string_view message = fastgltf::getErrorMessage(error);
    if (message.ends_with('.')) {
      message.remove_suffix(1);
    }
    return message;
  };
  auto data = fastgltf::GltfDataBuffer::FromBytes(file.data(), file.size());
  if (data.error() != fastgltf::Error::None) {
    refuse(name, std::format("could not be read ({})", reason(data.error())));
  }
  // The empty path is the folder to look in for separate data files, which a
  // .glb does not have. One optional extension of the format is switched on,
  // the one that places lights (KHR_lights_punctual); a file that needs any
  // other is refused here.
  fastgltf::Parser parser{fastgltf::Extensions::KHR_lights_punctual};
  auto parsed = parser.loadGltfBinary(data.get(), std::filesystem::path{});
  if (parsed.error() != fastgltf::Error::None) {
    refuse(name, std::format("is not a binary glTF (.glb) model that can be read ({})",
                             reason(parsed.error())));
  }
  const fastgltf::Asset &asset = parsed.get();
  const Source source{.asset = asset, .name = name};
  check_what_validation_follows(source);
  if (const fastgltf::Error error = fastgltf::validate(asset); error != fastgltf::Error::None) {
    refuse(name, std::format("does not follow the glTF format ({})", reason(error)));
  }
  check_node_trees(source);

  Model model;
  std::size_t room = decoded_byte_limit;
  read_materials(source, model, room);
  // A mesh in the file is a list of primitives; each becomes a ModelMesh.
  std::vector<std::vector<std::size_t>> meshes_of(asset.meshes.size());
  for (std::size_t i = 0; i < asset.meshes.size(); ++i) {
    for (const fastgltf::Primitive &primitive : asset.meshes[i].primitives) {
      meshes_of[i].push_back(model.meshes.size());
      model.meshes.push_back(read_mesh(source, primitive, room));
    }
  }
  read_nodes(source, meshes_of, model, room);
  return model;
}

Model load_model(const std::filesystem::path &path) {
  return decode_model(read_file(path, "model", max_model_file_bytes), path.string());
}

} // namespace airship::assets
