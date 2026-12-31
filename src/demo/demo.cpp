module airship.demo;

import std;
import glm;

namespace airship::demo {

namespace {

// The pixels are not copied: the image must outlive what is returned.
gfx::TextureSource texture_source(const assets::Image &image,
                                  gfx::ColourSpace colour_space = gfx::ColourSpace::Srgb) {
  return {
      .extent = {.width = static_cast<std::uint32_t>(image.size.width),
                 .height = static_cast<std::uint32_t>(image.size.height)},
      .pixels = image.pixels,
      .colour_space = colour_space,
  };
}

} // namespace

gfx::ModelSource model_source(const assets::Model &model) {
  gfx::ModelSource source;
  // A picture in the file does not say whether it holds colours or plain
  // numbers; the material that uses it does. The renderer has to be told,
  // because it stores the two differently. So a texture is made for each
  // picture in each way it is used: nearly always one, and two for a picture
  // that one material takes its colour from and another its roughness.
  std::map<std::pair<std::size_t, gfx::ColourSpace>, std::size_t> made;
  const auto texture_of = [&](std::optional<std::size_t> image,
                              gfx::ColourSpace as) -> std::optional<std::size_t> {
    if (!image) {
      return std::nullopt;
    }
    if (*image >= model.images.size()) {
      throw assets::Error{std::format("A material uses picture {}, and the model has {}.", *image,
                                      model.images.size())};
    }
    const auto [found, is_new] = made.try_emplace({*image, as}, source.textures.size());
    if (is_new) {
      source.textures.push_back(texture_source(model.images[*image], as));
    }
    return found->second;
  };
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
          .tangent = {vertex.tangent.x, vertex.tangent.y, vertex.tangent.z, vertex.tangent.w},
      });
    }
    result.indices = mesh.indices;
    // A file's mesh with no material of its own has glTF's default one,
    // which is single-sided.
    result.double_sided = false;
    if (const std::optional<std::size_t> index = mesh.material) {
      if (*index >= model.materials.size()) {
        throw assets::Error{std::format("A mesh uses material {}, and the model has {}.", *index,
                                        model.materials.size())};
      }
      const assets::ModelMaterial &material = model.materials[*index];
      result.colour = material.base_colour;
      result.texture = texture_of(material.base_colour_image, gfx::ColourSpace::Srgb);
      result.metallic = material.metallic;
      result.roughness = material.roughness;
      result.metal_rough_texture = texture_of(material.metal_rough_image, gfx::ColourSpace::Linear);
      result.normal_texture = texture_of(material.normal_image, gfx::ColourSpace::Linear);
      result.normal_scale = material.normal_scale;
      result.double_sided = material.double_sided;
      // The loader refuses a file like this; a model made some other way
      // might still be one.
      const bool lacks_tangents =
          std::ranges::any_of(mesh.vertices, [](const assets::ModelVertex &vertex) {
            return glm::vec3{vertex.tangent} == glm::vec3{0.0F};
          });
      if (result.normal_texture && lacks_tangents) {
        throw assets::Error{"A mesh's material has a picture of bumps, and the mesh has corners "
                            "with no tangent to lay it by."};
      }
      result.emissive = material.emissive;
    }
  }
  // A node can hold several meshes; each is a part of its own.
  for (const assets::ModelNode &node : model.nodes) {
    for (const std::size_t mesh : node.meshes) {
      source.parts.push_back({.mesh = mesh, .transform = node.transform});
    }
  }
  return source;
}

