#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// What the renderer keeps for every model to share.
struct Shared {
  explicit Shared(const Device &device)
      : sampler{create_sampler(device)}, layout{create_material_layout(device)},
        white{device, white_pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
        plain{device,
              *layout,
              {.base_colour = white, .metal_rough = white, .normal = white},
              *sampler} {}

  [[nodiscard]] ModelSurroundings surroundings() const {
    return {.material_layout = *layout, .sampler = *sampler, .white = &white, .plain = &plain};
  }

  static constexpr std::array white_pixel{std::byte{255}, std::byte{255}, std::byte{255},
                                          std::byte{255}};
  vk::raii::Sampler sampler;
  vk::raii::DescriptorSetLayout layout;
  Texture white;
  Material plain;
};

constexpr std::array two_by_two{
    std::byte{255}, std::byte{0},   std::byte{0},   std::byte{255}, std::byte{0},   std::byte{255},
    std::byte{0},   std::byte{255}, std::byte{0},   std::byte{0},   std::byte{255}, std::byte{255},
    std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255},
};

ModelSource::Mesh triangle(std::optional<std::size_t> texture = std::nullopt) {
  return {
      .vertices = {Vertex{.position = {0.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
                   Vertex{.position = {1.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
                   Vertex{.position = {0.0F, 1.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}}},
      .indices = {0, 1, 2},
      .colour = {1.0F, 0.5F, 0.25F, 1.0F},
      .texture = texture,
  };
}

// How rough (green) and how metallic (blue) at each of four places.
constexpr std::array made_of_two_by_two{
    std::byte{0}, std::byte{255}, std::byte{0},   std::byte{255}, std::byte{0},   std::byte{128},
    std::byte{0}, std::byte{255}, std::byte{0},   std::byte{64},  std::byte{255}, std::byte{255},
    std::byte{0}, std::byte{0},   std::byte{255}, std::byte{255},
};

// Two meshes, one with a picture, and three parts: the plain mesh is placed
// twice.
ModelSource two_meshes() {
  ModelSource source;
  source.meshes = {triangle(), triangle(0)};
  source.textures = {TextureSource{.extent = {.width = 2, .height = 2}, .pixels = two_by_two}};
  source.parts = {
      {.mesh = 0},
      {.mesh = 1},
      {.mesh = 0, .transform = glm::translate(glm::mat4{1.0F}, glm::vec3{2.0F, 0.0F, 0.0F})},
  };
  return source;
}

} // namespace

TEST_CASE("A model puts its meshes and textures on the GPU", "[gfx][model]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  {
    const Model model{*device, two_meshes(), shared.surroundings()};

    CHECK(model.mesh_count() == 2);
    CHECK(model.texture_count() == 1);
    CHECK(model.part_count() == 3);
    // Two buffers for each mesh and one image for the texture. A mesh placed
    // twice is on the GPU once. On a GPU that follows rays each mesh has a
    // solid as well.
    CHECK(memory_usage(*device).allocations == before + 5 + (device->traces_rays() ? 2 : 0));
  }

  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A model makes a material for each different set of pictures", "[gfx][model]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  {
    ModelSource source;
    source.textures = {
        TextureSource{.extent = {.width = 2, .height = 2}, .pixels = two_by_two},
        TextureSource{.extent = {.width = 2, .height = 2},
                      .pixels = made_of_two_by_two,
                      .colour_space = ColourSpace::Linear},
    };
    // No pictures; a colour; the numbers; both; and both again.
    source.meshes = {triangle(), triangle(0), triangle(), triangle(0), triangle(0)};
    source.meshes[2].metal_rough_texture = 1;
    source.meshes[3].metal_rough_texture = 1;
    source.meshes[4].metal_rough_texture = 1;
    for (std::size_t mesh = 0; mesh < source.meshes.size(); ++mesh) {
      source.parts.push_back({.mesh = mesh});
    }
    const Model model{*device, source, shared.surroundings()};

    CHECK(model.texture_count() == 2);
    // The mesh with none uses the plain material, which is not the model's,
    // and the last two share one.
    CHECK(model.material_count() == 3);
    // Each texture is stored as its source says: the colours so that the GPU
    // turns them into real brightness when read, the numbers as they are.
    CHECK(model.texture_format(0) == vk::Format::eR8G8B8A8Srgb);
    CHECK(model.texture_format(1) == vk::Format::eR8G8B8A8Unorm);
    CHECK_THROWS_WITH(model.texture_format(2), ContainsSubstring("has no texture 2"));
    // Two buffers for each mesh and an image for each texture. Materials
    // take no memory of this kind. On a GPU that follows rays each mesh has
    // a solid as well.
    CHECK(memory_usage(*device).allocations ==
          before + 12 + (device->traces_rays() ? model.mesh_count() : 0));
  }

  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A model with nothing in it can be made and draws nothing", "[gfx][model]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};

  const Model model{*device, ModelSource{}, shared.surroundings()};

  CHECK(model.part_count() == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A model that refers to what it does not have is refused", "[gfx][model]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  SECTION("a part whose mesh is not there") {
    ModelSource source = two_meshes();
    source.parts.push_back({.mesh = 2});
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses mesh 2, and the model has 2"));
  }
  SECTION("a mesh whose texture is not there") {
    ModelSource source = two_meshes();
    source.meshes[0].texture = 1;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 1, and the model has 1"));
  }
  SECTION("a mesh whose picture of metal and roughness is not there") {
    ModelSource source = two_meshes();
    source.meshes[0].metal_rough_texture = 1;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 1, and the model has 1"));
  }
  SECTION("a picture of colours used for metal and roughness") {
    ModelSource source = two_meshes();
    source.meshes[0].metal_rough_texture = 0;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 0 for how metallic and rough it is, which "
                                        "needs a texture of plain numbers"));
  }
  SECTION("a picture of colours used for bumps") {
    ModelSource source = two_meshes();
    source.meshes[0].normal_texture = 0;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 0 for which way its surface faces, which "
                                        "needs a texture of plain numbers"));
  }
  SECTION("a picture of bumps that is not there, or applied by no amount at all") {
    ModelSource source = two_meshes();
    source.textures[0].colour_space = ColourSpace::Linear;
    source.meshes[1].texture = std::nullopt;
    source.meshes[0].normal_texture = 1;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 1, and the model has 1"));
    source.meshes[0].normal_texture = 0;
    source.meshes[0].normal_scale = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("by an amount that is not a number"));
    // Without the picture the amount means nothing, and is not looked at.
    source.meshes[0].normal_texture = std::nullopt;
    CHECK_NOTHROW((Model{*device, source, shared.surroundings()}));
  }
  SECTION("a picture of plain numbers used for colour") {
    ModelSource source = two_meshes();
    source.textures[0].colour_space = ColourSpace::Linear;
    CHECK_THROWS_WITH((Model{*device, source, shared.surroundings()}),
                      ContainsSubstring("uses texture 0 for its colour, which needs a texture "
                                        "of colours"));
  }
  SECTION("a mesh that cannot be drawn") {
    ModelSource source = two_meshes();
    source.meshes[1].indices = {0, 1, 3};
    CHECK_THROWS_AS((Model{*device, source, shared.surroundings()}), Error);
  }
  SECTION("no white texture") {
    ModelSurroundings surroundings = shared.surroundings();
    surroundings.white = nullptr;
    CHECK_THROWS_WITH((Model{*device, two_meshes(), surroundings}),
                      ContainsSubstring("needs the white texture"));
  }
  SECTION("no plain material") {
    ModelSurroundings surroundings = shared.surroundings();
    surroundings.plain = nullptr;
    CHECK_THROWS_WITH((Model{*device, two_meshes(), surroundings}),
                      ContainsSubstring("needs the plain material"));
  }

  // Whatever had been made before the fault was found is given back.
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}
