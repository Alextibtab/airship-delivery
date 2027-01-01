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

// A cube one metre across about its own middle, each face a colour of its
// own. The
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

// The sky of a scene with no air to work one out from: the blue of a clear
// mid-morning.
gfx::Colour clear_sky() {
  return gfx::Colour::from_srgb(0x6c, 0xa6, 0xd9);
}

// The coloured square sits at the world's origin, so its placement is the
// matrix that changes nothing.
void add_coloured_square(Setup &setup) {
  setup.content.items.push_back({.model = flat_shape(coloured_square, square_indices)});
}

// The white square, with a picture on it. It is enlarged to a
// metre and a half and turned a quarter turn about the vertical axis, so that
// it stands across the coloured one and passes through it. From any viewpoint
// half of each square is then in front of half of the other, which only a
// depth test per pixel can draw correctly. It is added second on purpose:
// without the depth test it would cover the half of the coloured square that
// is in front of it.
void add_crossing_square(Setup &setup, gfx::TextureSource texture) {
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});
  setup.content.items.push_back({.model = flat_shape(white_square, square_indices, texture),
                                 .placement = glm::scale(turned, glm::vec3{1.5F})});
}

// The airship is 44 metres beyond the squares and 20 below them, which from
// the sunlight scene's camera is to the right of the squares and about a
// third of the window wide. It is turned so that it is seen from the front left, with its
// nose towards the squares. tools/render-smoke.sh checks points on it, so the
// two must be changed together.
void add_distant_airship(Setup &setup, const Resources &resources) {
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, -20.0F, -44.0F});
  setup.content.items.push_back(
      {.model = model_source(resources.airship),
       .placement = glm::rotate(moved, glm::radians(140.0F), glm::vec3{0.0F, 1.0F, 0.0F})});
}