namespace {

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

// A cube one metre across about its own middle, each face a colour of its own
// so that it can be told from its neighbours without any shading. The
// colours are real brightness, like every colour given to the renderer, which
// is why the numbers look darker than the faces do. A face has
// four corners of its own, not shared with the faces beside it, because a
// corner carries the way its face points, and the three faces that meet at a
// corner of the cube point three ways.
gfx::ModelSource::Mesh cube() {
  struct Face {
    glm::vec3 out;
    glm::vec3 right;
    glm::vec3 up;
    std::array<float, 3> colour;
  };
  // `right` and `up` are as seen from outside, looking at the face, so that
  // right, up and out make a right-handed set and the corners below go round
  // anticlockwise.
  constexpr std::array faces{
      Face{.out = {0, 0, 1},
           .right = {1, 0, 0},
           .up = {0, 1, 0},
           .colour = {0.80F, 0.05F, 0.04F}}, // front, red
      Face{.out = {0, 0, -1},
           .right = {-1, 0, 0},
           .up = {0, 1, 0},
           .colour = {0.02F, 0.45F, 0.40F}}, // back, teal
      Face{.out = {1, 0, 0},
           .right = {0, 0, -1},
           .up = {0, 1, 0},
           .colour = {0.90F, 0.55F, 0.02F}}, // right, yellow
      Face{.out = {-1, 0, 0},
           .right = {0, 0, 1},
           .up = {0, 1, 0},
           .colour = {0.12F, 0.08F, 0.50F}}, // left, violet
      Face{.out = {0, 1, 0},
           .right = {1, 0, 0},
           .up = {0, 0, -1},
           .colour = {0.85F, 0.85F, 0.80F}}, // top, off-white
      Face{.out = {0, -1, 0},
           .right = {1, 0, 0},
           .up = {0, 0, 1},
           .colour = {0.05F, 0.30F, 0.05F}}, // bottom, green
  };
  gfx::ModelSource::Mesh mesh;
  for (const Face &face : faces) {
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    // Bottom left, bottom right, top right, top left.
    for (const glm::vec2 corner :
         {glm::vec2{-1, -1}, glm::vec2{1, -1}, glm::vec2{1, 1}, glm::vec2{-1, 1}}) {
      const glm::vec3 at = 0.5F * (face.out + corner.x * face.right + corner.y * face.up);
      mesh.vertices.push_back({.position = {at.x, at.y, at.z},
                               .colour = face.colour,
                               .normal = {face.out.x, face.out.y, face.out.z}});
    }
    mesh.indices.insert(mesh.indices.end(),
                        {first, first + 1, first + 2, first, first + 2, first + 3});
  }
  return mesh;
}

// A model of one flat shape: its corners, and three numbers for each triangle
// saying which corners it joins. `texture` is the picture on it, if it has one.
gfx::ModelSource flat_shape(std::span<const gfx::Vertex> corners,
                            std::span<const std::uint32_t> indices,
                            std::optional<gfx::TextureSource> texture = std::nullopt,
                            gfx::Look look = gfx::Look::Lit) {
  gfx::ModelSource source;
  gfx::ModelSource::Mesh &mesh = source.meshes.emplace_back();
  mesh.look = look;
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
  sun.surroundings = gfx::Surroundings::even({1.0F, 1.0F, 1.0F});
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
void add_coloured_square(Setup &setup, gfx::Look look = gfx::Look::Lit) {
  setup.content.items.push_back(
      {.model = flat_shape(coloured_square, square_indices, std::nullopt, look)});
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

// Stage 2: one triangle. It is the plain triangle every renderer starts with,
// drawn by a shader that sets its colours moving (shaders/effects.slang): the
// corners' colours go round, and bands run in from the edges.
Setup triangle(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  setup.content.items.push_back(
      {.model = flat_shape(triangle_corners, triangle_indices, std::nullopt, gfx::Look::Rings)});
  return setup;
}

// Stage 3: a square, which is two triangles that share two corners. Its
// shader draws moving waves of colour over it, which shows nothing of where
// one triangle ends and the other begins: that is the point of sharing them.
Setup indexed_square(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup, gfx::Look::Plasma);
  return setup;
}

// Stage 4: the square seen from somewhere, with distance making things small.
Setup through_a_camera(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  seen_from_the_side(setup);
  return setup;
}

// Three small cubes that go round the squares of stage 5 and through them.
// `seconds` is how long they have been going.
constexpr std::size_t tumbling_cubes = 3;
glm::mat4 tumbling_cube(std::size_t which, float seconds) {
  const auto number = static_cast<float>(which);
  // They start part of the way round, where one is already half through the
  // white square, so that a still picture of the scene shows what it is for.
  seconds += 2.6F;
  // A third of a turn apart on a circle about the vertical axis, a little
  // over half a metre out: inside the white square's reach and just past the
  // coloured one's edge. One lap takes about ten seconds.
  const float round = 0.6F * seconds + number * glm::two_pi<float>() / tumbling_cubes;
  // Each also drifts up and down, out of step with the others.
  const glm::vec3 place{0.55F * std::cos(round), 0.3F * std::sin(0.9F * seconds + 2.0F * number),
                        0.55F * std::sin(round)};
  // And tumbles about an axis of its own, at a speed of its own.
  const glm::vec3 axis = glm::normalize(glm::vec3{1.0F, 0.5F + number, 0.3F * number});
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, place);
  const glm::mat4 turned = glm::rotate(moved, (1.0F + 0.35F * number) * seconds, axis);
  return glm::scale(turned, glm::vec3{0.3F});
}

// The cubes are the items after the two squares.
void tumble_cubes(float seconds, std::span<glm::mat4> placements) {
  for (std::size_t i = 0; i < tumbling_cubes && 2 + i < placements.size(); ++i) {
    placements[2 + i] = tumbling_cube(i, seconds);
  }
}

// Stage 5: a second square through the first, and three cubes that go round
// and through them both. The squares show the depth test getting one still
// picture right; the cubes show it doing so wherever things happen to be.
Setup depth(const Resources & /*resources*/) {
  Setup setup = empty_stage();
  add_coloured_square(setup);
  add_crossing_square(setup);
  for (std::size_t i = 0; i < tumbling_cubes; ++i) {
    gfx::ModelSource model;
    model.meshes.push_back(cube());
    model.parts.push_back({.mesh = 0});
    setup.content.items.push_back({.model = std::move(model), .placement = tumbling_cube(i, 0.0F)});
  }
  setup.animate = tumble_cubes;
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
  setup.sun.surroundings = setup.sun.surroundings.brightened(3.0F);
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
      // A picture is wrapped round the ball like a map of the world round a
      // globe: its top edge gathered at the top of the ball, its width going
      // once round. Seen from outside, the way `turn` grows is to the left,
      // so the picture's left-to-right runs against it; that way it is not
      // mirrored, and the tangent's fourth number is 1.
      const float round = static_cast<float>(step) / static_cast<float>(around);
      mesh.vertices.push_back({
          .position = {0.5F * out.x, 0.5F * out.y, 0.5F * out.z},
          .colour = {1.0F, 1.0F, 1.0F},
          .uv = {1.0F - round, static_cast<float>(ring) / static_cast<float>(rings)},
          .normal = {out.x, out.y, out.z},
          .tangent = {std::sin(turn), 0.0F, -std::cos(turn), 1.0F},
      });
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
    Stuff{.colour = {0.6F, 0.05F, 0.04F, 1.0F},
          .metallic_from = 0.0F,
          .metallic_to = 0.0F,
          .roughness_from = 0.0F,
          .roughness_to = 1.0F},
    Stuff{.colour = {0.8F, 0.8F, 0.8F, 1.0F},
          .metallic_from = 0.0F,
          .metallic_to = 0.0F,
          .roughness_from = 0.0F,
          .roughness_to = 1.0F},
    // Gold, copper, iron: metal, from polished to chalky.
    Stuff{.colour = {1.0F, 0.766F, 0.336F, 1.0F},
          .metallic_from = 1.0F,
          .metallic_to = 1.0F,
          .roughness_from = 0.0F,
          .roughness_to = 1.0F},
    Stuff{.colour = {0.955F, 0.637F, 0.538F, 1.0F},
          .metallic_from = 1.0F,
          .metallic_to = 1.0F,
          .roughness_from = 0.0F,
          .roughness_to = 1.0F},
    Stuff{.colour = {0.56F, 0.57F, 0.58F, 1.0F},
          .metallic_from = 1.0F,
          .metallic_to = 1.0F,
          .roughness_from = 0.0F,
          .roughness_to = 1.0F},
    // Blue, fairly smooth, from not metal at all to wholly metal.
    Stuff{.colour = {0.1F, 0.25F, 0.6F, 1.0F},
          .metallic_from = 0.0F,
          .metallic_to = 1.0F,
          .roughness_from = 0.35F,
          .roughness_to = 0.35F},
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
  // Something for the balls to reflect: blue overhead, pale at the horizon and
  // dull earth below. A polished ball shows the three as bands; a rough one
  // shows them run together. Not a sky for the game, only one with enough in
  // it to tell a reflection by.
  setup.sun.surroundings = {.overhead = {0.16F, 0.30F, 0.62F},
                            .horizon = {0.58F, 0.62F, 0.66F},
                            .below = {0.17F, 0.14F, 0.11F}};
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

// A box a metre each way and white all over, so that the colour its mesh is
// given is the colour it has.
gfx::ModelSource::Mesh plain_box() {
  gfx::ModelSource::Mesh mesh = cube();
  for (gfx::Vertex &corner : mesh.vertices) {
    corner.colour = {1.0F, 1.0F, 1.0F};
  }
  return mesh;
}

// A box standing on the ground, or held over it.
struct Box {
  // How wide, tall and deep it is.
  glm::vec3 size;
  // Where its middle is over the ground: east and south of the origin.
  glm::vec2 at;
  // How far it is turned about the upright, in degrees.
  float turned = 0.0F;
  // How far its underside is above the ground.
  float lifted = 0.0F;
  glm::vec3 colour{0.7F};
};

constexpr glm::vec3 timber{0.45F, 0.30F, 0.18F};
constexpr glm::vec3 stone{0.74F, 0.70F, 0.62F};

// What stands in the shadows scene. Each is there for a way a shadow can go
// wrong: one that should meet the foot of the thing that casts it, one too
// thin for the map's pixels, one under a thing with light all round it, light
// through a gap, and things further and further off.
constexpr std::array shadow_boxes{
    // A crate, turned so that no edge of its shadow runs along the map.
    Box{.size = {1.0F, 1.0F, 1.0F}, .at = {-1.5F, 1.8F}, .turned = 30.0F, .colour = timber},
    // A pole as thick as a wrist, whose shadow runs over the ground and up
    // on to the table: the shadow of its top lies on the middle of the
    // tabletop. tests/demo/demo.test.cpp holds it to that.
    Box{.size = {0.08F, 3.0F, 0.08F}, .at = {0.3F, 3.6F}, .colour = {0.25F, 0.25F, 0.27F}},
    // A table: a top, and four legs.
    Box{.size = {1.6F, 0.08F, 1.0F}, .at = {3.2F, 2.6F}, .lifted = 0.72F, .colour = timber},
    Box{.size = {0.08F, 0.72F, 0.08F}, .at = {2.5F, 2.2F}, .colour = timber},
    Box{.size = {0.08F, 0.72F, 0.08F}, .at = {3.9F, 2.2F}, .colour = timber},
    Box{.size = {0.08F, 0.72F, 0.08F}, .at = {2.5F, 3.0F}, .colour = timber},
    Box{.size = {0.08F, 0.72F, 0.08F}, .at = {3.9F, 3.0F}, .colour = timber},
    // A wall with a doorway: two lengths of it, each 1.25 m along the wall
    // from its middle, and a beam across the gap. It runs north and a little
    // east, so the camera sees its shaded side, the doorway, and the shadow
    // at its foot with the light through the doorway lying in it.
    Box{.size = {0.3F, 2.2F, 1.5F}, .at = {-1.5725F, -4.1746F}, .turned = -20.0F, .colour = stone},
    Box{.size = {0.3F, 2.2F, 1.5F}, .at = {-2.4275F, -1.8254F}, .turned = -20.0F, .colour = stone},
    Box{.size = {0.3F, 0.4F, 4.0F},
        .at = {-2.0F, -3.0F},
        .turned = -20.0F,
        .lifted = 2.2F,
        .colour = stone},
};

// Posts in a line going away to the north, the first this far off and each
// this much further than the last.
constexpr int shadow_post_count = 9;
constexpr float shadow_post_spacing = 6.0F;

// The ball that hovers goes round a point this high, this far from it, once
// in this many seconds.
constexpr glm::vec3 hover_middle{3.0F, 2.0F, -0.4F};
constexpr float hover_reach = 1.2F;
constexpr float hover_seconds = 12.0F;
// Which of the scene's items it is.
constexpr std::size_t hovering_item = 1;

glm::mat4 hovering_at(float seconds) {
  const float turn = glm::two_pi<float>() * seconds / hover_seconds;
  return glm::scale(
      glm::translate(glm::mat4{1.0F},
                     hover_middle + hover_reach * glm::vec3{std::cos(turn), 0.0F, std::sin(turn)}),
      glm::vec3{0.8F});
}

void hover(float seconds, std::span<glm::mat4> placements) {
  placements[hovering_item] = hovering_at(seconds);
}

// Stage 12: somewhere for shadows to fall (docs/notes/shadows.md). Level
// ground, things standing on it, and things held over it. Nothing here is a
// look for the game: it is a set of cases.
Setup shadows(const Resources &resources) {
  Setup setup;

  // What stands still: the ground and everything on it, as one model.
  gfx::ModelSource still;
  // The ground is one square facing up, wide enough that every shadow in the
  // scene lands on it and that it runs out of sight to the north.
  constexpr float half = 80.0F;
  gfx::ModelSource::Mesh &ground = still.meshes.emplace_back();
  for (const glm::vec2 corner :
       {glm::vec2{-1, -1}, glm::vec2{-1, 1}, glm::vec2{1, 1}, glm::vec2{1, -1}}) {
    ground.vertices.push_back({.position = {half * corner.x, 0.0F, half * corner.y},
                               .colour = {1.0F, 1.0F, 1.0F},
                               .normal = {0.0F, 1.0F, 0.0F}});
  }
  ground.indices = {0, 1, 2, 0, 2, 3};
  // The green of mown grass, dull enough that a shadow on it can be told
  // from the colour of the thing that casts it.
  ground.colour = {0.33F, 0.42F, 0.24F, 1.0F};
  still.parts.push_back({.mesh = 0});

  const auto stand = [&](const Box &box) {
    gfx::ModelSource::Mesh &mesh = still.meshes.emplace_back(plain_box());
    mesh.colour = {box.colour, 1.0F};
    const glm::vec3 middle{box.at.x, box.lifted + 0.5F * box.size.y, box.at.y};
    still.parts.push_back(
        {.mesh = still.meshes.size() - 1,
         .transform = glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, middle),
                                             glm::radians(box.turned), glm::vec3{0.0F, 1.0F, 0.0F}),
                                 box.size)});
  };
  std::ranges::for_each(shadow_boxes, stand);
  for (int post = 1; post <= shadow_post_count; ++post) {
    stand({.size = {0.3F, 2.0F, 0.3F},
           .at = {5.0F, -shadow_post_spacing * static_cast<float>(post)},
           .colour = {0.86F, 0.84F, 0.78F}});
  }
  // A ball resting on the ground: it touches at one point, and its shadow
  // should come to meet it there.
  gfx::ModelSource::Mesh &resting = still.meshes.emplace_back(ball(48, 24));
  resting.colour = {0.70F, 0.16F, 0.12F, 1.0F};
  resting.roughness = 0.5F;
  still.parts.push_back(
      {.mesh = still.meshes.size() - 1,
       .transform = glm::translate(glm::mat4{1.0F}, glm::vec3{0.8F, 0.5F, 0.4F})});
  setup.content.items.push_back({.model = std::move(still)});

  // A ball held over the ground, going slowly round: its shadow is nowhere
  // near it, and moves.
  gfx::ModelSource hovering;
  gfx::ModelSource::Mesh &held = hovering.meshes.emplace_back(ball(48, 24));
  held.colour = {0.15F, 0.35F, 0.65F, 1.0F};
  held.roughness = 0.4F;
  hovering.parts.push_back({.mesh = 0});
  setup.content.items.push_back({.model = std::move(hovering), .placement = hovering_at(0.0F)});
  setup.animate = hover;

  // An airship a ninth of its size, low overhead: a shape with fins, a
  // gondola and a gap between them and the hull.
  setup.content.items.push_back(
      {.model = model_source(resources.airship),
       .placement =
           glm::scale(glm::rotate(glm::translate(glm::mat4{1.0F}, glm::vec3{-0.5F, 3.6F, -0.5F}),
                                  glm::radians(50.0F), glm::vec3{0.0F, 1.0F, 0.0F}),
                      glm::vec3{0.11F})});

  setup.sky = clear_sky();
  // The sun is to the camera's left, a little behind it, and not high. A
  // shadow falls on the far side of a thing from the sun, so with the sun
  // behind the camera every shadow would be hidden by what casts it. From the
  // side they fall to the right, in plain sight, and the faces the camera
  // sees still get some sun.
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(250.0F), .elevation = glm::radians(38.0F)});
  setup.display.tone_map = gfx::ToneMap::Neutral;
  // From above head height, looking north and down, and to the left of
  // everything, which puts it in the right-hand two thirds of the window,
  // clear of the debug panel.
  setup.camera_position = {-2.8F, 3.6F, 10.5F};
  setup.camera_target = {-2.8F, 0.8F, 0.0F};
  return setup;
}

