module airship.demo;

import std;
import glm;

namespace airship::demo {

namespace {

// The renderer does not know about image and model files, nor the loaders
// about the GPU. These two functions carry what was loaded from one to the
// other.

// The pixels are not copied: the image must outlive what is returned.
gfx::TextureSource texture_source(const assets::Image &image) {
  return {
      .extent = {.width = static_cast<std::uint32_t>(image.size.width),
                 .height = static_cast<std::uint32_t>(image.size.height)},
      .pixels = image.pixels,
  };
}

// The model must outlive what is returned, because of its textures.
gfx::ModelSource model_source(const assets::Model &model) {
  gfx::ModelSource source;
  for (const assets::ModelMesh &mesh : model.meshes) {
    gfx::ModelSource::Mesh &result = source.meshes.emplace_back();
    result.vertices.reserve(mesh.vertices.size());
    for (const assets::ModelVertex &vertex : mesh.vertices) {
      // The corners are white, so the colour seen is the material's.
      result.vertices.push_back({
          .position = {vertex.position.x, vertex.position.y, vertex.position.z},
          .colour = {1.0F, 1.0F, 1.0F},
          .uv = {vertex.uv.x, vertex.uv.y},
          .normal = {vertex.normal.x, vertex.normal.y, vertex.normal.z},
      });
    }
    result.indices = mesh.indices;
    if (const std::optional<std::size_t> index = mesh.material) {
      const assets::ModelMaterial &material = model.materials[*index];
      result.colour = material.base_colour;
      result.texture = material.base_colour_image;
    }
  }
  for (const assets::Image &image : model.images) {
    source.textures.push_back(texture_source(image));
  }
  // A node can hold several meshes; each is a part of its own.
  for (const assets::ModelNode &node : model.nodes) {
    for (const std::size_t mesh : node.meshes) {
      source.parts.push_back({.mesh = mesh, .transform = node.transform});
    }
  }
  return source;
}

// A square one metre across, standing upright at the world's origin and facing
// +Z: four corners, and two triangles that share the corners on one diagonal.
// Positions are in metres with +Y up. tools/render-smoke.sh checks the picture
// this produces.
constexpr std::array coloured_square{
    gfx::Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}}, // top left, red
    gfx::Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},  // top right, green
    gfx::Vertex{.position = {0.5F, -0.5F, 0.0F},
                .colour = {0.0F, 0.0F, 1.0F}}, // bottom right, blue
    gfx::Vertex{.position = {-0.5F, -0.5F, 0.0F},
                .colour = {1.0F, 1.0F, 0.0F}}, // bottom left, yellow
};
constexpr std::array white_square{
    // The whole texture, the right way up: its top left corner on the
    // square's top left, and so on round.
    gfx::Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 0.0F}},
    gfx::Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 0.0F}},
    gfx::Vertex{.position = {0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 1.0F}},
    gfx::Vertex{.position = {-0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 1.0F}},
};
// Each triangle's corners are listed anticlockwise as seen from +Z, the side
// the squares' normals point to. That is how the GPU tells a triangle's front
// from its back, and the shader lights the two sides differently.
constexpr std::array<std::uint32_t, 6> square_indices{0, 3, 2, 2, 1, 0};

// A model of one square. `texture` is the picture on it, if it has one.
gfx::ModelSource square(std::span<const gfx::Vertex> corners,
                        std::optional<gfx::TextureSource> texture = std::nullopt) {
  gfx::ModelSource source;
  gfx::ModelSource::Mesh &mesh = source.meshes.emplace_back();
  mesh.vertices.assign(corners.begin(), corners.end());
  mesh.indices.assign(square_indices.begin(), square_indices.end());
  if (texture) {
    source.textures.push_back(*texture);
    mesh.texture = 0;
  }
  source.parts.push_back({.mesh = 0});
  return source;
}

// The sky every scene has so far: the blue of a clear mid-morning.
gfx::Colour clear_sky() {
  return gfx::Colour::from_srgb(0x6c, 0xa6, 0xd9);
}

