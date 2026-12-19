#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import airship.assets;
import airship.core;

using namespace airship::assets;
using Catch::Matchers::ContainsSubstring;

namespace {

// The models here are written out in the test, so that what a test expects
// sits next to what it was given. A binary glTF file (.glb) is a short header
// and two "chunks": a description of the model in JSON text, and one block of
// numbers that the description points into.

void append(std::vector<std::byte> &to, std::uint32_t number) {
  // Numbers in the file are stored lowest byte first.
  for (unsigned shift = 0; shift < 32; shift += 8) {
    to.push_back(static_cast<std::byte>((number >> shift) & 0xFFU));
  }
}

std::vector<std::byte> glb(std::string json, std::span<const std::byte> numbers) {
  // A chunk's length must be a multiple of four. Text is padded with spaces.
  json.resize((json.size() + 3) / 4 * 4, ' ');
  std::vector<std::byte> file;
  append(file, 0x46546C67); // The letters "glTF".
  append(file, 2);          // Version 2 of the format.
  append(file, static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + numbers.size()));
  append(file, static_cast<std::uint32_t>(json.size()));
  append(file, 0x4E4F534A); // "JSON"
  file.append_range(std::as_bytes(std::span{json}));
  append(file, static_cast<std::uint32_t>(numbers.size()));
  append(file, 0x004E4942); // "BIN"
  file.append_range(numbers);
  return file;
}

// The block of numbers: a square, a triangle and a picture. Floats are copied
// as they are in memory, which is the file's byte order on every machine we
// build for.
struct Numbers {
  std::array<float, 12> square_positions{0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0};
  std::array<float, 12> square_normals{0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
  std::array<float, 8> square_uvs{0, 1, 1, 1, 1, 0, 0, 0};
  std::array<std::uint16_t, 6> square_indices{0, 1, 2, 2, 3, 0};
  std::array<float, 9> triangle_positions{0, 0, 0, 1, 0, 0, 0, 1, 0};
  std::array<float, 9> triangle_normals{0, 0, 1, 0, 0, 1, 0, 0, 1};
  // A whole PNG file of 75 bytes, and one byte to round the block up to a
  // multiple of four. Two pixels by two: red and green above blue and white.
  // Written by a few lines of Python with zlib and checked with Pillow.
  std::array<std::uint8_t, 76> picture{
      0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49,
      0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06,
      0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00, 0x12, 0x49, 0x44,
      0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xcf, 0xc0, 0xf0, 0x1f, 0x0c, 0x81, 0x34,
      0x18, 0x00, 0x00, 0x49, 0xc8, 0x09, 0xf7, 0x03, 0xd9, 0x64, 0xf1, 0x00, 0x00,
      0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82, 0x00,
  };
  // A tangent for each corner of the square, which no mesh uses unless a
  // test adds it. The last is laid on mirrored.
  std::array<float, 16> square_tangents{1, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1, 0.6F, 0, 0.8F, -1};
};
static_assert(sizeof(Numbers) == 352, "the JSON below gives offsets into this");

// A body with a square, and a propeller hanging from it with a triangle. The
// propeller is moved up one metre, turned a quarter turn about the upright
// axis and doubled in size. "Empty" has nothing to draw.
constexpr std::string_view description = R"({
  "asset": {"version": "2.0"},
  "scene": 0,
  "scenes": [{"nodes": [0, 2]}],
  "nodes": [
    {"name": "Body", "mesh": 0, "translation": [1, 2, 3], "children": [1]},
    {"name": "Propeller", "mesh": 1, "translation": [0, 1, 0],
     "rotation": [0, 0.70710678, 0, 0.70710678], "scale": [2, 2, 2]},
    {"name": "Empty"}
  ],
  "meshes": [
    {"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3,
                     "material": 0}]},
    {"primitives": [{"attributes": {"POSITION": 4, "NORMAL": 5}}]}
  ],
  "materials": [
    {"name": "Hull", "pbrMetallicRoughness": {"baseColorFactor": [1, 0.5, 0.25, 1],
                                              "baseColorTexture": {"index": 0},
                                              "metallicFactor": 0, "roughnessFactor": 0.75},
     "emissiveFactor": [1, 0.5, 0]},
    {"name": "Canvas", "pbrMetallicRoughness": {"baseColorTexture": {"index": 1}}},
    {"name": "Paint", "pbrMetallicRoughness": {"baseColorFactor": [0, 1, 0, 0.5]}}
  ],
  "textures": [{"source": 0}, {"source": 0}],
  "images": [{"bufferView": 6, "mimeType": "image/png"}],
  "accessors": [
    {"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3",
     "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC3"},
    {"bufferView": 2, "componentType": 5126, "count": 4, "type": "VEC2"},
    {"bufferView": 3, "componentType": 5123, "count": 6, "type": "SCALAR"},
    {"bufferView": 4, "componentType": 5126, "count": 3, "type": "VEC3",
     "min": [0, 0, 0], "max": [1, 1, 0]},
    {"bufferView": 5, "componentType": 5126, "count": 3, "type": "VEC3"},
    {"bufferView": 7, "componentType": 5126, "count": 4, "type": "VEC4"}
  ],
  "bufferViews": [
    {"buffer": 0, "byteOffset": 0, "byteLength": 48},
    {"buffer": 0, "byteOffset": 48, "byteLength": 48},
    {"buffer": 0, "byteOffset": 96, "byteLength": 32},
    {"buffer": 0, "byteOffset": 128, "byteLength": 12},
    {"buffer": 0, "byteOffset": 140, "byteLength": 36},
    {"buffer": 0, "byteOffset": 176, "byteLength": 36},
    {"buffer": 0, "byteOffset": 212, "byteLength": 75},
    {"buffer": 0, "byteOffset": 288, "byteLength": 64}
  ],
  "buffers": [{"byteLength": 352}]
})";