// A glowing orb: a ball of `radius` metres at `place`, giving off light of
// `colour` (gfx::PointLight::colour, its light on a white surface a metre
// away), with a point light at its middle that reaches `reach` metres. The
// ball glows as brightly as a ball that size giving that light would, colour
// over radius squared, times `glow`: 1 to match its light, more or less to
// style it. Its part is added to `model` and its light to `lights`.
void add_orb(gfx::ModelSource &model, std::vector<gfx::PointLight> &lights, glm::vec3 place,
             glm::vec3 colour, float radius, float reach, float glow = 1.0F) {
  gfx::ModelSource::Mesh &orb = model.meshes.emplace_back(ball(32, 16));
  // Black, so that only its own light shows: no sun or sky lights it.
  orb.colour = {0.0F, 0.0F, 0.0F, 1.0F};
  // A ball of radius r seen from afar gives the light of a disc of that
  // radius; its light on a white surface a metre away is its brightness
  // times r squared (docs/notes/lights.md, "Orbs"). So to give `colour` it
  // glows with colour / r^2.
  orb.emissive = colour * glow / (radius * radius);
  // The ball mesh is a metre across.
  model.parts.push_back(
      {.mesh = model.meshes.size() - 1,
       .transform = glm::scale(glm::translate(glm::mat4{1.0F}, place), glm::vec3{2.0F * radius})});
  lights.push_back({.place = place, .colour = colour, .reach = reach, .size = radius});
}

