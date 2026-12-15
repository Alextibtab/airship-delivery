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
      result.metallic = material.metallic;
      result.roughness = material.roughness;
      result.emissive = material.emissive;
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

// The first triangle: a metre wide and a metre tall, upright at the world's
// origin and facing +Z, with a colour at each corner. Positions are in metres
// with +Y up.
constexpr std::array triangle_corners{
    gfx::Vertex{.position = {0.0F, 0.5F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}}, // top, red
    gfx::Vertex{.position = {0.5F, -0.5F, 0.0F},
                .colour = {0.0F, 1.0F, 0.0F}}, // bottom right, green
    gfx::Vertex{.position = {-0.5F, -0.5F, 0.0F},
                .colour = {0.0F, 0.0F, 1.0F}}, // bottom left, blue
};
constexpr std::array<std::uint32_t, 3> triangle_indices{0, 2, 1};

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

// A model of one flat shape: its corners, and three numbers for each triangle
// saying which corners it joins. `texture` is the picture on it, if it has one.
gfx::ModelSource flat_shape(std::span<const gfx::Vertex> corners,
                            std::span<const std::uint32_t> indices,
                            std::optional<gfx::TextureSource> texture = std::nullopt) {
  gfx::ModelSource source;
  gfx::ModelSource::Mesh &mesh = source.meshes.emplace_back();
  mesh.vertices.assign(corners.begin(), corners.end());
  mesh.indices.assign(indices.begin(), indices.end());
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

// Light that is the same on every surface whichever way it faces: nothing from
// the sun, and white from the sky. A surface then shows its own colour and
// nothing else, which is how everything was drawn before there was a sun.
gfx::Sun no_shading() {
  gfx::Sun sun;
  sun.colour = {0.0F, 0.0F, 0.0F};
  sun.ambient = {1.0F, 1.0F, 1.0F};
  return sun;
}

// What the scenes below are assembled from. Each scene is one stage the
// renderer went through, and has what the stage before it had and one thing
// more.

// The camera squarely in front of the origin. Its view is 60 degrees from
// bottom to top, so from this far back two metres of height fill the window
// and a shape a metre tall fills half of it. That is the size the first
// triangle and square had when there was no camera, and their corners were
// given as places in the window.
void seen_face_on(Setup &setup) {
  setup.camera_position = {0.0F, 0.0F, 1.0F / std::tan(glm::radians(30.0F))};
  setup.camera_target = {0.0F, 0.0F, 0.0F};
}

// The camera a little to the right of and above the origin, two metres back,
// turned to face it. tools/render-smoke.sh relies on this.
void seen_from_the_side(Setup &setup) {
  setup.camera_position = {1.2F, 0.9F, 2.0F};
  setup.camera_target = {0.0F, 0.0F, 0.0F};
}

// The coloured square sits at the world's origin, so its placement is the
// matrix that changes nothing.
void add_coloured_square(Setup &setup) {
  setup.content.items.push_back({.model = flat_shape(coloured_square, square_indices)});
}

// The white square, with a picture on it if one is given. It is enlarged to a
// metre and a half and turned a quarter turn about the vertical axis, so that
// it stands across the coloured one and passes through it. From any viewpoint
// half of each square is then in front of half of the other, which only a
// depth test per pixel can draw correctly. It is added second on purpose:
// without the depth test it would cover the half of the coloured square that
// is in front of it.
void add_crossing_square(Setup &setup, std::optional<gfx::TextureSource> texture = std::nullopt) {
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});
  setup.content.items.push_back({.model = flat_shape(white_square, square_indices, texture),
                                 .placement = glm::scale(turned, glm::vec3{1.5F})});
}

// The airship is 44 metres beyond the squares and 20 below them, which from
// the side camera is to the right of the squares and about a third of the
// window wide. It is turned so that it is seen from the front left, with its
// nose towards the squares. tools/render-smoke.sh checks points on it, so the
// two must be changed together.
void add_distant_airship(Setup &setup, const Resources &resources) {
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, -20.0F, -44.0F});
  setup.content.items.push_back(
      {.model = model_source(resources.airship),
       .placement = glm::rotate(moved, glm::radians(140.0F), glm::vec3{0.0F, 1.0F, 0.0F})});
}

// A scene with nothing in it yet: the sky, no shading, the camera face on.
Setup empty_stage() {
  Setup setup;
  setup.sky = clear_sky();
  setup.sun = no_shading();
  seen_face_on(setup);
  return setup;
}

// Stage 1: the window is filled with one colour and nothing is drawn.
Setup clear_colour(const Resources & /*resources*/) {
  return empty_stage();
}

// Stage 2: one triangle.
Setup triangle(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  setup.content.items.push_back({.model = flat_shape(triangle_corners, triangle_indices)});
  return setup;
}

// Stage 3: a square, which is two triangles that share two corners.
Setup indexed_square(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  return setup;
}

// Stage 4: the square seen from somewhere, with distance making things small.
Setup through_a_camera(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  seen_from_the_side(setup);
  return setup;
}