// The description with one piece of text swapped for another, to damage it.
std::string with(std::string_view from, std::string_view to,
                 std::string text = std::string{description}) {
  const std::size_t at = text.find(from);
  REQUIRE(at != std::string::npos);
  REQUIRE(text.find(from, at + 1) == std::string::npos);
  return text.replace(at, from.size(), to);
}

std::vector<std::byte> model_file(std::string_view json = description,
                                  const Numbers &numbers = {}) {
  return glb(std::string{json}, std::as_bytes(std::span{&numbers, 1}));
}

bool close(glm::vec3 a, glm::vec3 b) {
  return glm::distance(a, b) < 1e-5F;
}

} // namespace

TEST_CASE("A model's meshes come out as vertices and triangles", "[assets][model]") {
  const Model model = decode_model(model_file(), "test.glb");

  REQUIRE(model.meshes.size() == 2);
  const ModelMesh &square = model.meshes[0];
  REQUIRE(square.vertices.size() == 4);
  CHECK(square.vertices[2].position == glm::vec3{1, 1, 0});
  CHECK(square.vertices[2].normal == glm::vec3{0, 0, 1});
  CHECK(square.vertices[2].uv == glm::vec2{1, 0});
  CHECK(square.indices == std::vector<std::uint32_t>{0, 1, 2, 2, 3, 0});

  // The triangle has no texture coordinates and no indices of its own.
  const ModelMesh &triangle = model.meshes[1];
  REQUIRE(triangle.vertices.size() == 3);
  CHECK(triangle.vertices[1].position == glm::vec3{1, 0, 0});
  CHECK(triangle.vertices[1].uv == glm::vec2{0, 0});
  CHECK(triangle.indices == std::vector<std::uint32_t>{0, 1, 2});
}

TEST_CASE("A model's materials carry a colour and perhaps a picture", "[assets][model]") {
  const Model model = decode_model(model_file(), "test.glb");

  // The square is drawn with the first material; the triangle has none.
  REQUIRE(model.meshes.size() == 2);
  CHECK(model.meshes[0].material == 0);
  CHECK(model.meshes[1].material == std::nullopt);

  REQUIRE(model.materials.size() == 3);
  const ModelMaterial &hull = model.materials[0];
  CHECK(hull.name == "Hull");
  CHECK(hull.base_colour == glm::vec4{1.0F, 0.5F, 0.25F, 1.0F});
  // Two materials use the one picture, which is decoded once.
  REQUIRE(model.images.size() == 1);
  CHECK(hull.base_colour_image == 0);
  CHECK(model.materials[1].base_colour_image == 0);
  CHECK(model.images[0].size == airship::core::Extent{.width = 2, .height = 2});
  CHECK(model.images[0].pixel(0, 1) == Image::Pixel{0, 0, 255, 255});

  // A colour that is not given is white, which leaves the picture as it is.
  CHECK(model.materials[1].base_colour == glm::vec4{1.0F});
  const ModelMaterial &paint = model.materials[2];
  CHECK(paint.base_colour == glm::vec4{0.0F, 1.0F, 0.0F, 0.5F});
  CHECK(paint.base_colour_image == std::nullopt);
}

TEST_CASE("A model's materials say how metallic and how rough they are", "[assets][model]") {
  const Model model = decode_model(model_file(), "test.glb");
  REQUIRE(model.materials.size() == 3);

  const ModelMaterial &hull = model.materials[0];
  CHECK(hull.metallic == 0.0F);
  CHECK(hull.roughness == 0.75F);
  CHECK(hull.emissive == glm::vec3{1.0F, 0.5F, 0.0F});

  // A material that does not say is fully metallic and fully rough, and gives
  // off no light. Those are the format's rules, odd as the first one is.
  const ModelMaterial &canvas = model.materials[1];
  CHECK(canvas.metallic == 1.0F);
  CHECK(canvas.roughness == 1.0F);
  CHECK(canvas.emissive == glm::vec3{0.0F});
}

