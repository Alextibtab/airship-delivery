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
        plain{device, *layout, white, *sampler} {}

  [[nodiscard]] ModelSurroundings surroundings() const {
    return {.material_layout = *layout, .sampler = *sampler, .plain = &plain};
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
    // twice is on the GPU once.
    CHECK(memory_usage(*device).allocations == before + 5);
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
  SECTION("a mesh that cannot be drawn") {
    ModelSource source = two_meshes();
    source.meshes[1].indices = {0, 1, 3};
    CHECK_THROWS_AS((Model{*device, source, shared.surroundings()}), Error);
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
