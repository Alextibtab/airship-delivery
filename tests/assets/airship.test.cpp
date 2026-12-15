#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.assets;

using namespace airship::assets;

// These tests read the placeholder airship that tools/blender/make-airship.py
// writes. The other model tests build their files by hand; this one checks
// that a file from a real exporter is read the way the game expects, and that
// the model follows the conventions in docs/PLAN.md, section 7.

namespace {

// A function and not a constant: making a path can fail, and nothing could
// report a failure that happened before the tests had started.
std::filesystem::path airship_file() {
  return std::filesystem::path{AIRSHIP_ASSET_DIRECTORY} / "models/airship.glb";
}

const ModelNode &node(const Model &model, std::string_view name) {
  const auto found = std::ranges::find(model.nodes, name, &ModelNode::name);
  REQUIRE(found != model.nodes.end());
  return *found;
}

// Where the node's own origin is in the model.
glm::vec3 origin(const ModelNode &part) {
  return glm::vec3{part.transform[3]};
}

// Every corner of a node's meshes, in the model's space.
std::vector<glm::vec3> corners(const Model &model, const ModelNode &part) {
  std::vector<glm::vec3> result;
  for (const std::size_t mesh : part.meshes) {
    for (const ModelVertex &vertex : model.meshes[mesh].vertices) {
      result.emplace_back(part.transform * glm::vec4{vertex.position, 1.0F});
    }
  }
  return result;
}

struct Bounds {
  glm::vec3 low{std::numeric_limits<float>::max()};
  glm::vec3 high{std::numeric_limits<float>::lowest()};
};

Bounds bounds(std::span<const glm::vec3> points) {
  Bounds result;
  for (const glm::vec3 &point : points) {
    result.low = glm::min(result.low, point);
    result.high = glm::max(result.high, point);
  }
  return result;
}

bool close(glm::vec3 a, glm::vec3 b) {
  return glm::distance(a, b) < 1e-3F;
}

} // namespace

TEST_CASE("The placeholder airship has its named parts", "[assets][model][airship]") {
  const Model model = load_model(airship_file());

  std::vector<std::string> names;
  names.reserve(model.nodes.size());
  for (const ModelNode &part : model.nodes) {
    names.push_back(part.name);
  }
  std::ranges::sort(names);
  CHECK(names == std::vector<std::string>{"EngineLeft", "EngineRight", "Envelope", "Fins",
                                          "Gondola", "PropellerLeft", "PropellerRight", "Rudder"});
  for (const ModelNode &part : model.nodes) {
    CHECK(part.meshes.size() == 1);
  }
}

TEST_CASE("The placeholder airship is the right size and way round", "[assets][model][airship]") {
  const Model model = load_model(airship_file());

  std::vector<glm::vec3> all;
  for (const ModelNode &part : model.nodes) {
    all.append_range(corners(model, part));
  }
  const Bounds whole = bounds(all);
  // Metres. It stands on the origin: the underside of the gondola is at zero
  // height and nothing hangs lower.
  // The widest points are the tips of the side fins, 5 m from the middle.
  CHECK(close(whole.low, {-5.0F, 0.0F, -15.0F}));
  // The top of the rudder is 11 m up, and its back edge is the rearmost point.
  CHECK(close(whole.high, {5.0F, 11.0F, 16.0F}));

  // The origin is straight below the middle of the envelope.
  const Bounds envelope = bounds(corners(model, node(model, "Envelope")));
  const glm::vec3 envelope_middle = (envelope.low + envelope.high) / 2.0F;
  CHECK(std::abs(envelope_middle.x) < 1e-3F);
  CHECK(std::abs(envelope_middle.z) < 1e-3F);

  // Forward is -Z: the rudder is at the back, so it is on the +Z side, and the
  // gondola sits a metre ahead of the origin, with its underside level with it.
  const Bounds rudder = bounds(corners(model, node(model, "Rudder")));
  CHECK(rudder.low.z > 14.0F);
  const Bounds gondola = bounds(corners(model, node(model, "Gondola")));
  CHECK(close((gondola.low + gondola.high) / 2.0F, {0.0F, 1.1F, -1.0F}));
  CHECK(std::abs(gondola.low.y) < 1e-3F);
}