Setup sky(const Resources &resources);
Setup lights(const Resources &resources);
Setup night(const Resources &resources);
void add_orbs(Setup &setup);

// Coloured orbs at dusk, each lighting what is near it (docs/notes/lights.md):
// the shadows scene with the sun a little below the horizon, so that the
// sky's light is low and the orbs' shows.
Setup lights(const Resources &resources) {
  Setup setup = sky(resources);
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(290.0F), .elevation = glm::radians(-4.0F)});
  setup.display.exposure_stops = 2.0F;
  add_orbs(setup);
  setup.camera_position = {-2.8F, 2.6F, 11.0F};
  setup.camera_target = {-0.5F, 0.6F, 0.0F};
  setup.camera_view = glm::radians(60.0F);
  return setup;
}

// The lights scene's orbs, put among the things of the shadows scene, which
// `setup` must have: five, as one more thing to draw, and a light for each.
void add_orbs(Setup &setup) {
  gfx::ModelSource orbs;
  // Each orb glows at about a hundredth of what its light would make it: at
  // full brightness a light source is far brighter than what it lights, and
  // the tone curve takes it to white whatever its colour. Dimmed, it shows
  // its colour. A style, not physics; `glow` 1 is the physical one.
  constexpr float glow = 0.012F;
  // Low over the ground among the things standing on it, each a different
  // colour.
  add_orb(orbs, setup.lights, {-3.6F, 0.6F, 2.2F}, {1.0F, 0.45F, 0.1F}, 0.15F, 8.0F, glow);
  add_orb(orbs, setup.lights, {-1.2F, 1.4F, -1.0F}, {0.2F, 0.5F, 1.0F}, 0.15F, 8.0F, glow);
  add_orb(orbs, setup.lights, {1.6F, 0.4F, 1.8F}, {0.3F, 1.0F, 0.35F}, 0.12F, 6.0F, glow);
  add_orb(orbs, setup.lights, {2.4F, 1.9F, -2.0F}, {1.0F, 0.2F, 0.6F}, 0.18F, 9.0F, glow);
  add_orb(orbs, setup.lights, {-0.2F, 0.3F, 4.2F}, {1.0F, 0.9F, 0.6F}, 0.1F, 5.0F, glow);
  setup.content.items.push_back({.model = std::move(orbs)});
}

// Night (docs/notes/night.md): the orbs' scene with the sun well below the
// horizon, a moon a little past half, low in the north, ahead of the camera,
// and stars.
Setup night(const Resources &resources) {
  Setup setup = lights(resources);
  // The orbs were set for dusk. Under the night's exposure, which is some six
  // times the dusk's, they are turned down to a third, or their pools of
  // light would be white.
  for (gfx::PointLight &light : setup.lights) {
    light.colour *= 0.3F;
  }
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(320.0F), .elevation = glm::radians(-25.0F)});
  gfx::Moon moon;
  moon.towards =
      gfx::direction_towards({.bearing = glm::radians(25.0F), .elevation = glm::radians(22.0F)});
  // Styled to be seen: five times the real moon's size, and its disc far
  // dimmer than its light would make it. At its real brightness beside the
  // night sky the tone curve takes the whole disc to white, its dark side
  // and all, and its phase does not show.
  moon.disc_size = 5.0F;
  moon.disc_brightness = 0.00032F;
  setup.sun.moon = moon;
  setup.sun.stars = gfx::Stars{};
  setup.display.exposure_stops = 4.5F;
  // Looking north, up towards the moon, over the orbs.
  setup.camera_position = {-1.0F, 2.2F, 10.0F};
  setup.camera_target = {1.5F, 2.4F, 0.0F};
  setup.camera_view = glm::radians(70.0F);
  return setup;
}

// A day and a night (docs/notes/night.md, "Day and night"): the orbs' scene
// with the sun and the moon moving by the time of day, a day every two
// minutes, the stars coming out at night, and the light from the
// surroundings and the exposure following the sun.
Setup day_and_night(const Resources &resources) {
  Setup setup = night(resources);
  setup.cycle = gfx::DayCycle{};
  // The cycle's surroundings are the light's colour itself: the scene's are
  // white, and the cycle tints them (gfx::Sun::surroundings_tint).
  setup.sun.surroundings = gfx::Surroundings::even({1.0F, 1.0F, 1.0F});
  // The light stops sinking at 6 degrees, so that shadows at dawn and dusk
  // stay a sensible length (gfx::SkyStyle::lowest_light).
  setup.sun.style.lowest_light = glm::radians(6.0F);
  // Looking south, where the sun and the moon are highest.
  setup.camera_position = {-1.0F, 2.2F, -9.0F};
  setup.camera_target = {0.5F, 3.5F, 2.0F};
  return setup;
}