TEST_CASE("A material may have a picture of how metallic and how rough it is", "[assets][model]") {
  SECTION("beside its numbers and its colour's picture") {
    // The hull takes both of its pictures from the file's one, which is
    // still decoded once. A picture does not say what it is used for; the
    // material does.
    const std::string json =
        with(R"("metallicFactor": 0, "roughnessFactor": 0.75)",
             R"("metallicFactor": 0.5, "metallicRoughnessTexture": {"index": 1})");
    const Model model = decode_model(model_file(json), "test.glb");

    REQUIRE(model.materials.size() == 3);
    REQUIRE(model.images.size() == 1);
    const ModelMaterial &hull = model.materials[0];
    CHECK(hull.base_colour_image == 0);
    CHECK(hull.metal_rough_image == 0);
    // The numbers are kept as well, to be multiplied with the picture's.
    CHECK(hull.metallic == 0.5F);
    CHECK(hull.roughness == 1.0F);
    // The others have none.
    CHECK(model.materials[1].metal_rough_image == std::nullopt);
    CHECK(model.materials[2].metal_rough_image == std::nullopt);
  }
  SECTION("with no picture for its colour") {
    // Only the paint has a picture now, and only for its numbers. That is
    // enough for it to be decoded.
    const std::string json =
        with(R"("baseColorFactor": [0, 1, 0, 0.5])",
             R"("baseColorFactor": [0, 1, 0, 0.5], "metallicRoughnessTexture": {"index": 0})",
             with(R"("baseColorTexture": {"index": 1})", R"("baseColorFactor": [1, 1, 1, 1])",
                  with(R"("baseColorTexture": {"index": 0},)", "")));
    const Model model = decode_model(model_file(json), "test.glb");

    REQUIRE(model.materials.size() == 3);
    REQUIRE(model.images.size() == 1);
    CHECK(model.materials[0].base_colour_image == std::nullopt);
    CHECK(model.materials[2].base_colour_image == std::nullopt);
    CHECK(model.materials[2].metal_rough_image == 0);
    CHECK(model.images[0].pixel(1, 0) == Image::Pixel{0, 255, 0, 255});
  }
  SECTION("it is held to the rules the colour's picture is") {
    const std::string_view given = R"("metallicFactor": 0, "roughnessFactor": 0.75)";
    // A second set of texture coordinates is not read.
    CHECK_THROWS_WITH(
        decode_model(
            model_file(with(given, R"("metallicRoughnessTexture": {"index": 0, "texCoord": 1})")),
            "test.glb"),
        ContainsSubstring("test.glb") && ContainsSubstring("second set of texture coordinates"));
    // A texture that is not in the file.
    CHECK_THROWS_WITH(
        decode_model(model_file(with(given, R"("metallicRoughnessTexture": {"index": 2})")),
                     "test.glb"),
        ContainsSubstring("test.glb"));
  }
}