TEST_CASE("The airship's moving parts turn about their own origins", "[assets][model][airship]") {
  const Model model = load_model(airship_file());

  // Left is -X. A propeller hangs from its engine, which hangs from the
  // gondola, so its place is the three transforms multiplied together.
  CHECK(close(origin(node(model, "EngineLeft")), {-2.6F, 1.4F, 1.0F}));
  CHECK(close(origin(node(model, "PropellerLeft")), {-2.6F, 1.4F, 2.0F}));
  CHECK(close(origin(node(model, "PropellerRight")), {2.6F, 1.4F, 2.0F}));
  // The hub is the middle of the blades.
  const Bounds blades = bounds(corners(model, node(model, "PropellerRight")));
  CHECK(close((blades.low + blades.high) / 2.0F, {2.6F, 1.4F, 2.0F}));

  // The rudder's origin is the bottom of its hinge: nothing of it is ahead of
  // that or below it.
  const ModelNode &rudder = node(model, "Rudder");
  CHECK(close(origin(rudder), {0.0F, 7.2F, 14.5F}));
  const Bounds swing = bounds(corners(model, rudder));
  CHECK(swing.low.z == origin(rudder).z);
  CHECK(swing.low.y == origin(rudder).y);
}

TEST_CASE("The airship's faces point outwards", "[assets][model][airship]") {
  const Model model = load_model(airship_file());

  for (const ModelMesh &mesh : model.meshes) {
    for (const ModelVertex &vertex : mesh.vertices) {
      REQUIRE(std::abs(glm::length(vertex.normal) - 1.0F) < 1e-3F);
    }
  }

  // The envelope bulges everywhere, so each normal points away from its
  // middle, and each triangle's corners go anticlockwise seen from outside.
  const ModelNode &envelope = node(model, "Envelope");
  const ModelMesh &skin = model.meshes[envelope.meshes[0]];
  const glm::vec3 middle{0.0F, 6.0F, 0.0F};
  for (std::size_t i = 0; i + 2 < skin.indices.size(); i += 3) {
    const ModelVertex &a = skin.vertices[skin.indices[i]];
    const ModelVertex &b = skin.vertices[skin.indices[i + 1]];
    const ModelVertex &c = skin.vertices[skin.indices[i + 2]];
    const glm::vec3 facing = glm::cross(b.position - a.position, c.position - a.position);
    REQUIRE(glm::dot(facing, a.position - middle) > 0.0F);
    REQUIRE(glm::dot(a.normal, facing) > 0.0F);
  }
}

TEST_CASE("The airship's parts are flat colours", "[assets][model][airship]") {
  const Model model = load_model(airship_file());

  CHECK(model.images.empty());
  CHECK(model.materials.size() == 5);
  const auto colour_of = [&model](std::string_view name) {
    const ModelMesh &mesh = model.meshes[node(model, name).meshes[0]];
    REQUIRE(mesh.material.has_value());
    return model.materials[*mesh.material];
  };
  CHECK(colour_of("Envelope").name == "Canvas");
  CHECK(glm::distance(colour_of("Envelope").base_colour, glm::vec4{0.85F, 0.78F, 0.62F, 1.0F}) <
        1e-4F);
  CHECK(colour_of("Rudder").name == "Paint");
  CHECK(colour_of("Fins").name == "Paint");
  CHECK(colour_of("PropellerLeft").name == "Brass");
}

// The second airship, written by tools/blender/make-airship-mk2.py: about
// thirty-five times the triangles of the placeholder, twelve materials, and
// several materials on one part, which the loader turns into several meshes.

namespace {

std::filesystem::path airship_mk2_file() {
  return std::filesystem::path{AIRSHIP_ASSET_DIRECTORY} / "models/airship-mk2.glb";
}

} // namespace