// The scene the game starts in: two squares through each other, a picture on
// one, and an airship from a model file in the distance, under the sun as
// gfx::Sun starts: mid-morning, up and to the right of the camera.
// tools/render-smoke.sh checks the picture this produces point by point, and
// relies on the things, the sun and the camera being as they are.
Setup sunlight(const Resources &resources) {
  Setup setup;
  setup.sky = clear_sky();
  add_coloured_square(setup);
  add_crossing_square(setup, texture_source(resources.checker));
  add_distant_airship(setup, resources);
  // A little to the right of and above the origin, two metres back, turned
  // to face it.
  setup.camera_position = {1.2F, 0.9F, 2.0F};
  setup.camera_target = {0.0F, 0.0F, 0.0F};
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
    // on to the table.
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

// Somewhere for shadows to fall (docs/notes/shadows.md): level ground,
// things standing on it, and things held over it. Nothing here is a look
// for the game: it is a set of cases. Not a scene of its own; the scenes
// below are made from it.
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
// minutes, the stars coming out at night, and the exposure following the
// sun.
Setup day_and_night(const Resources &resources) {
  Setup setup = night(resources);
  setup.cycle = gfx::DayCycle{};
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

// How far north of the origin the middle of the world scene's first island
// is, in metres.
constexpr float island_north = 1900.0F;
// How deep under the sea the world scene still keeps its ground, in metres.
// The sea can be let down as far as gfx::Sea::lowest_level, by the debug
// panel or by a note, and ground that uncovers has to be there. A metre more
// is kept, so that the gap's edge is never at the waterline itself.
constexpr float island_deepest_kept = -gfx::Sea::lowest_level + 1.0F;
// Where the world scene's airship hangs, in metres: over the sea to the
// south-west of the first island, 160 m up.
constexpr glm::vec3 airship_hangs{-700.0F, 160.0F, -800.0F};

// How many times as far apart the points of an island's coarser copies are
// as the island's own: each copy has a quarter of the triangles of the one
// before.
constexpr std::array<std::uint32_t, 3> island_coarser{2, 4, 8};

// An island of the world scene: where it stands, its heights, those heights
// as a mesh, and the same as coarser meshes for drawing it from far off.
struct WorldIsland {
  terrain::PlacedIsland placed;
  terrain::HeightField heights;
  gfx::ModelSource::Mesh mesh;
  std::array<gfx::ModelSource::Mesh, island_coarser.size()> coarser;
};

// The world scene's islands: the one the scene has always had, 1.9 km north
// of the origin, and others scattered over 14 km of sea round it
// (terrain::scatter_islands). They are made the first time they are asked
// for and kept, since making one takes a moment, and each is made on a
// thread of its own: an island's making reads nothing but its settings, so
// several can be made at once.
const std::vector<WorldIsland> &world_islands() {
  static const std::vector<WorldIsland> made = [] {
    const terrain::PlacedIsland first{.settings = {.seed = 11}, .at = {0.0F, -island_north}};
    std::vector<terrain::PlacedIsland> places{first};
    places.append_range(terrain::scatter_islands({.seed = 5, .middle = first.at}, places));
    // std::async with launch::async runs the function on a new thread and
    // hands back a std::future, whose get() waits for the answer.
    std::vector<std::future<WorldIsland>> being_made;
    being_made.reserve(places.size());
    for (const terrain::PlacedIsland &placed : places) {
      being_made.push_back(std::async(std::launch::async, [placed] {
        WorldIsland island{.placed = placed,
                           .heights = terrain::make_island(placed.settings),
                           .mesh = {},
                           .coarser = {}};
        island.mesh = ground_mesh(island.heights, island_deepest_kept);
        island.mesh.double_sided = false;
        for (std::size_t copy = 0; copy < island_coarser.size(); ++copy) {
          island.coarser[copy] =
              ground_mesh(island.heights, island_deepest_kept, island_coarser[copy]);
          island.coarser[copy].double_sided = false;
        }
        return island;
      }));
    }
    std::vector<WorldIsland> islands;
    islands.reserve(places.size());
    for (std::future<WorldIsland> &one : being_made) {
      islands.push_back(one.get());
    }
    return islands;
  }();
  return made;
}

// The world so far, and nothing that is not part of it: islands made from
// noise (docs/notes/terrain.md) in a sea with waves, a sky of clouds over
// them, the detailed airship at its full size on the way to the nearest, and
// a day and a night with the moon and the stars. The clock stands still at
// seven in the morning, with the sun low in the east to the camera's right,
// until it is started under Time of day. None of it is a decided look for
// the game.
Setup all_together(const Resources &resources) {
  Setup setup;
  setup.sky = clear_sky();
  setup.display.tone_map = gfx::ToneMap::Neutral;
  // The sky is far dimmer than a white surface in the sun, and the exposure
  // is raised to suit.
  setup.display.exposure_stops = 2.0F;
  setup.sun.air = gfx::Atmosphere{};
  // A sky of clouds, over everything out to the horizon.
  setup.sun.clouds = gfx::CloudLayer{};
  setup.sun.sea = gfx::Sea{};
  // A breezy day's waves, driven the way the ripples drift. As many trains
  // as a frame can be told of, straying further from the wind than a sea is
  // made with to begin with: with eight keeping close to it the sea looked
  // woven from the air, the same few crossings over and over.
  setup.waves = sim::WaveSettings{.count = static_cast<int>(gfx::most_sea_waves),
                                  .towards = setup.sun.sea->ripple_towards,
                                  .spread = 1.0F,
                                  .shorter = 0.78F};
  // Each island is a thing of its own, stood where it was placed and turned
  // as it was. Its heights are counted from the sea, which lies at nothing.
  for (const WorldIsland &island : world_islands()) {
    gfx::ModelSource ground;
    ground.meshes.push_back(island.mesh);
    ground.parts.push_back({.mesh = 0});
    const glm::vec3 stands{island.placed.at.x, 0.0F, island.placed.at.y};
    gfx::SceneSource::Item &item = setup.content.items.emplace_back();
    item.model = std::move(ground);
    item.placement = glm::rotate(glm::translate(glm::mat4{1.0F}, stands), island.placed.turned,
                                 glm::vec3{0.0F, 1.0F, 0.0F});
    // The sea is told of the island's ground, for its foam and shallows.
    setup.content.sea_bed.patches.push_back({.side = island.heights.side,
                                             .spacing = island.heights.spacing,
                                             .heights = island.heights.heights,
                                             .at = island.placed.at,
                                             .turned = island.placed.turned});
    // From far off it is drawn from fewer points (gfx::Scene::choose).
    for (std::size_t copy = 0; copy < island_coarser.size(); ++copy) {
      gfx::ModelSource far;
      far.meshes.push_back(island.coarser[copy]);
      far.parts.push_back({.mesh = 0});
      item.coarser.push_back(
          {.model = std::move(far),
           .grain = island.heights.spacing * static_cast<float>(island_coarser[copy])});
    }
  }
  // The airship with its nose towards the island's middle. A model's nose is
  // to the north; turning it about the vertical by a positive angle turns it
  // to its left, towards the west.
  const glm::vec3 to_island = glm::vec3{0.0F, 0.0F, -island_north} - airship_hangs;
  const float east_of_north = std::atan2(to_island.x, -to_island.z);
  // It can be flown from there (F, or the panel's Camera page).
  const sim::Flight hangs{.at = airship_hangs, .heading = east_of_north};
  setup.flown = Flown{.item = setup.content.items.size(), .start = hangs};
  setup.content.items.push_back(
      {.model = model_source(resources.detailed_airship), .placement = sim::placement_of(hangs)});
  // Crates to let go from it (G, or the panel's Camera page), out of sight
  // until then. Pale wood, and light enough to float with a third of
  // itself under water.
  constexpr std::size_t crate_count = 6;
  constexpr float crate_side = 1.6F;
  constexpr float crate_density = 350.0F;
  setup.crates.crate = {.size = glm::vec3{crate_side},
                        .mass = crate_density * crate_side * crate_side * crate_side};
  for (std::size_t crate = 0; crate < crate_count; ++crate) {
    gfx::ModelSource box;
    gfx::ModelSource::Mesh &mesh = box.meshes.emplace_back(plain_box());
    mesh.colour = {0.50F, 0.36F, 0.20F, 1.0F};
    box.parts.push_back({.mesh = 0});
    setup.crates.items.push_back(setup.content.items.size());
    setup.content.items.push_back({.model = std::move(box), .placement = crate_parked()});
  }
  // A day and a night, as the day-and-night scene has them, with its moon
  // and stars.
  gfx::Moon moon;
  moon.disc_size = 5.0F;
  moon.disc_brightness = 0.00032F;
  setup.sun.moon = moon;
  setup.sun.stars = gfx::Stars{};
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

// The scenes there are. The builders above that are not listed here
// (shadows, sky, lights, night) are what day-and-night is made from.
constexpr std::array entries{
    Entry{.name = "sunlight",
          .title = "Sunlight",
          .about = "Two squares through each other, a picture on one, and an airship from a "
                   "model file, lit by one sun. The game starts here, and the smoke test checks "
                   "this picture point by point.",
          .build = sunlight},
    Entry{.name = "day-and-night",
          .title = "Day and night",
          .about = "A day and a night: the sun and the moon cross the sky, the stars come "
                   "out, and the orbs show at night. Change it under Time of day.",
          .build = day_and_night},
    Entry{.name = "all-together",
          .title = "The world",
          .about = "The world so far: islands in their sea, a sky of clouds, the airship, and "
                   "a day and a night. Start the clock under Time of day.",
          .build = all_together},
};

// The scene the game starts in. Not the fullest: tools/render-smoke.sh checks
// this one's picture point by point.
constexpr std::size_t starting_entry = 0;
static_assert(entries[starting_entry].name == "sunlight");

} // namespace

Resources load_resources(const std::filesystem::path &asset_directory) {
  return {
      .checker = assets::load_image(asset_directory / "textures/uv-checker.png"),
      .airship = assets::load_model(asset_directory / "models/airship.glb"),
      .detailed_airship = assets::load_model(asset_directory / "models/airship-mk2.glb"),
  };
}

std::vector<gfx::SeaSplash> splashes_drawn(std::span<const Splash> splashes, double seconds) {
  std::vector<gfx::SeaSplash> drawn;
  for (const Splash &splash : splashes | std::views::reverse) {
    // In 64-bit numbers, as the waves' angles are: late in a long day the
    // clock is too big a number for a 32-bit one to tell frames apart.
    const gfx::SeaSplash made{
        .at = splash.at, .age = static_cast<float>(seconds - splash.seconds), .size = splash.size};
    if (gfx::is_a_splash(made)) {
      drawn.push_back(made);
    }
  }
  return drawn;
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