// Stage 5: a second square through the first.
Setup depth(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  add_crossing_square(setup);
  seen_from_the_side(setup);
  return setup;
}

// Stage 6: a picture on the second square.
Setup texture(const Resources &resources) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  add_crossing_square(setup, texture_source(resources.checker));
  seen_from_the_side(setup);
  return setup;
}

// Stage 7: a model from a file, in the distance behind the squares.
Setup model(const Resources &resources) {
  Setup setup = texture(resources);
  add_distant_airship(setup, resources);
  return setup;
}

// Stage 8: the same lit by the sun, which is left as gfx::Sun starts:
// mid-morning, up and to the right of the camera. One of everything the
// renderer can do so far. tools/render-smoke.sh checks the picture this
// produces, and relies on the sun and the camera being as they are.
Setup sunlight(const Resources &resources) {
  Setup setup = model(resources);
  setup.sun = gfx::Sun{};
  return setup;
}

// Stage 9: the same in light as bright as light is. The sun is eight times
// what it was and the sky three times, so most of what is lit is brighter
// than a screen's white, and the picture is brought back into range by a
// tone-mapping curve (docs/notes/tone-mapping.md). Which curve is a matter of
// the look wanted; this is the one that changes colours least. The exposure
// is one stop down, as a camera's would be on so bright a day.
Setup bright_light(const Resources &resources) {
  Setup setup = sunlight(resources);
  setup.sun.colour *= 8.0F;
  setup.sun.ambient *= 3.0F;
  setup.sky.red *= 3.0F;
  setup.sky.green *= 3.0F;
  setup.sky.blue *= 3.0F;
  setup.display.exposure_stops = -1.0F;
  setup.display.tone_map = gfx::ToneMap::Neutral;
  return setup;
}

// A ball a metre across, as rings of points from its top to its bottom, each
// ring `around` points long, with `rings` bands of triangles between them. The
// normals point straight out from the middle, so it is shaded as a round thing
// and not as the flat faces it is made of.
gfx::ModelSource::Mesh ball(std::uint32_t around, std::uint32_t rings) {
  gfx::ModelSource::Mesh mesh;
  // The first point of each ring is made twice, so that every band is a plain
  // strip of four-cornered pieces, and the top and bottom are whole rings of
  // points in one place. That wastes a few points and keeps the sums simple.
  for (std::uint32_t ring = 0; ring <= rings; ++ring) {
    const float down = glm::pi<float>() * static_cast<float>(ring) / static_cast<float>(rings);
    for (std::uint32_t step = 0; step <= around; ++step) {
      const float turn =
          glm::two_pi<float>() * static_cast<float>(step) / static_cast<float>(around);
      const glm::vec3 out{std::sin(down) * std::cos(turn), std::cos(down),
                          std::sin(down) * std::sin(turn)};
      mesh.vertices.push_back({.position = {0.5F * out.x, 0.5F * out.y, 0.5F * out.z},
                               .colour = {1.0F, 1.0F, 1.0F},
                               .normal = {out.x, out.y, out.z}});
    }
  }
  const std::uint32_t row = around + 1;
  for (std::uint32_t ring = 0; ring < rings; ++ring) {
    for (std::uint32_t step = 0; step < around; ++step) {
      const std::uint32_t above = ring * row + step;
      const std::uint32_t below = above + row;
      // Two triangles for each piece, anticlockwise seen from outside. At the
      // top and bottom one of the two has no area, which draws nothing.
      mesh.indices.insert(mesh.indices.end(),
                          {above, above + 1, below, below, above + 1, below + 1});
    }
  }
  return mesh;
}

// A row of the materials scene: one kind of stuff, and how it changes from
// the left end of the row to the right.
struct Stuff {
  glm::vec4 colour;
  float metallic_from;
  float metallic_to;
  float roughness_from;
  float roughness_to;
};

// The colours of the three metals are the figures usually quoted for what
// each reflects head-on, which is what a metal's base colour means.
constexpr std::array material_rows{
    // Red paint, white plastic: not metal, from polished to chalky.
    Stuff{{0.6F, 0.05F, 0.04F, 1.0F}, 0.0F, 0.0F, 0.0F, 1.0F},
    Stuff{{0.8F, 0.8F, 0.8F, 1.0F}, 0.0F, 0.0F, 0.0F, 1.0F},
    // Gold, copper, iron: metal, from polished to chalky.
    Stuff{{1.0F, 0.766F, 0.336F, 1.0F}, 1.0F, 1.0F, 0.0F, 1.0F},
    Stuff{{0.955F, 0.637F, 0.538F, 1.0F}, 1.0F, 1.0F, 0.0F, 1.0F},
    Stuff{{0.56F, 0.57F, 0.58F, 1.0F}, 1.0F, 1.0F, 0.0F, 1.0F},
    // Blue, fairly smooth, from not metal at all to wholly metal.
    Stuff{{0.1F, 0.25F, 0.6F, 1.0F}, 0.0F, 1.0F, 0.35F, 0.35F},
};
// Eleven to a row, so that each is a tenth further along than the last.
constexpr int material_columns = 11;