TEST_CASE("The detailed airship has its named parts", "[assets][model][airship]") {
  const Model model = load_model(airship_mk2_file());

  std::vector<std::string> names;
  names.reserve(model.nodes.size());
  for (const ModelNode &part : model.nodes) {
    names.push_back(part.name);
  }
  std::ranges::sort(names);
  CHECK(names == std::vector<std::string>{"Elevators", "EngineLeft", "EngineRight", "Envelope",
                                          "Fins", "Gondola", "PropellerLeft", "PropellerRight",
                                          "Rigging", "Rudder"});

  std::size_t triangles = 0;
  for (const ModelMesh &mesh : model.meshes) {
    // Every surface has a material, and none of them is a picture.
    CHECK(mesh.material.has_value());
    triangles += mesh.indices.size() / 3;
  }
  CHECK(model.materials.size() == 12);
  CHECK(model.images.empty());
  // The script says what each surface is made of, and the file carries it:
  // two bare metals, one smoother than the other, and a lamp that glows.
  const auto material = [&model](std::string_view name) {
    const auto found = std::ranges::find(model.materials, name, &ModelMaterial::name);
    REQUIRE(found != model.materials.end());
    return *found;
  };
  CHECK(material("Brass").metallic == 1.0F);
  CHECK(material("Steel").metallic == 1.0F);
  CHECK(material("Brass").roughness < material("Steel").roughness);
  CHECK(material("Canvas").metallic == 0.0F);
  CHECK(material("Canvas").roughness > 0.8F);
  CHECK(material("Glass").roughness < 0.1F);
  CHECK(material("Lamp").emissive.r > 0.0F);
  CHECK(material("Canvas").emissive == glm::vec3{0.0F});
  // About 18,000. The limit is there to notice a change to the script that
  // doubles it by accident, not to hold the model to a budget.
  CHECK(triangles > 10'000);
  CHECK(triangles < 30'000);
}

TEST_CASE("The detailed airship is the right size and way round", "[assets][model][airship]") {
  const Model model = load_model(airship_mk2_file());

  std::vector<glm::vec3> all;
  for (const ModelNode &part : model.nodes) {
    all.append_range(corners(model, part));
  }
  const Bounds whole = bounds(all);
  // Metres. It stands on the origin, on its landing skids, and is the same
  // width either side of it: the tips of the side fins are 5.9 m out.
  CHECK(std::abs(whole.low.y) < 1e-3F);
  CHECK(std::abs(whole.low.x + 5.9F) < 1e-2F);
  CHECK(std::abs(whole.high.x - 5.9F) < 1e-2F);
  // A little over 31 m long and 14.65 m to the top of the upper fin.
  CHECK(std::abs(whole.high.z - whole.low.z - 31.1F) < 0.1F);
  CHECK(std::abs(whole.high.y - 14.65F) < 1e-2F);

  // The origin is below the middle of the gas bag, give or take the metal
  // caps on its two ends, which are not the same length.
  const Bounds envelope = bounds(corners(model, node(model, "Envelope")));
  const glm::vec3 envelope_middle = (envelope.low + envelope.high) / 2.0F;
  CHECK(std::abs(envelope_middle.x) < 1e-3F);
  CHECK(std::abs(envelope_middle.z) < 0.5F);

  // Forward is -Z: the nose is the foremost point, the control surfaces are
  // at the back, and the gondola hangs ahead of the middle.
  CHECK(std::abs(envelope.low.z - whole.low.z) < 1e-3F);
  const Bounds rudder = bounds(corners(model, node(model, "Rudder")));
  CHECK(rudder.low.z > 13.0F);
  const Bounds gondola = bounds(corners(model, node(model, "Gondola")));
  CHECK((gondola.low.z + gondola.high.z) / 2.0F < -1.0F);
  // The skids are part of the gondola and are what it stands on.
  CHECK(std::abs(gondola.low.y) < 1e-3F);
  // There is air between the cabin roof and the gas bag.
  CHECK(gondola.high.y < envelope.low.y);
}

TEST_CASE("The detailed airship's moving parts turn about their own origins",
          "[assets][model][airship]") {
  const Model model = load_model(airship_mk2_file());

  // Left is -X. A propeller hangs from its engine, which hangs from the
  // gondola, so its place is the three transforms multiplied together.
  CHECK(close(origin(node(model, "EngineLeft")), {-3.7F, 2.6F, -0.3F}));
  CHECK(close(origin(node(model, "PropellerLeft")), {-3.7F, 2.6F, 1.01F}));
  CHECK(close(origin(node(model, "PropellerRight")), {3.7F, 2.6F, 1.01F}));
  // Three blades: the hub is the middle of them from side to side, but not
  // from top to bottom, because one blade points up and two point down.
  const Bounds blades = bounds(corners(model, node(model, "PropellerRight")));
  CHECK(std::abs((blades.low.x + blades.high.x) / 2.0F - 3.7F) < 1e-2F);
  // A pusher: the engine is ahead of its propeller.
  const Bounds engine = bounds(corners(model, node(model, "EngineRight")));
  CHECK(engine.low.z < blades.low.z);

  // The rudder (above and below the tail) and the elevators (either side of
  // it) hinge on lines that cross at one point on the gas bag's centre line.
  // Nothing of either is ahead of its hinge.
  const glm::vec3 hinge{0.0F, 8.75F, 13.0F};
  CHECK(close(origin(node(model, "Rudder")), hinge));
  CHECK(close(origin(node(model, "Elevators")), hinge));
  const Bounds rudder = bounds(corners(model, node(model, "Rudder")));
  const Bounds elevators = bounds(corners(model, node(model, "Elevators")));
  CHECK(rudder.low.z >= hinge.z);
  CHECK(elevators.low.z >= hinge.z);
  // The rudder is an upright blade and the elevators are level ones.
  CHECK(rudder.high.x - rudder.low.x < 0.5F);
  CHECK(rudder.high.y - rudder.low.y > 10.0F);
  CHECK(elevators.high.y - elevators.low.y < 0.5F);
  CHECK(elevators.high.x - elevators.low.x > 10.0F);
}