TEST_CASE("A material may have a picture of bumps, laid by the mesh's tangents",
          "[assets][model]") {
  // The hull gets a bump map, and the square that is drawn with it gets
  // tangents.
  const std::string_view attributes = R"("TEXCOORD_0": 2})";
  const std::string_view with_tangents = R"("TEXCOORD_0": 2, "TANGENT": 6})";
  const std::string_view emissive = R"("emissiveFactor": [1, 0.5, 0])";
  const auto bumpy = [&](std::string_view normal_texture) {
    return with(emissive, std::format(R"("normalTexture": {}, "emissiveFactor": [1, 0.5, 0])",
                                      normal_texture));
  };

  SECTION("both are read") {
    const std::string json =
        with(attributes, with_tangents, bumpy(R"({"index": 1, "scale": 0.5})"));
    const Model model = decode_model(model_file(json), "test.glb");

    REQUIRE(model.materials.size() == 3);
    const ModelMaterial &hull = model.materials[0];
    // The file's one picture again, decoded once.
    REQUIRE(model.images.size() == 1);
    CHECK(hull.normal_image == 0);
    CHECK(hull.normal_scale == 0.5F);
    CHECK(hull.base_colour_image == 0);
    // The others have none, and say the strength that means "as it is".
    CHECK(model.materials[1].normal_image == std::nullopt);
    CHECK(model.materials[1].normal_scale == 1.0F);

    REQUIRE(model.meshes[0].vertices.size() == 4);
    CHECK(model.meshes[0].vertices[0].tangent == glm::vec4{1.0F, 0.0F, 0.0F, 1.0F});
    CHECK(model.meshes[0].vertices[2].tangent == glm::vec4{0.0F, 1.0F, 0.0F, 1.0F});
    CHECK(model.meshes[0].vertices[3].tangent == glm::vec4{0.6F, 0.0F, 0.8F, -1.0F});
    // The triangle has none, and needs none.
    CHECK(model.meshes[1].vertices[0].tangent == glm::vec4{0.0F});
  }
  SECTION("a strength the file leaves out is 1") {
    const std::string json = with(attributes, with_tangents, bumpy(R"({"index": 0})"));
    CHECK(decode_model(model_file(json), "test.glb").materials[0].normal_scale == 1.0F);
  }
  SECTION("tangents are read whether or not there is a bump map") {
    const Model model = decode_model(model_file(with(attributes, with_tangents)), "test.glb");
    CHECK(model.materials[0].normal_image == std::nullopt);
    CHECK(model.meshes[0].vertices[3].tangent == glm::vec4{0.6F, 0.0F, 0.8F, -1.0F});
  }
  SECTION("a bump map on a mesh with no tangents is refused") {
    CHECK_THROWS_WITH(decode_model(model_file(bumpy(R"({"index": 0})")), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("no tangents"));
  }
  SECTION("tangents the bump map could not be laid by are refused") {
    const std::string json = with(attributes, with_tangents);
    Numbers no_length;
    no_length.square_tangents[4] = 0.0F;
    CHECK_THROWS_WITH(decode_model(model_file(json, no_length), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("tangent"));
    Numbers neither_way;
    neither_way.square_tangents[7] = 0.5F;
    CHECK_THROWS_WITH(decode_model(model_file(json, neither_way), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("tangent"));
    Numbers not_a_number;
    not_a_number.square_tangents[9] = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_WITH(decode_model(model_file(json, not_a_number), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("tangent"));
  }
  SECTION("the picture is held to the rules the others are") {
    const std::string json =
        with(attributes, with_tangents, bumpy(R"({"index": 0, "texCoord": 1})"));
    CHECK_THROWS_WITH(decode_model(model_file(json), "test.glb"),
                      ContainsSubstring("test.glb") &&
                          ContainsSubstring("second set of texture coordinates"));
  }
  SECTION("tangents must be one for each corner") {
    // The triangle has three corners and is given the square's four tangents.
    const std::string json =
        with(R"({"POSITION": 4, "NORMAL": 5})", R"({"POSITION": 4, "NORMAL": 5, "TANGENT": 6})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "test.glb"),
                      ContainsSubstring("do not all have the same values"));
  }
}

TEST_CASE("A material's numbers must be ones the lighting can use", "[assets][model]") {
  const std::string_view given = R"("metallicFactor": 0, "roughnessFactor": 0.75)";
  const auto refused_for = [&](std::string_view replacement) {
    const std::string json = with(given, replacement);
    CHECK_THROWS_WITH(decode_model(model_file(json), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("material"));
  };
  SECTION("more metallic than metal") {
    refused_for(R"("metallicFactor": 1.5, "roughnessFactor": 0.75)");
  }
  SECTION("less rough than a mirror") {
    refused_for(R"("metallicFactor": 0, "roughnessFactor": -0.25)");
  }
  SECTION("giving off negative light") {
    const std::string json =
        with(R"("emissiveFactor": [1, 0.5, 0])", R"("emissiveFactor": [1, -0.5, 0])");
    CHECK_THROWS_WITH(decode_model(model_file(json), "test.glb"),
                      ContainsSubstring("test.glb") && ContainsSubstring("light"));
  }
}

TEST_CASE("A picture no material uses is not decoded", "[assets][model]") {
  // Neither texture is used now, so it does not matter that the picture's
  // bytes are no longer a PNG.
  Numbers numbers;
  numbers.picture.fill(0);
  const std::string json =
      with(R"("baseColorTexture": {"index": 1})", R"("baseColorFactor": [1, 1, 1, 1])",
           with(R"("baseColorTexture": {"index": 0})", R"("metallicFactor": 0)"));
  const Model model = decode_model(model_file(json, numbers), "test.glb");

  CHECK(model.materials.size() == 3);
  CHECK(model.images.empty());
}

TEST_CASE("A model's pictures must be PNGs inside the file", "[assets][model]") {
  SECTION("a damaged picture is refused, naming the model") {
    Numbers numbers;
    numbers.picture[20] = 0xFF;
    numbers.picture[21] = 0xFF;
    CHECK_THROWS_WITH(decode_model(model_file(description, numbers), "bad.glb"),
                      ContainsSubstring("Picture 0 in bad.glb"));
  }
  SECTION("a JPEG") {
    const std::string json = with(R"("mimeType": "image/png")", R"("mimeType": "image/jpeg")");
    CHECK_THROWS_WITH(decode_model(model_file(json), "photo.glb"),
                      ContainsSubstring("has a picture that is not a PNG"));
  }
  SECTION("a picture in another file") {
    const std::string json =
        with(R"({"bufferView": 6, "mimeType": "image/png"})", R"({"uri": "hull.png"})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "split.glb"),
                      ContainsSubstring("keeps a picture in another file"));
  }
  // The rule holds for a picture that no material uses, too. Nothing is
  // decoded to find out: what the file says about the picture is enough.
  const std::string unused =
      with(R"("baseColorTexture": {"index": 1})", R"("baseColorFactor": [1, 1, 1, 1])",
           with(R"("baseColorTexture": {"index": 0})", R"("metallicFactor": 0)"));
  SECTION("a JPEG that no material uses") {
    const std::string json =
        with(R"("mimeType": "image/png")", R"("mimeType": "image/jpeg")", unused);
    CHECK_THROWS_WITH(decode_model(model_file(json), "spare.glb"),
                      ContainsSubstring("spare.glb has a picture that is not a PNG"));
  }
  SECTION("a picture in another file that no material uses") {
    const std::string json =
        with(R"({"bufferView": 6, "mimeType": "image/png"})", R"({"uri": "hull.png"})", unused);
    CHECK_THROWS_WITH(decode_model(model_file(json), "apart.glb"),
                      ContainsSubstring("apart.glb keeps a picture in another file"));
  }
  SECTION("a material that uses a mesh's second set of texture coordinates") {
    const std::string json = with(R"("baseColorTexture": {"index": 1})",
                                  R"("baseColorTexture": {"index": 1, "texCoord": 1})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "second.glb"),
                      ContainsSubstring("second set of texture coordinates"));
  }
  SECTION("a mesh whose material is not there") {
    const std::string json = with(R"("material": 0)", R"("material": 9)");
    CHECK_THROWS_AS(decode_model(model_file(json), "missing.glb"), Error);
  }
}

TEST_CASE("A model's nodes carry their place in the whole model", "[assets][model]") {
  const Model model = decode_model(model_file(), "test.glb");

  // "Empty" has no mesh and is left out.
  REQUIRE(model.nodes.size() == 2);
  const ModelNode &body = model.nodes[0];
  CHECK(body.name == "Body");
  CHECK(body.meshes == std::vector<std::size_t>{0});
  CHECK(close(body.transform * glm::vec4{0, 0, 0, 1}, {1, 2, 3}));

  // The point one metre along the propeller's own X axis is doubled to two
  // metres, swung round to face away (-Z), lifted one metre, and then moved
  // with the body.
  const ModelNode &propeller = model.nodes[1];
  CHECK(propeller.name == "Propeller");
  CHECK(propeller.meshes == std::vector<std::size_t>{1});
  CHECK(close(propeller.transform * glm::vec4{1, 0, 0, 1}, {1, 3, 1}));
}

// The description with a camera and a light placed in it. "Empty" is moved
// five metres along Z and given two children: "Eye", a metre above it, which
// holds a camera, and "Lamp", turned a quarter turn about X so that its -Z
// points down, which holds a light.
std::string with_camera_and_light(std::string_view camera = R"({"type": "perspective",
     "perspective": {"yfov": 0.8, "znear": 0.1, "zfar": 100, "aspectRatio": 1.5}})",
                                  std::string_view light = R"({"type": "directional",
     "color": [1, 0.5, 0.25], "intensity": 3})") {
  const std::string json = with(R"({"name": "Empty"})",
                                R"({"name": "Empty", "translation": [0, 0, 5], "children": [3, 4]},
    {"name": "Eye", "camera": 0, "translation": [0, 1, 0]},
    {"name": "Lamp", "rotation": [-0.70710678, 0, 0, 0.70710678],
     "extensions": {"KHR_lights_punctual": {"light": 0}}})");
  return with(R"("meshes": [)",
              std::format(R"("extensionsUsed": ["KHR_lights_punctual"],
  "extensions": {{"KHR_lights_punctual": {{"lights": [{}]}}}},
  "cameras": [{}],
  "meshes": [)",
                          light, camera),
              json);
}

TEST_CASE("A model's cameras and lights are placed where its nodes put them", "[assets][model]") {
  const Model model = decode_model(model_file(with_camera_and_light()), "test.glb");

  REQUIRE(model.cameras.size() == 1);
  const ModelCamera &camera = model.cameras[0];
  // Placed by both nodes: five metres along Z and one up.
  CHECK(close(camera.transform * glm::vec4{0, 0, 0, 1}, {0, 1, 5}));
  // Looking the way its own -Z goes, which nothing has turned.
  CHECK(close(camera.transform * glm::vec4{0, 0, -1, 0}, {0, 0, -1}));
  CHECK(camera.vertical_fov == 0.8F);
  CHECK(camera.aspect == 1.5F);
  CHECK(camera.near == 0.1F);
  CHECK(camera.far == 100.0F);

  REQUIRE(model.lights.size() == 1);
  const ModelLight &light = model.lights[0];
  CHECK(light.name.empty());
  CHECK(light.kind == LightKind::Directional);
  CHECK(close(light.colour, {1, 0.5F, 0.25F}));
  CHECK(light.intensity == 3.0F);
  // A quarter turn about X takes -Z to -Y: it shines straight down.
  CHECK(close(light.transform * glm::vec4{0, 0, -1, 0}, {0, -1, 0}));

  // And the meshes are as before: the new nodes have none.
  CHECK(model.nodes.size() == 2);
}

TEST_CASE("A camera without perspective is left out, and the rest is read", "[assets][model]") {
  const Model model = decode_model(
      model_file(with_camera_and_light(
          R"({"type": "orthographic", "orthographic": {"xmag": 1, "ymag": 1, "znear": 0.1, "zfar": 10}})",
          R"({"type": "spot", "spot": {"outerConeAngle": 0.5}})")),
      "test.glb");
  CHECK(model.cameras.empty());
  REQUIRE(model.lights.size() == 1);
  // Nothing said of colour or brightness: white, and 1.
  CHECK(model.lights[0].kind == LightKind::Spot);
  CHECK(close(model.lights[0].colour, {1, 1, 1}));
  CHECK(model.lights[0].intensity == 1.0F);
  // And a model with neither has none.
  const Model plain = decode_model(model_file(), "test.glb");
  CHECK(plain.cameras.empty());
  CHECK(plain.lights.empty());
}

TEST_CASE("Cameras and lights that make no sense are refused", "[assets][model]") {
  const auto refused = [](std::string_view camera, std::string_view light) {
    return decode_model(model_file(with_camera_and_light(camera, light)), "test.glb");
  };
  const std::string_view sun = R"({"type": "directional"})";
  // A camera that sees nothing is refused by the format's own checks; one
  // that sees all the way round, or ends before it starts, by the loader's.
  CHECK_THROWS_AS(
      refused(R"({"type": "perspective", "perspective": {"yfov": 0, "znear": 0.1}})", sun), Error);
  CHECK_THROWS_WITH(
      refused(R"({"type": "perspective", "perspective": {"yfov": 4, "znear": 0.1}})", sun),
      ContainsSubstring("cannot see anything"));
  CHECK_THROWS_WITH(
      refused(R"({"type": "perspective", "perspective": {"yfov": 1, "znear": 2, "zfar": 1}})", sun),
      ContainsSubstring("cannot see anything"));
  // And numbers too large for a float, which arrive as ones without end.
  for (
      const std::string_view endless :
      {R"({"type": "perspective", "perspective": {"yfov": 1, "znear": 1e39}})",
       R"({"type": "perspective", "perspective": {"yfov": 1, "znear": 0.1, "zfar": 1e39}})",
       R"({"type": "perspective", "perspective": {"yfov": 1, "znear": 0.1, "aspectRatio": 1e39}})"}) {
    CAPTURE(endless);
    CHECK_THROWS_WITH(refused(endless, sun), ContainsSubstring("cannot see anything"));
  }
  // A light of less than no colour, or less than no brightness.
  const std::string_view eye =
      R"({"type": "perspective", "perspective": {"yfov": 1, "znear": 0.1}})";
  CHECK_THROWS_WITH(refused(eye, R"({"type": "point", "color": [1, -1, 1]})"),
                    ContainsSubstring("not a number of light"));
  CHECK_THROWS_WITH(refused(eye, R"({"type": "point", "intensity": -2})"),
                    ContainsSubstring("not a number of light"));
  // A node that names a camera there is not.
  CHECK_THROWS_AS(
      decode_model(model_file(with(R"("camera": 0)", R"("camera": 7)", with_camera_and_light())),
                   "test.glb"),
      Error);
}

TEST_CASE("A material is single-sided unless it says otherwise", "[assets][model]") {
  // glTF's default: the test model's materials say nothing.
  const Model plain = decode_model(model_file(), "test.glb");
  REQUIRE(plain.materials.size() == 3);
  for (const ModelMaterial &material : plain.materials) {
    CHECK_FALSE(material.double_sided);
  }
  const Model sheet = decode_model(
      model_file(with(R"({"name": "Canvas", )", R"({"name": "Canvas", "doubleSided": true, )")),
      "test.glb");
  CHECK_FALSE(sheet.materials[0].double_sided);
  CHECK(sheet.materials[1].double_sided);
}

TEST_CASE("Two nodes can share a mesh", "[assets][model]") {
  const Model model = decode_model(
      model_file(with(R"("name": "Propeller", "mesh": 1)", R"("name": "Propeller", "mesh": 0)")),
      "test.glb");

  REQUIRE(model.nodes.size() == 2);
  CHECK(model.nodes[0].meshes == model.nodes[1].meshes);
}

TEST_CASE("Files that are not readable models are refused by name", "[assets][model]") {
  SECTION("a file that does not exist") {
    CHECK_THROWS_WITH(load_model("no-such-file.glb"), ContainsSubstring("no-such-file.glb"));
    CHECK_THROWS_AS(load_model("no-such-file.glb"), Error);
  }
  SECTION("no bytes at all") {
    CHECK_THROWS_WITH(decode_model({}, "nothing.glb"), ContainsSubstring("nothing.glb is empty"));
  }
  SECTION("bytes that are not a model") {
    const std::string text = "This is a text file, not a model.";
    CHECK_THROWS_WITH(decode_model(std::as_bytes(std::span{text}), "notes.glb"),
                      ContainsSubstring("notes.glb is not a binary glTF"));
  }
  SECTION("a model cut off half way") {
    const std::vector<std::byte> whole = model_file();
    CHECK_THROWS_AS(decode_model(std::span{whole}.first(whole.size() / 2), "half.glb"), Error);
  }
  SECTION("a mesh with no normals") {
    CHECK_THROWS_WITH(decode_model(model_file(with(R"(, "NORMAL": 5)", "")), "bare.glb"),
                      ContainsSubstring("bare.glb has a mesh with no normals"));
  }
  SECTION("a mesh made of lines") {
    const std::string lines = with(R"("NORMAL": 5}})", R"("NORMAL": 5}, "mode": 1})");
    CHECK_THROWS_WITH(decode_model(model_file(lines), "lines.glb"),
                      ContainsSubstring("not made of separate triangles"));
  }
}

TEST_CASE("A damaged model is refused, not followed out of bounds", "[assets][model]") {
  SECTION("more values than the file holds") {
    // Seven indices where there is room for six.
    const std::string json =
        with(R"("count": 6, "type": "SCALAR")", R"("count": 7, "type": "SCALAR")");
    CHECK_THROWS_AS(decode_model(model_file(json), "long.glb"), Error);
  }
  SECTION("a block of data that runs past the end of the file") {
    // The description says there is more data than the file holds, and the
    // triangle's normals are said to be in the part that is not there.
    const std::string longer =
        with(R"("buffers": [{"byteLength": 352}])", R"("buffers": [{"byteLength": 9000}])");
    const std::string json = with(R"("byteOffset": 176, "byteLength": 36)",
                                  R"("byteOffset": 176, "byteLength": 3600)", longer);
    CHECK_THROWS_WITH(decode_model(model_file(json), "past.glb"),
                      ContainsSubstring("refers to data that is not in the file"));
  }
  SECTION("indices that do not make whole triangles") {
    const std::string json =
        with(R"("count": 6, "type": "SCALAR")", R"("count": 5, "type": "SCALAR")");
    CHECK_THROWS_WITH(decode_model(model_file(json), "odd.glb"),
                      ContainsSubstring("do not make whole triangles"));
  }
  SECTION("a triangle that uses a vertex that is not there") {
    Numbers numbers;
    numbers.square_indices[4] = 4;
    CHECK_THROWS_WITH(decode_model(model_file(description, numbers), "stray.glb"),
                      ContainsSubstring("uses a vertex that is not there"));
  }
  SECTION("values of the wrong kind") {
    // Texture coordinates declared as three numbers each, not two.
    const std::string json = with(R"("count": 4, "type": "VEC2")", R"("count": 4, "type": "VEC3")");
    CHECK_THROWS_AS(decode_model(model_file(json), "kind.glb"), Error);
  }
  SECTION("a node that is its own ancestor") {
    const std::string json =
        with(R"("scale": [2, 2, 2]})", R"("scale": [2, 2, 2], "children": [0]})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "loop.glb"),
                      ContainsSubstring("is its own ancestor"));
  }
  SECTION("a loop among nodes that the scene does not use") {
    // The scene has only the body; the unused node is made its own child.
    const std::string scene =
        with(R"("scenes": [{"nodes": [0, 2]}])", R"("scenes": [{"nodes": [0]}])");
    const std::string json =
        with(R"({"name": "Empty"})", R"({"name": "Empty", "children": [2]})", scene);
    CHECK_THROWS_WITH(decode_model(model_file(json), "aside.glb"),
                      ContainsSubstring("is its own ancestor"));
  }
  SECTION("a node with two parents") {
    // The propeller hangs from the body already.
    const std::string json = with(R"({"name": "Empty"})", R"({"name": "Empty", "children": [1]})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "shared.glb"),
                      ContainsSubstring("has two parents"));
  }
  SECTION("a scene that names a node which hangs from another") {
    const std::string json =
        with(R"("scenes": [{"nodes": [0, 2]}])", R"("scenes": [{"nodes": [0, 1, 2]}])");
    CHECK_THROWS_WITH(decode_model(model_file(json), "scene.glb"),
                      ContainsSubstring("names a node twice, or one that has a parent"));
  }
  SECTION("a node that uses a mesh that is not there") {
    const std::string json = with(R"("name": "Body", "mesh": 0)", R"("name": "Body", "mesh": 7)");
    CHECK_THROWS_AS(decode_model(model_file(json), "nomesh.glb"), Error);
  }
  SECTION("indices that are not whole numbers") {
    // The twelve bytes of indices declared as three floats (5126), not six
    // 16-bit whole numbers (5123).
    const std::string json = with(R"("componentType": 5123, "count": 6, "type": "SCALAR")",
                                  R"("componentType": 5126, "count": 3, "type": "SCALAR")");
    CHECK_THROWS_WITH(decode_model(model_file(json), "float.glb"),
                      ContainsSubstring("indices of the wrong kind"));
  }
}

TEST_CASE("A model that claims far more data than it has is refused before any is set aside",
          "[assets][model]") {
  // The triangle is said to have a million million corners, and the file to
  // be long enough to hold them. Believing that count would mean asking for
  // tens of terabytes of memory before finding that the data is not there.
  std::string json = with(R"({"bufferView": 4, "componentType": 5126, "count": 3)",
                          R"({"bufferView": 4, "componentType": 5126, "count": 1000000000000)");
  json = with(R"({"bufferView": 5, "componentType": 5126, "count": 3)",
              R"({"bufferView": 5, "componentType": 5126, "count": 1000000000000)", json);
  json = with(R"("byteOffset": 140, "byteLength": 36)",
              R"("byteOffset": 140, "byteLength": 12000000000000)", json);
  json = with(R"("byteOffset": 176, "byteLength": 36)",
              R"("byteOffset": 176, "byteLength": 12000000000000)", json);
  json = with(R"("buffers": [{"byteLength": 352}])",
              R"("buffers": [{"byteLength": 13000000000000}])", json);
  CHECK_THROWS_WITH(decode_model(model_file(json), "claims.glb"),
                    ContainsSubstring("refers to data that is not in the file"));
}

TEST_CASE("A model with data written as text in its description is refused unread",
          "[assets][model]") {
  // fastgltf decodes such data while it parses, and writes past the end of
  // its memory when the text is shorter than a whole group of four letters,
  // as "AAAAA" is. The file must be refused before fastgltf is given it.
  SECTION("written plainly") {
    const std::string json = with(
        R"("buffers": [)",
        R"("buffers": [{"uri": "data:application/octet-stream;base64,AAAAA", "byteLength": 3},)");
    CHECK_THROWS_WITH(decode_model(model_file(json), "text.glb"),
                      ContainsSubstring("text.glb keeps some of its data as text"));
  }
  SECTION("with its first letter written as an escape") {
    // JSON reads \u0064 as the letter d.
    const std::string json = with(
        R"("buffers": [)",
        R"("buffers": [{"uri": "\u0064ata:application/octet-stream;base64,AAAAA", "byteLength": 3},)");
    CHECK_THROWS_WITH(decode_model(model_file(json), "escaped.glb"),
                      ContainsSubstring("keeps some of its data as text"));
  }
  SECTION("the word inside a name is no reason to refuse") {
    const std::string json = with(R"("name": "Empty")", R"("name": "Metadata: none")");
    CHECK(decode_model(model_file(json), "named.glb").meshes.size() == 2);
  }
}

TEST_CASE("A decoded model may not take more memory than the limit", "[assets][model]") {
  // The square has four vertices and six indices, the triangle three of each.
  // Each mesh is counted, whether or not it shares its data with another. Two
  // nodes have a mesh; each has a list of one, and their names, "Body" and
  // "Propeller", have thirteen letters between them. There are three
  // materials, whose names have fifteen letters, and one picture, of two
  // pixels by two at four bytes a pixel.
  const std::size_t needed = 7 * sizeof(ModelVertex) + 9 * sizeof(std::uint32_t) +
                             2 * sizeof(ModelNode) + 2 * sizeof(std::size_t) + 13 +
                             3 * sizeof(ModelMaterial) + 15 + sizeof(Image) +
                             std::size_t{2} * 2 * 4;
  CHECK(decode_model(model_file(), "fits.glb", needed).meshes.size() == 2);
  CHECK_THROWS_WITH(decode_model(model_file(), "large.glb", needed - 1),
                    ContainsSubstring("large.glb is too large"));

  SECTION("a long name counts for its length") {
    // A thousand letters in place of the four of "Body".
    const std::string renamed =
        with(R"("name": "Body")", std::format(R"("name": "{}")", std::string(1000, 'B')));
    CHECK(decode_model(model_file(renamed), "named.glb", needed + 996).nodes.size() == 2);
    CHECK_THROWS_WITH(decode_model(model_file(renamed), "named.glb", needed + 995),
                      ContainsSubstring("named.glb is too large"));
  }
}

TEST_CASE("Indexes that the format checker would follow are checked first", "[assets][model]") {
  // fastgltf's validate() looks these up without checking them. None is read
  // by the loader itself. Under the address sanitizer an unchecked lookup
  // stops the test run, so these also guard against the check being removed.
  SECTION("a sparse accessor's buffer views") {
    const std::string json =
        with(R"({"bufferView": 5, "componentType": 5126, "count": 3, "type": "VEC3"})",
             R"({"bufferView": 5, "componentType": 5126, "count": 3, "type": "VEC3",
                 "sparse": {"count": 1,
                            "indices": {"bufferView": 999999, "componentType": 5123},
                            "values": {"bufferView": 999999}}})");
    CHECK_THROWS_WITH(decode_model(model_file(json), "sparse.glb"),
                      ContainsSubstring("refers to data that is not in the file"));
  }
  SECTION("an animation channel's sampler") {
    const std::string json = with(R"("scene": 0,)", R"("scene": 0,
      "animations": [{
        "channels": [{"sampler": 999999, "target": {"node": 0, "path": "translation"}}],
        "samplers": [{"input": 0, "output": 0}]}],)");
    CHECK_THROWS_WITH(decode_model(model_file(json), "channel.glb"),
                      ContainsSubstring("refers to data that is not in the file"));
  }
  SECTION("an animation sampler's accessors") {
    const std::string json = with(R"("scene": 0,)", R"("scene": 0,
      "animations": [{
        "channels": [{"sampler": 0, "target": {"node": 0, "path": "translation"}}],
        "samplers": [{"input": 999999, "output": 0}]}],)");
    CHECK_THROWS_WITH(decode_model(model_file(json), "sampler.glb"),
                      ContainsSubstring("refers to data that is not in the file"));
  }
}

TEST_CASE("Khronos' metal and roughness spheres can be read", "[assets][model]") {
  // A standard test model, kept with Git LFS (assets/khronos/). A checkout
  // without Git LFS has a small text pointer there instead, which is
  // refused: this is what notices.
  const Model model =
      load_model(std::filesystem::path{AIRSHIP_ASSET_DIRECTORY} / "khronos/MetalRoughSpheres.glb");
  // One material for every sphere, its colour and its metal and roughness
  // from two pictures, and the spheres themselves in a few meshes.
  REQUIRE(model.materials.size() == 1);
  CHECK(model.materials[0].base_colour_image.has_value());
  CHECK(model.materials[0].metal_rough_image.has_value());
  CHECK(model.images.size() == 2);
  CHECK(model.meshes.size() == 5);
  CHECK(model.nodes.size() == 5);
  CHECK(model.cameras.empty());
  CHECK(model.lights.empty());
}