// Stage 10: what things are made of (docs/notes/materials.md). Rows of balls,
// each row one kind of stuff and each ball a tenth further along than the one
// to its left. Along a row the balls differ in nothing but one number, so
// what is seen is what the number does.
Setup materials(const Resources & /*resources*/) {
  constexpr float apart = 1.25F;
  constexpr float across = 0.5F * (material_columns - 1);
  constexpr float down = 0.5F * (static_cast<float>(material_rows.size()) - 1.0F);

  Setup setup;
  gfx::ModelSource balls;
  for (std::size_t row = 0; row < material_rows.size(); ++row) {
    const Stuff &stuff = material_rows[row];
    for (int column = 0; column < material_columns; ++column) {
      const float along = static_cast<float>(column) / (material_columns - 1);
      gfx::ModelSource::Mesh &mesh = balls.meshes.emplace_back(ball(48, 24));
      mesh.colour = stuff.colour;
      mesh.metallic = std::lerp(stuff.metallic_from, stuff.metallic_to, along);
      mesh.roughness = std::lerp(stuff.roughness_from, stuff.roughness_to, along);
      const glm::vec3 place{apart * (static_cast<float>(column) - across),
                            apart * (down - static_cast<float>(row)), 0.0F};
      balls.parts.push_back(
          {.mesh = balls.meshes.size() - 1, .transform = glm::translate(glm::mat4{1.0F}, place)});
    }
  }
  setup.content.items.push_back({.model = std::move(balls)});
  setup.sky = clear_sky();
  // The sun is behind the camera's left shoulder, so each ball's highlight is
  // on the side that is seen.
  setup.sun.towards = {-0.5F, 0.6F, 0.65F};
  // A highlight is many times brighter than white, and a curve lets it fade
  // out and not end in a flat disc (docs/notes/tone-mapping.md).
  setup.display.tone_map = gfx::ToneMap::Neutral;
  // Face on, and to the left of the middle, which puts the balls in the
  // right-hand two thirds of the window, clear of the debug panel. Seen from
  // far off through a long lens: an ordinary view from close by would draw
  // the balls at the edge as eggs.
  setup.camera_position = {-3.3F, 0.0F, 26.5F};
  setup.camera_target = {-3.3F, 0.0F, 0.0F};
  setup.camera_view = glm::radians(25.0F);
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

// The stages the renderer went through, oldest first, and then the scenes
// that are for looking at one model.
constexpr std::array entries{
    Entry{.name = "clear-colour",
          .title = "1. Clear colour",
          .about = "The window filled with one colour, and nothing drawn in it.",
          .build = clear_colour},
    Entry{.name = "triangle",
          .title = "2. Triangle",
          .about = "One triangle with a colour at each corner, blended across it.",
          .build = triangle},
    Entry{.name = "square",
          .title = "3. Indexed square",
          .about = "A square: four corners shared by two triangles.",
          .build = indexed_square},
    Entry{.name = "camera",
          .title = "4. Camera",
          .about = "The square seen from one side and above, smaller with distance.",
          .build = through_a_camera},
    Entry{.name = "depth",
          .title = "5. Depth",
          .about = "Two squares that pass through each other, each hiding half of the other.",
          .build = depth},
    Entry{.name = "texture",
          .title = "6. Texture",
          .about = "A picture on the second square.",
          .build = texture},
    Entry{.name = "model",
          .title = "7. Model",
          .about = "An airship from a model file behind the squares, in its plain colours.",
          .build = model},
    Entry{.name = "sunlight",
          .title = "8. Sunlight",
          .about = "The same lit by one sun: one of everything so far. The game starts here.",
          .build = sunlight},
    Entry{.name = "bright-light",
          .title = "9. Bright light",
          .about = "The same in light far brighter than a screen's white, brought into range by "
                   "a tone-mapping curve.",
          .build = bright_light},
    Entry{.name = "materials",
          .title = "10. Materials",
          .about = "Rows of balls, each a tenth further along than the last. Paint, plastic, "
                   "gold, copper and iron go from polished to chalky; the blue row from not "
                   "metal to metal.",
          .build = materials},
    Entry{.name = "airship",
          .title = "Airship",
          .about = "The placeholder airship alone, close enough to look round.",
          .build = airship_alone},
    Entry{.name = "detailed-airship",
          .title = "Detailed airship",
          .about = "The detailed airship alone: many parts, twelve materials, no pictures.",
          .build = detailed_airship_alone},
};

// The stage the game starts in. Not the latest: tools/render-smoke.sh checks
// this one's picture point by point.
constexpr std::size_t starting_entry = 7;
static_assert(entries[starting_entry].name == "sunlight");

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

const Entry &starting_scene() {
  return entries[starting_entry];
}

const Entry *find_scene(std::string_view name) {
  const auto found = std::ranges::find(entries, name, &Entry::name);
  return found == entries.end() ? nullptr : &*found;
}

} // namespace airship::demo
