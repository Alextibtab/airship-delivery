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

// What a renderer keeps for every scene to share (Renderer::surroundings),
// made here without a renderer, which would need a window.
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

// One triangle, placed as many times as asked.
ModelSource triangles(std::size_t parts) {
  ModelSource source;
  source.meshes.push_back({
      .vertices = {Vertex{.position = {0.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
                   Vertex{.position = {1.0F, 0.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
                   Vertex{.position = {0.0F, 1.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}}},
      .indices = {0, 1, 2},
      .colour = {1.0F, 0.5F, 0.25F, 1.0F},
      .texture = std::nullopt,
  });
  source.parts.assign(parts, {.mesh = 0});
  return source;
}

} // namespace

TEST_CASE("A scene puts each of its models on the GPU", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  {
    SceneSource source;
    source.items.push_back({.model = triangles(1)});
    source.items.push_back(
        {.model = triangles(3),
         .placement = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 0.0F, -5.0F})});
    const Scene scene{*device, source, shared.surroundings()};

    CHECK(scene.item_count() == 2);
    // Every part of every model is one draw.
    CHECK(scene.part_count() == 4);
    // Two buffers for each model's one mesh. The same model listed twice is
    // on the GPU twice: a scene does not look for repeats.
    CHECK(memory_usage(*device).allocations == before + 4);
  }

  // The models are not destroyed with the scene, because a frame could still
  // be drawing them. They wait in the device's queue.
  CHECK(memory_usage(*device).allocations == before + 4);
  CHECK(device->retired().size() == 1);
  // No frame is in flight in a test, so they can go at once.
  device->retired().flush();
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("What is in a scene can be moved", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;
  const glm::mat4 far_off = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 0.0F, -5.0F});
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});

  SceneSource source;
  source.items.push_back({.model = triangles(1)});
  source.items.push_back({.model = triangles(1), .placement = far_off});
  Scene scene{*device, source, shared.surroundings()};
  const auto made = memory_usage(*device).allocations;

  CHECK(scene.placement(0) == glm::mat4{1.0F});
  CHECK(scene.placement(1) == far_off);
  scene.place(0, turned);
  CHECK(scene.placement(0) == turned);
  CHECK(scene.placement(1) == far_off);
  // Moving is a number kept on this side; nothing is made or copied.
  CHECK(memory_usage(*device).allocations == made);
  CHECK(made == before + 4);

  CHECK_THROWS_WITH(scene.place(2, turned), ContainsSubstring("no item 2"));
  CHECK_THROWS_AS(static_cast<void>(scene.placement(2)), Error);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A scene with nothing in it can be made", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  const Scene scene{*device, SceneSource{}, shared.surroundings()};

  CHECK(scene.item_count() == 0);
  CHECK(scene.part_count() == 0);
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A scene with a model that cannot be made is refused", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const auto before = memory_usage(*device).allocations;

  SceneSource source;
  source.items.push_back({.model = triangles(1)});
  source.items.push_back({.model = triangles(1)});
  source.items[1].model.parts.push_back({.mesh = 1});
  CHECK_THROWS_WITH((Scene{*device, source, shared.surroundings()}),
                    ContainsSubstring("uses mesh 1, and the model has 1"));

  // The model that had been made before the fault was found is given back at
  // once, not by way of the queue: nothing can have drawn it.
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->retired().size() == 0);
  CHECK(device->validation_message_count() == 0);
}
