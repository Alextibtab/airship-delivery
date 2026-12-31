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
  const std::uint64_t made = device->traces_rays() ? 6 : 4;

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
    // Two buffers for each model's one mesh, and on a GPU that follows rays
    // a solid for it. The same model listed twice is on the GPU twice: a
    // scene does not look for repeats.
    CHECK(memory_usage(*device).allocations == before + made);
  }

  // The models are not destroyed with the scene, because a frame could still
  // be drawing them. They wait in the device's queue.
  CHECK(memory_usage(*device).allocations == before + made);
  CHECK(device->retired().size() == 1);
  // No frame is in flight in a test, so they can go at once.
  device->retired().flush();
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A scene lists a solid for each part, placed where the part is now", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  SceneSource source;
  source.items.push_back({.model = triangles(1)});
  // The second model has two meshes: its first and last parts are of one,
  // and the part between them of the other.
  ModelSource three = triangles(3);
  three.meshes.push_back(three.meshes.front());
  three.parts[1].mesh = 1;
  three.parts[2].transform = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 2.0F, 0.0F});
  // The second model is turned a quarter about Z as well as moved, so that its
  // placement and a part's own give different answers multiplied in the two
  // orders. Two plain moves would not.
  const glm::mat4 far_off =
      glm::rotate(glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 0.0F, -5.0F}),
                  glm::half_pi<float>(), glm::vec3{0.0F, 0.0F, 1.0F});
  source.items.push_back({.model = std::move(three), .placement = far_off});
  {
    Scene scene{*device, source, shared.surroundings()};
    const std::vector<PlacedSolid> placed = scene.placed_solids();
    if (device->traces_rays()) {
      REQUIRE(placed.size() == 4);
      // Each part's solid is its own mesh's: three meshes, three solids,
      // and the two parts of one mesh name the same one.
      CHECK(placed[0].solid != 0);
      CHECK(placed[1].solid != placed[0].solid);
      CHECK(placed[2].solid != placed[0].solid);
      CHECK(placed[2].solid != placed[1].solid);
      CHECK(placed[3].solid == placed[1].solid);
      // And each is placed by its model's placement times its own.
      CHECK(placed[0].placement == glm::mat4{1.0F});
      CHECK(placed[1].placement == far_off);
      CHECK(placed[2].placement == far_off);
      // The last part is 2 along its model's own Y, which the turn has made
      // the world's -X: so that is where its middle is, turned as its model is.
      const glm::mat4 &last = placed[3].placement;
      CHECK(glm::distance(glm::vec3{last[3]}, glm::vec3{-2.0F, 0.0F, -5.0F}) < 1e-5F);
      CHECK(glm::mat3{last} == glm::mat3{far_off});
      // Moved, it is listed where it is now.
      scene.place(0, glm::translate(glm::mat4{1.0F}, glm::vec3{7.0F, 0.0F, 0.0F}));
      CHECK(scene.placed_solids()[0].placement ==
            glm::translate(glm::mat4{1.0F}, glm::vec3{7.0F, 0.0F, 0.0F}));
      // And a scene of them can be built from the list.
      SolidScene solids{*device};
      run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
        solids.build(commands, scene.placed_solids());
      });
      CHECK(solids.count() == 4);
    } else {
      CHECK(placed.empty());
    }
  }
  device->retired().flush();
  CHECK(device->validation_message_count() == 0);

  // On a GPU that does not follow rays there is nothing to list.
  const auto without = open_device({.validation = Validation::Required, .trace_rays = false});
  const Shared shared_without{*without};
  {
    const Scene scene{*without, source, shared_without.surroundings()};
    CHECK(scene.placed_solids().empty());
  }
  without->retired().flush();
  CHECK(without->validation_message_count() == 0);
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
  // Two buffers for each of the two meshes, and a solid for each on a GPU
  // that follows rays.
  CHECK(made == before + (device->traces_rays() ? 6 : 4));

  CHECK_THROWS_WITH(scene.place(2, turned), ContainsSubstring("no item 2"));
  CHECK_THROWS_AS(static_cast<void>(scene.placement(2)), Error);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A scene keeps where each thing was in the last frame drawn", "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  const glm::mat4 start = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 0.0F, -5.0F});
  const glm::mat4 first = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, 0.0F, -5.0F});
  const glm::mat4 second = glm::translate(glm::mat4{1.0F}, glm::vec3{2.0F, 0.0F, -5.0F});

  SceneSource source;
  source.items.push_back({.model = triangles(1), .placement = start});
  source.items.push_back({.model = triangles(1)});
  Scene scene{*device, source, shared.surroundings()};

  // Before any frame, everything was where it starts: nothing has moved.
  CHECK(scene.placement_before(0) == start);
  CHECK(scene.placement_before(1) == glm::mat4{1.0F});
  CHECK_FALSE(scene.moved(0));
  CHECK_FALSE(scene.moved(1));

  // Moved, it is somewhere new and was where it started. The other has not.
  scene.place(0, first);
  CHECK(scene.placement(0) == first);
  CHECK(scene.placement_before(0) == start);
  CHECK(scene.moved(0));
  CHECK_FALSE(scene.moved(1));
  // Moved again before any frame is drawn, it still was where the last frame
  // showed it, not where it stopped on the way.
  scene.place(0, second);
  CHECK(scene.placement_before(0) == start);

  // A frame is drawn: where it is now is where it was.
  scene.frame_drawn();
  CHECK(scene.placement(0) == second);
  CHECK(scene.placement_before(0) == second);
  CHECK_FALSE(scene.moved(0));
  // Put where it already is, it has not moved.
  scene.place(0, second);
  CHECK_FALSE(scene.moved(0));
  // Moved and put back within one frame, it has not moved either.
  scene.place(1, first);
  scene.place(1, glm::mat4{1.0F});
  CHECK_FALSE(scene.moved(1));
  // And a frame's worth of moving is from one frame to the next.
  scene.place(0, first);
  scene.frame_drawn();
  scene.place(0, start);
  CHECK(scene.placement_before(0) == first);
  CHECK(scene.moved(0));

  CHECK_THROWS_WITH(static_cast<void>(scene.placement_before(2)), ContainsSubstring("no item 2"));
  CHECK_THROWS_AS(static_cast<void>(scene.moved(2)), Error);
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