// The sky drawn from the air (docs/notes/sky.md): the shadows scene, seen
// from low down looking out to the horizon, so that most of the picture is
// sky. The sun's height in the debug panel runs it from noon to sunset.
Setup sky(const Resources &resources) {
  Setup setup = shadows(resources);
  setup.sun.air = gfx::Atmosphere{};
  // The shadows scene's ground ends 80 m out. Beyond it the sky's pass shows
  // the planet's own ground, kilometres off and plain grey, so a field of
  // the same grass runs out to the horizon under it, 40 km across and a
  // couple of centimetres lower so that the two do not fight over which is
  // in front.
  gfx::ModelSource field;
  constexpr float half = 20000.0F;
  gfx::ModelSource::Mesh &grass = field.meshes.emplace_back();
  for (const glm::vec2 corner :
       {glm::vec2{-1, -1}, glm::vec2{-1, 1}, glm::vec2{1, 1}, glm::vec2{1, -1}}) {
    grass.vertices.push_back({.position = {half * corner.x, -0.02F, half * corner.y},
                              .colour = {1.0F, 1.0F, 1.0F},
                              .normal = {0.0F, 1.0F, 0.0F}});
  }
  grass.indices = {0, 1, 2, 0, 2, 3};
  grass.colour = {0.33F, 0.42F, 0.24F, 1.0F};
  field.parts.push_back({.mesh = 0});
  setup.content.items.push_back({.model = std::move(field)});
  // A sun in the afternoon, to the camera's left and ahead of it, so that the
  // glow round it is in the picture.
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(320.0F), .elevation = glm::radians(20.0F)});
  // From head height at the edge of the ground, looking north and a little
  // up.
  setup.camera_position = {-2.8F, 1.7F, 14.0F};
  setup.camera_target = {-2.8F, 3.0F, 0.0F};
  setup.camera_view = glm::radians(70.0F);
  // The sky is far dimmer than a white surface in the sun, as it is
  // outdoors, and the exposure is raised to suit, as a camera's would be.
  // The sky lights the scene too (docs/notes/sky.md, "The sky lights the
  // scene"), so no light from the surroundings is set here.
  setup.display.exposure_stops = 2.0F;
  return setup;
}

// A hill as a plain cone: a metre high over a base two metres across, its
// sides flat. Each side is three points of its own, so that it can face its
// own way.
gfx::ModelSource::Mesh cone(std::uint32_t sides) {
  gfx::ModelSource::Mesh mesh;
  const glm::vec3 top{0.0F, 1.0F, 0.0F};
  const auto foot = [&](std::uint32_t step) {
    const float turn = glm::two_pi<float>() * static_cast<float>(step) / static_cast<float>(sides);
    return glm::vec3{std::cos(turn), 0.0F, std::sin(turn)};
  };
  for (std::uint32_t side = 0; side < sides; ++side) {
    const glm::vec3 here = foot(side);
    const glm::vec3 next = foot(side + 1);
    const glm::vec3 out = glm::normalize(glm::cross(top - here, next - here));
    const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
    // Anticlockwise seen from outside, like every other shape here.
    for (const glm::vec3 corner : {here, top, next}) {
      mesh.vertices.push_back({.position = {corner.x, corner.y, corner.z},
                               .colour = {1.0F, 1.0F, 1.0F},
                               .normal = {out.x, out.y, out.z}});
    }
    mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2});
  }
  return mesh;
}

// A row of hills running east to west, so far north of the origin.
struct Range {
  // How far north its hills stand, and how high they are, in metres.
  float away;
  float height;
};