// Two squares that pass through each other, and the airship in the distance
// behind them: one of everything the renderer could do by the time it had a
// sun. tools/render-smoke.sh checks the picture this produces.
Setup squares_and_airship(const Resources &resources) {
  Setup setup;
  // The coloured square sits at the world's origin, so its placement is the
  // matrix that changes nothing.
  setup.content.items.push_back({.model = square(coloured_square)});

  // The white square shows the test texture. It is enlarged to a metre and a
  // half and turned a quarter turn about the vertical axis, so that it stands
  // across the coloured one and passes through it. From any viewpoint half of
  // each square is then in front of half of the other, which only a depth
  // test per pixel can draw correctly. It is listed second on purpose: without
  // the depth test it would cover the half of the coloured square that is in
  // front of it.
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});
  setup.content.items.push_back({.model = square(white_square, texture_source(resources.checker)),
                                 .placement = glm::scale(turned, glm::vec3{1.5F})});

  // The airship is 44 metres beyond the squares and 20 below them, which from
  // the starting camera is to the right of the squares and about a third of
  // the window wide. It is turned so that it is seen from the front left, with
  // its nose towards the squares. tools/render-smoke.sh checks points on it,
  // so the two must be changed together.
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, -20.0F, -44.0F});
  setup.content.items.push_back(
      {.model = model_source(resources.airship),
       .placement = glm::rotate(moved, glm::radians(140.0F), glm::vec3{0.0F, 1.0F, 0.0F})});

  setup.sky = clear_sky();
  // The sun is left as gfx::Sun starts: mid-morning, up and to the right of
  // the camera. The camera is a little to the right of and above the origin,
  // two metres back, turned to face it. tools/render-smoke.sh relies on both.
  setup.camera_position = {1.2F, 0.9F, 2.0F};
  setup.camera_target = {0.0F, 0.0F, 0.0F};
  return setup;
}

// One model alone, standing on the world's origin with its nose to the north
// (-Z), seen from ahead of it and to its left. `middle` is the height of the
// point looked at, and the camera is 34 m from it: right for something about
// 30 m long.
Setup model_alone(const assets::Model &model, float middle) {
  Setup setup;
  setup.content.items.push_back({.model = model_source(model)});
  setup.sky = clear_sky();
  // The sun is in the west, on the camera's side, so the side that is seen is
  // the side that is lit.
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(290.0F), .elevation = glm::radians(50.0F)});
  setup.camera_target = {0.0F, middle, 0.0F};
  setup.camera_position = setup.camera_target + glm::vec3{-20.0F, 8.5F, -26.0F};
  return setup;
}

// The placeholder airship, which is 11 m tall.
Setup airship_alone(const Resources &resources) {
  return model_alone(resources.airship, 5.5F);
}

// The detailed airship, which is 14.65 m tall.
Setup detailed_airship_alone(const Resources &resources) {
  return model_alone(resources.detailed_airship, 7.3F);
}

constexpr std::array entries{
    Entry{.name = "squares-and-airship",
          .title = "Squares and airship",
          .about = "Colour, a texture, depth, a model and sunlight in one picture.",
          .build = squares_and_airship},
    Entry{.name = "airship",
          .title = "Airship",
          .about = "The placeholder airship alone, close enough to look round.",
          .build = airship_alone},
    Entry{.name = "detailed-airship",
          .title = "Detailed airship",
          .about = "The detailed airship alone: many parts, twelve materials, no pictures.",
          .build = detailed_airship_alone},
};

} // namespace

Resources load_resources(const std::filesystem::path &asset_directory) {
  return {
      .checker = assets::load_image(asset_directory / "textures/uv-checker.png"),
      .airship = assets::load_model(asset_directory / "models/airship.glb"),
      .detailed_airship = assets::load_model(asset_directory / "models/airship-mk2.glb"),
  };
}

std::span<const Entry> scenes() {
  return entries;
}

const Entry *find_scene(std::string_view name) {
  const auto found = std::ranges::find(entries, name, &Entry::name);
  return found == entries.end() ? nullptr : &*found;
}

} // namespace airship::demo