// The ranges of the far hills scene: each two and a half times further off
// than the last, out to 50 km, and each a little taller for its distance, so
// that it shows over the ones in front.
constexpr std::array far_ranges{
    Range{.away = 600.0F, .height = 28.0F},      Range{.away = 1500.0F, .height = 85.0F},
    Range{.away = 4000.0F, .height = 270.0F},    Range{.away = 10'000.0F, .height = 780.0F},
    Range{.away = 25'000.0F, .height = 2200.0F}, Range{.away = 50'000.0F, .height = 5200.0F},
};
// Every hill is this one dark green, so that whatever tells one range from
// the next in the picture is the air in front of it and nothing else.
constexpr glm::vec3 hill_colour{0.10F, 0.15F, 0.08F};

// The air in front of far things (docs/notes/sky.md, "The air in front of the
// scene"): the sky scene with ranges of hills behind it, from 600 m to 50 km
// off, all of one colour. The further a range, the paler it is and the more
// it takes the sky's colour. Like the shadows scene, it is a set of cases
// and not a look for the game.
Setup far_hills(const Resources &resources) {
  Setup setup = sky(resources);
  gfx::ModelSource hills;
  gfx::ModelSource::Mesh &hill = hills.meshes.emplace_back(cone(10));
  hill.colour = {hill_colour, 1.0F};
  // The sky scene's field stops 20 km out, short of the far ranges: a wider
  // one lies just under it, the same grass.
  constexpr float half = 70'000.0F;
  gfx::ModelSource::Mesh &grass = hills.meshes.emplace_back();
  for (const glm::vec2 corner :
       {glm::vec2{-1, -1}, glm::vec2{-1, 1}, glm::vec2{1, 1}, glm::vec2{1, -1}}) {
    grass.vertices.push_back({.position = {half * corner.x, -0.04F, half * corner.y},
                              .colour = {1.0F, 1.0F, 1.0F},
                              .normal = {0.0F, 1.0F, 0.0F}});
  }
  grass.indices = {0, 1, 2, 0, 2, 3};
  grass.colour = {0.33F, 0.42F, 0.24F, 1.0F};
  hills.parts.push_back({.mesh = 1});
  std::uint32_t number = 0;
  for (const Range &range : far_ranges) {
    // Hills side by side for further to each side than the range is away,
    // which is more than the camera sees of it. Each is a little taller or shorter
    // and wider or narrower than the last, by numbers that are always the
    // same: the picture does not change from run to run.
    const float width = 1.7F * range.height;
    const float spacing = 1.5F * width;
    const auto to_each_side = static_cast<int>(1.6F * range.away / spacing);
    for (int place = -to_each_side; place <= to_each_side; ++place) {
      const auto count = static_cast<float>(++number);
      const float tall = 0.75F + 0.5F * glm::fract(0.618F * count);
      const float wide = 0.85F + 0.4F * glm::fract(0.414F * count);
      const float north = range.away * (1.0F + 0.12F * glm::fract(0.732F * count));
      const glm::vec3 foot{spacing * static_cast<float>(place), -0.04F, -north};
      hills.parts.push_back(
          {.mesh = 0,
           .transform = glm::scale(glm::translate(glm::mat4{1.0F}, foot),
                                   glm::vec3{wide * width, tall * range.height, wide * width})});
    }
  }
  setup.content.items.push_back({.model = std::move(hills)});
  // The sky scene's camera, turned a little to the right and up, away from
  // the sun's glare, so that the ranges fill the middle of the picture.
  setup.camera_position = {-2.8F, 1.7F, 14.0F};
  setup.camera_target = {0.0F, 2.6F, 0.0F};
  setup.camera_view = glm::radians(60.0F);
  return setup;
}

// The far hills with one cloud over them, 4 km off, for looking at how a
// cloud is drawn: its shape, its light from each side, and how it meets what
// the scene drew. A peak stands up into it: the cloud in front of the peak
// hides it, and the peak hides the cloud behind.
Setup cloud(const Resources &resources) {
  Setup setup = far_hills(resources);
  setup.sun.cloud = gfx::Cloud{.centre = {300.0F, 1500.0F, -4200.0F}};
  // The hills are the last thing the far hills put in, and their first mesh
  // is the hill.
  setup.content.items.back().model.parts.push_back(
      {.mesh = 0,
       .transform = glm::scale(glm::translate(glm::mat4{1.0F}, {1300.0F, -0.04F, -4300.0F}),
                               glm::vec3{800.0F, 1800.0F, 800.0F})});
  // Looking up a little more, at the cloud.
  setup.camera_target = {0.0F, 6.4F, 0.0F};
  return setup;
}

// How far below the shadows scene's ground the sea of the sea scene lies, in
// metres: the ground becomes a deck standing over the water.
constexpr float deck_height = 3.0F;
// How far north of the deck the middle of the island scene's island is, in
// metres.
constexpr float island_north = 1900.0F;
// How deep under the sea the island scene still keeps its ground, in metres
// of the island's own heights. The sea can be let down as far as
// gfx::Sea::lowest_level, by the debug panel or by a note, and ground that
// uncovers has to be there. The scene stands the ground `deck_height` lower
// than its heights say, so water at that level lies `deck_height` higher on
// them; a metre more is kept, so that the gap's edge is never at the
// waterline itself.
constexpr float island_deepest_kept = -gfx::Sea::lowest_level - deck_height + 1.0F;

// The sea (docs/notes/sea.md): the sky scene with its field taken away and
// the sea in its place, three metres under the ground the things stand on,
// which is then a deck over the water with a shadow of its own. Islands as
// plain cones stand in the sea from 400 m to 50 km off, to show the sea
// meeting things, their shadows on it, and the air in front of it. Like the
// shadows scene, it is a set of cases and not a look for the game.
Setup sea(const Resources &resources) {
  Setup setup = sky(resources);
  // The field is the last thing the sky scene put in.
  setup.content.items.pop_back();
  setup.sun.sea = gfx::Sea{.level = -deck_height};
  // A breezy day's waves, driven the way the ripples drift. As many trains
  // as a frame can be told of, straying further from the wind than a sea is
  // made with to begin with: with eight keeping close to it the sea looked
  // woven from the air, the same few crossings over and over.
  setup.waves = sim::WaveSettings{.count = static_cast<int>(gfx::most_sea_waves),
                                  .towards = setup.sun.sea->ripple_towards,
                                  .spread = 1.0F,
                                  .shorter = 0.78F};
  // Four boxes for the sea to carry (docs/notes/floating.md), out over the
  // water in front of the camera and clear of the deck, which they would
  // fall through. Each is let go again every half minute. They are plain
  // boxes of one stuff all through, and say nothing of what the game's
  // cargo will be.
  struct Dropped {
    sim::Box box;
    glm::vec3 colour;
  };
  const glm::quat askew =
      glm::angleAxis(glm::radians(25.0F), glm::normalize(glm::vec3{1.0F, 0.3F, 0.6F}));
  const std::array dropped{
      // A crate, a cubic metre of 400 kg, from 12 m over the water and a
      // little askew. It goes right under, and floats corner up, as a cube
      // of that weight does.
      Dropped{.box = {.size = glm::vec3{1.0F},
                      .mass = 400.0F,
                      .at = {-46.0F, 12.0F - deck_height, -95.0F},
                      .turned = askew,
                      .spin = {0.4F, 0.0F, 0.9F}},
              .colour = {0.45F, 0.25F, 0.10F}},
      // A raft, set down just over the water. It floats flat, 10 cm deep,
      // and shows the waves' slope by its tilt.
      Dropped{.box = {.size = {2.0F, 0.4F, 2.0F},
                      .mass = 400.0F,
                      .at = {-52.0F, 0.5F - deck_height, -100.0F}},
              .colour = {0.55F, 0.08F, 0.05F}},
      // A plank, from 6 m and tumbling.
      Dropped{.box = {.size = {3.0F, 0.3F, 0.6F},
                      .mass = 250.0F,
                      .at = {-50.0F, 6.0F - deck_height, -91.0F},
                      .turned = askew,
                      .spin = {0.0F, 1.5F, 2.0F}},
              .colour = {0.60F, 0.50F, 0.30F}},
      // A block of foam, a thirtieth of water's weight, from 8 m. It hardly
      // goes under at all, and sits on top of the water.
      Dropped{.box = {.size = glm::vec3{0.8F},
                      .mass = 17.0F,
                      .at = {-43.0F, 8.0F - deck_height, -101.0F},
                      .turned = askew},
              .colour = {0.80F, 0.80F, 0.78F}},
  };
  for (const Dropped &one : dropped) {
    gfx::ModelSource model;
    gfx::ModelSource::Mesh &mesh = model.meshes.emplace_back(plain_box());
    mesh.colour = {one.colour, 1.0F};
    model.parts.push_back({.mesh = 0});
    setup.floats.push_back(
        {.item = setup.content.items.size(), .box = one.box, .again_every = 30.0F});
    setup.content.items.push_back({.model = std::move(model), .placement = placement_of(one.box)});
  }
  gfx::ModelSource islands;
  gfx::ModelSource::Mesh &island = islands.meshes.emplace_back(cone(14));
  island.colour = {hill_colour, 1.0F};
  // A few islands at each of the far hills' distances, spread well apart,
  // each standing a tenth of its height under the water so that the sea
  // cuts across its side. The numbers are always the same, so the picture
  // does not change from run to run.
  std::uint32_t number = 0;
  for (const Range &range : far_ranges) {
    const float width = 2.4F * range.height;
    const float spacing = 5.0F * width;
    const auto to_each_side = static_cast<int>(1.2F * range.away / spacing);
    for (int place = -to_each_side; place <= to_each_side; ++place) {
      const auto count = static_cast<float>(++number);
      const float tall = 0.6F + 0.8F * glm::fract(0.618F * count);
      const float wide = 0.8F + 0.6F * glm::fract(0.414F * count);
      const float north = range.away * (0.7F + 0.5F * glm::fract(0.732F * count));
      const float east =
          spacing * (static_cast<float>(place) + 0.6F * glm::fract(0.323F * count) - 0.3F);
      const float height = tall * range.height;
      const glm::vec3 foot{east, -deck_height - 0.1F * height, -north};
      islands.parts.push_back(
          {.mesh = 0,
           .transform = glm::scale(glm::translate(glm::mat4{1.0F}, foot),
                                   glm::vec3{wide * width, 1.1F * height, wide * width})});
    }
  }
  setup.content.items.push_back({.model = std::move(islands)});
  // From over the deck's north edge, looking out over the water a little to
  // the sun's side and a little down: the sun's highlight on the sea, the
  // islands, and a corner of the deck.
  setup.camera_position = {-30.0F, 16.0F, -62.0F};
  setup.camera_target = {-76.0F, 0.4F, -149.0F};
  setup.camera_view = glm::radians(60.0F);
  return setup;
}

// An island made from noise (docs/notes/terrain.md) standing in the sea
// scene's sea in place of its cones, its middle 1.9 km north of the deck,
// seen from the air to the south-west of it. It is made the first time the scene
// is built and kept, since making one takes a moment. Like the shadows
// scene, it is for looking at what the generator makes and not a look for
// the game.
Setup island(const Resources &resources) {
  Setup setup = sea(resources);
  // The cones are the last thing the sea scene put in.
  setup.content.items.pop_back();
  static const terrain::HeightField made = terrain::make_island({.seed = 11});
  gfx::ModelSource ground;
  gfx::ModelSource::Mesh &mesh =
      ground.meshes.emplace_back(ground_mesh(made, {.deepest_kept = island_deepest_kept}));
  mesh.double_sided = false;
  // Its heights are counted from the sea, so it stands at the sea's level.
  ground.parts.push_back(
      {.mesh = 0,
       .transform = glm::translate(glm::mat4{1.0F}, {0.0F, -deck_height, -island_north})});
  setup.content.items.push_back({.model = std::move(ground)});
  // From the air to the south-west of it, looking north-east, with the sun
  // off to the left: its lit and its shaded slopes both in the picture, and
  // the sun's glare on the water out of it.
  setup.camera_position = {-1500.0F, 260.0F, -620.0F};
  setup.camera_target = {0.0F, 40.0F, -island_north};
  setup.camera_view = glm::radians(60.0F);
  return setup;
}

// Where the detailed airship of the all-together scene hangs, in metres: over
// the sea to the south-west of the island, 160 m up.
constexpr glm::vec3 airship_hangs{-700.0F, 160.0F, -800.0F};

// Everything the renderer draws so far in one place, to see the pieces with
// each other and not each alone: the island in its rippled sea, a sky of
// clouds over it, the detailed airship at its full size on the way there, the
// deck with its things and its orbs, and a day and a night with the moon and
// the stars. The clock stands still at seven in the morning, with the sun
// low in the east to the camera's right, until it is started under Time of
// day. It is not a look for the game: every piece is as its
// own scene has it.
Setup all_together(const Resources &resources) {
  Setup setup = island(resources);
  // A sky of clouds, over everything out to the horizon.
  setup.sun.clouds = gfx::CloudLayer{};
  // The orbs among the deck's things, turned down as the night scene's are
  // for the night's exposure.
  add_orbs(setup);
  for (gfx::PointLight &light : setup.lights) {
    light.colour *= 0.3F;
  }
  // The airship with its nose towards the island's middle. A model's nose is
  // to the north; turning it about the vertical by a positive angle turns it
  // to its left, towards the west.
  const glm::vec3 to_island = glm::vec3{0.0F, 0.0F, -island_north} - airship_hangs;
  const float east_of_north = std::atan2(to_island.x, -to_island.z);
  setup.content.items.push_back(
      {.model = model_source(resources.detailed_airship),
       .placement = glm::rotate(glm::translate(glm::mat4{1.0F}, airship_hangs), -east_of_north,
                                glm::vec3{0.0F, 1.0F, 0.0F})});
  // A day and a night, as the day-and-night scene has them, with the night
  // scene's moon and stars.
  gfx::Moon moon;
  moon.disc_size = 5.0F;
  moon.disc_brightness = 0.00032F;
  setup.sun.moon = moon;
  setup.sun.stars = gfx::Stars{};
  setup.sun.surroundings = gfx::Surroundings::even({1.0F, 1.0F, 1.0F});
  // The light comes from where the sun is, however low (lowest_light stays
  // 0, unlike the day-and-night scene): the glitter on the sea and the lit
  // sides of the clouds have to line up with the sun's disc.
  setup.cycle = gfx::DayCycle{.hours = 7.0F, .running = false};
  // From behind the airship, above it and to its left, looking past it at
  // the island and the clouds.
  const glm::vec3 ahead = glm::normalize(glm::vec3{to_island.x, 0.0F, to_island.z});
  const glm::vec3 left{ahead.z, 0.0F, -ahead.x};
  setup.camera_position =
      airship_hangs - 70.0F * ahead + 25.0F * left + glm::vec3{0.0F, 18.0F, 0.0F};
  setup.camera_target = {0.0F, 400.0F, -island_north};
  setup.camera_view = glm::radians(60.0F);
  return setup;
}

// One model alone, standing on the world's origin with its nose to the north
// (-Z), seen from ahead of it and to its left. `middle` is the height of the
// point looked at, and the camera is 34 m from it: right for something about
// 30 m long.
// How many times a surface's pictures are repeated round a ball and from its
// top to its bottom. Twice as many round as down, since a ball is twice as
// far round as it is from top to bottom, which keeps the pictures square at
// its middle.
constexpr glm::vec2 surface_repeats{4.0F, 2.0F};

Setup surface_pictures(const Resources &resources) {
  // Worked out the first time this scene is built, since only this scene
  // uses them and they take a moment to make, and then kept for as long as
  // the program runs: a gfx::TextureSource points at its pixels and does not
  // copy them, so they must outlast the Setup. (`static` inside a function
  // means exactly that: made once, when the line is first reached.)
  static const std::array<Surface, surface_count> surfaces = make_surfaces();
  constexpr float apart = 2.9F;
  constexpr float size = 2.5F;
  constexpr float across = 0.5F * (static_cast<float>(surface_count) - 1.0F);

  Setup setup;
  gfx::ModelSource balls;
  gfx::ModelSource::Mesh round = ball(96, 48);
  for (gfx::Vertex &corner : round.vertices) {
    corner.uv = {corner.uv[0] * surface_repeats.x, corner.uv[1] * surface_repeats.y};
  }
  for (std::size_t column = 0; column < surface_count; ++column) {
    const Surface &surface = surfaces[column];
    const std::size_t first_texture = balls.textures.size();
    balls.textures.push_back(texture_source(surface.colours));
    balls.textures.push_back(texture_source(surface.numbers, gfx::ColourSpace::Linear));
    balls.textures.push_back(texture_source(surface.bumps, gfx::ColourSpace::Linear));

    // Above: the surface as one colour and one pair of numbers must draw it.
    gfx::ModelSource::Mesh &plain = balls.meshes.emplace_back(round);
    plain.colour = glm::vec4{surface.colour, 1.0F};
    plain.metallic = surface.metallic;
    plain.roughness = surface.roughness;
    // Below: the same with its pictures. Each picture is multiplied with the
    // mesh's own colour and numbers, which are therefore white and 1.
    gfx::ModelSource::Mesh &pictured = balls.meshes.emplace_back(round);
    pictured.texture = first_texture;
    pictured.metallic = 1.0F;
    pictured.roughness = 1.0F;
    pictured.metal_rough_texture = first_texture + 1;
    pictured.normal_texture = first_texture + 2;

    const float x = apart * (static_cast<float>(column) - across);
    const auto placed = [&](float y) {
      return glm::scale(glm::translate(glm::mat4{1.0F}, glm::vec3{x, y, 0.0F}), glm::vec3{size});
    };
    balls.parts.push_back({.mesh = balls.meshes.size() - 2, .transform = placed(0.5F * apart)});
    balls.parts.push_back({.mesh = balls.meshes.size() - 1, .transform = placed(-0.5F * apart)});
  }
  setup.content.items.push_back({.model = std::move(balls)});
  // Lit and seen as the balls of the stage before are, for the same reasons.
  const Setup before = materials(resources);
  setup.sky = before.sky;
  setup.sun = before.sun;
  setup.display = before.display;
  setup.camera_position = before.camera_position;
  setup.camera_target = before.camera_target;
  setup.camera_view = before.camera_view;
  return setup;
}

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

// Khronos' spheres, seen straight on as their reference picture shows them
// (docs/notes/scenes.md, "Against a reference"). The grid is about 10 m
// wide and 9 m high, round the origin, facing +Z.
Setup metal_rough_spheres(const Resources &resources) {
  Setup setup;
  setup.content.items.push_back({.model = model_source(resources.metal_rough_spheres)});
  // Under a real sky, which is what the spheres reflect and are lit by: the
  // polished ones show the horizon, the blue above it and the ground below.
  // One stop up, which shows the sky without washing the highlights out of
  // the pale spheres.
  setup.sun.air = gfx::Atmosphere{};
  setup.display.exposure_stops = 1.0F;
  // From in front, above and to the left, so that every sphere shows its
  // highlight, and none of them is in another's shadow.
  setup.sun.towards =
      gfx::direction_towards({.bearing = glm::radians(200.0F), .elevation = glm::radians(40.0F)});
  setup.camera_position = {0.0F, 0.0F, 13.0F};
  setup.camera_target = {0.0F, 0.0F, 0.0F};
  setup.camera_view = glm::radians(45.0F);
  // Metal reflects light brighter than a screen's white.
  setup.display.tone_map = gfx::ToneMap::Neutral;
  return setup;
}

Setup test_scene(const Resources &resources) {
  return file_scene(resources.test_scene);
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
          .about = "One triangle with a colour at each corner, blended across it, and a "
                   "shader that sets the colours moving.",
          .build = triangle},
    Entry{.name = "square",
          .title = "3. Indexed square",
          .about = "A square: four corners shared by two triangles, under a shader's moving "
                   "waves of colour.",
          .build = indexed_square},
    Entry{.name = "camera",
          .title = "4. Camera",
          .about = "The square seen from one side and above, smaller with distance.",
          .build = through_a_camera},
    Entry{.name = "depth",
          .title = "5. Depth",
          .about = "Two squares that pass through each other, each hiding half of the other, "
                   "and three cubes that tumble round and through them both.",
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
    Entry{.name = "surface-pictures",
          .title = "11. Surface pictures",
          .about = "Four made-up materials on balls. Above, each as one colour and one pair of "
                   "numbers all over; below, with pictures of its colour, of what it is made "
                   "of and of its bumps.",
          .build = surface_pictures},
    Entry{.name = "shadows",
          .title = "12. Shadows",
          .about = "Level ground with things standing on it and held over it, and the shadows "
                   "they cast. Turn the sun to move them.",
          .build = shadows},
    Entry{.name = "airship",
          .title = "Airship",
          .about = "The placeholder airship alone, close enough to look round.",
          .build = airship_alone},
    Entry{.name = "detailed-airship",
          .title = "Detailed airship",
          .about = "The detailed airship alone: many parts, twelve materials, no pictures.",
          .build = detailed_airship_alone},
    Entry{.name = "metal-rough-spheres",
          .title = "Metal and roughness spheres",
          .about = "Khronos' standard test of materials: metal at the top to not at the bottom, "
                   "smooth on the left to rough on the right.",
          .build = metal_rough_spheres},
    Entry{.name = "scene-from-a-file",
          .title = "Scene from a file",
          .about = "A scene that is a .glb file made in Blender, seen from the camera it "
                   "places, under the sun it places (tools/blender/make-test-scene.py).",
          .build = test_scene},
    Entry{.name = "sky",
          .title = "Sky",
          .about = "The sky worked out from the air, behind the shadows scene. Lower the sun "
                   "for a sunset.",
          .build = sky},
    Entry{.name = "far-hills",
          .title = "Far hills",
          .about = "Ranges of hills of one colour, from 600 m to 50 km off, each paler and "
                   "nearer the sky's colour than the last: the air in front of them.",
          .build = far_hills},
    Entry{.name = "cloud",
          .title = "A cloud",
          .about = "One cloud over the far hills, with a peak standing in it, lit by the sun and "
                   "the sky. Change it under Clouds.",
          .build = cloud},
    Entry{.name = "sea",
          .title = "The sea",
          .about = "The sea to the horizon under the sky, with a deck over it and islands "
                   "from 400 m to 50 km off. Change it under Sea.",
          .build = sea},
    Entry{.name = "island",
          .title = "An island",
          .about = "An island made from noise, standing in the sea 1.9 km north of the deck: "
                   "what the generator in airship.terrain makes.",
          .build = island},
    Entry{.name = "lights",
          .title = "Lights",
          .about = "Coloured orbs at dusk, each lighting what is near it. Change them under "
                   "Lights.",
          .build = lights},
    Entry{.name = "night",
          .title = "Night",
          .about = "A moon past half and twinkling stars over the orbs. Change them under Moon "
                   "and Stars.",
          .build = night},
    Entry{.name = "day-and-night",
          .title = "Day and night",
          .about = "A day and a night: the sun and the moon cross the sky, the stars come "
                   "out, and the orbs show at night. Change it under Time of day.",
          .build = day_and_night},
    Entry{.name = "all-together",
          .title = "All together",
          .about = "Everything so far in one place: the island in its sea, a sky of clouds, "
                   "the airship, the deck and its orbs, and a day and a night. Start the clock "
                   "under Time of day.",
          .build = all_together},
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
      .test_scene = assets::load_model(asset_directory / "scenes/test-scene.glb"),
      .metal_rough_spheres = assets::load_model(asset_directory / "khronos/MetalRoughSpheres.glb"),
  };
}

std::vector<gfx::SeaWave> waves_drawn(std::span<const sim::Wave> waves, glm::vec2 around,
                                      double seconds) {
  std::vector<gfx::SeaWave> drawn;
  for (const sim::Wave &wave : waves.first(std::min(waves.size(), gfx::most_sea_waves))) {
    drawn.push_back({.towards = wave.towards,
                     .length = wave.length,
                     .rise = wave.rise,
                     .angle = static_cast<float>(sim::place_in_cycle(wave, around, seconds))});
  }
  return drawn;
}

Setup file_scene(const assets::Model &model) {
  // Without a camera or a sun of its own, the file is seen as one model
  // alone would be, round the middle of its first two metres.
  Setup setup = model_alone(model, 1.0F);
  if (!model.cameras.empty()) {
    const assets::ModelCamera &camera = model.cameras.front();
    // A camera is at its own origin, looking along its -Z.
    setup.camera_position = glm::vec3{camera.transform * glm::vec4{0.0F, 0.0F, 0.0F, 1.0F}};
    const glm::vec3 ahead{camera.transform * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}};
    setup.camera_target = setup.camera_position + glm::normalize(ahead);
    setup.camera_view = camera.vertical_fov;
  }
  const auto sun =
      std::ranges::find(model.lights, assets::LightKind::Directional, &assets::ModelLight::kind);
  if (sun != model.lights.end()) {
    // A light shines along its own -Z; the sun is the other way.
    const glm::vec3 shines{sun->transform * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}};
    if (glm::length(shines) > 0.0F) {
      setup.sun.towards = -glm::normalize(shines);
    }
    setup.sun.colour = sun->colour * (sun->intensity / lux_per_unit);
  }
  // A file's sun may be brighter than a screen's white, as a real one is,
  // so the light is brought into range by a curve and not cut off.
  setup.display.tone_map = gfx::ToneMap::Neutral;
  return setup;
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
