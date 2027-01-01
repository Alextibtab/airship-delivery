#include <catch2/catch_approx.hpp>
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

namespace {

// A camera at `eye` looking at `target`, seeing 60 degrees up and down in a
// picture twice as wide as it is high, as the game's is made.
glm::mat4 looking(glm::vec3 eye, glm::vec3 target) {
  return glm::perspective(glm::radians(60.0F), 2.0F, 0.1F, 10'000.0F) *
         glm::lookAt(eye, target, glm::vec3{0.0F, 1.0F, 0.0F});
}

} // namespace

TEST_CASE("The ball round a model holds every corner of every part", "[gfx][scene]") {
  ModelSource source = triangles(1);
  source.parts.push_back(
      {.mesh = 0, .transform = glm::translate(glm::mat4{1.0F}, glm::vec3{10.0F, 0.0F, 0.0F})});
  const Bounds bounds = bounds_of(source);
  // Corners from (0, 0, 0) to (11, 1, 0): the box's middle, and half its
  // diagonal.
  CHECK(glm::distance(bounds.middle, glm::vec3{5.5F, 0.5F, 0.0F}) < 1e-5F);
  CHECK(bounds.radius == Catch::Approx(std::sqrt(5.5F * 5.5F + 0.25F)));
  // Placed, it moves with the model and grows with its largest side.
  const Bounds moved =
      placed(bounds, glm::scale(glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 100.0F, 0.0F}),
                                glm::vec3{1.0F, 3.0F, 2.0F}));
  CHECK(glm::distance(moved.middle, glm::vec3{5.5F, 101.5F, 0.0F}) < 1e-4F);
  CHECK(moved.radius == Catch::Approx(3.0F * bounds.radius));
  // Nothing has no ball.
  CHECK(bounds_of(ModelSource{}).radius == 0.0F);
}

TEST_CASE("A ball is in view unless all of it is beyond one side of the picture", "[gfx][scene]") {
  const glm::mat4 view = looking({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, -1.0F});
  // Straight ahead, and far ahead: how far does not count.
  CHECK(in_view(view, {.middle = {0.0F, 0.0F, -50.0F}, .radius = 1.0F}));
  CHECK(in_view(view, {.middle = {0.0F, 0.0F, -500'000.0F}, .radius = 1.0F}));
  // Behind the camera.
  CHECK_FALSE(in_view(view, {.middle = {0.0F, 0.0F, 50.0F}, .radius = 1.0F}));
  // 100 m ahead the picture's top is 57.7 m up and its side 115.5 m out. A
  // ball just past an edge is out, and one that reaches back over it is in.
  CHECK_FALSE(in_view(view, {.middle = {0.0F, 70.0F, -100.0F}, .radius = 5.0F}));
  CHECK(in_view(view, {.middle = {0.0F, 70.0F, -100.0F}, .radius = 15.0F}));
  CHECK_FALSE(in_view(view, {.middle = {-130.0F, 0.0F, -100.0F}, .radius = 5.0F}));
  CHECK(in_view(view, {.middle = {-130.0F, 0.0F, -100.0F}, .radius = 20.0F}));
  CHECK(in_view(view, {.middle = {100.0F, 0.0F, -100.0F}, .radius = 1.0F}));
  // The camera inside the ball sees some of it wherever it looks.
  CHECK(in_view(view, {.middle = {0.0F, 0.0F, 30.0F}, .radius = 40.0F}));
}

TEST_CASE("A metre covers fewer pixels the further off a thing's nearest point is",
          "[gfx][scene]") {
  const glm::mat4 view = looking({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, -1.0F});
  // 60 degrees in 1080 pixels: at 100 m the picture is 115.47 m high, so a
  // metre is 9.35 pixels. The ball's nearest point is what counts.
  const Bounds ahead{.middle = {0.0F, 0.0F, -150.0F}, .radius = 50.0F};
  CHECK(pixels_a_metre(view, glm::vec3{0.0F}, ahead, 1080.0F) ==
        Catch::Approx(1080.0F / 115.47F).epsilon(1e-3));
  // Twice the pixels, twice as many to the metre; twice as far, half.
  CHECK(pixels_a_metre(view, glm::vec3{0.0F}, ahead, 2160.0F) ==
        Catch::Approx(2.0F * 1080.0F / 115.47F).epsilon(1e-3));
  CHECK(pixels_a_metre(view, glm::vec3{0.0F, 0.0F, 100.0F}, ahead, 1080.0F) ==
        Catch::Approx(0.5F * 1080.0F / 115.47F).epsilon(1e-3));
  // Inside the ball there is no telling how near its surface is.
  CHECK(std::isinf(pixels_a_metre(view, glm::vec3{0.0F, 0.0F, -140.0F}, ahead, 1080.0F)));
}

TEST_CASE("The coarsest copy whose grain is still small on screen is the one drawn",
          "[gfx][scene]") {
  const std::array grains{2.0F, 4.0F, 8.0F};
  // At 10 pixels a metre every copy's grain is far more than the pixels
  // allowed: the thing itself.
  CHECK(copy_to_draw(grains, 10.0F) == 0);
  CHECK(copy_to_draw(grains, std::numeric_limits<float>::infinity()) == 0);
  // 2 m at 2.5 pixels a metre is exactly the 5 pixels allowed.
  CHECK(copy_to_draw(grains, coarse_grain_pixels / 2.0F) == 1);
  CHECK(copy_to_draw(grains, 1.0F) == 2);
  CHECK(copy_to_draw(grains, 0.5F) == 3);
  CHECK(copy_to_draw(grains, 0.0F) == 3);
  // A thing with no copies is always itself.
  CHECK(copy_to_draw({}, 0.0F) == 0);
}

TEST_CASE("A scene draws a far thing from its coarser copy and lists that copy's solid",
          "[gfx][scene]") {
  const auto device = open_device({.validation = Validation::Required});
  const Shared shared{*device};
  {
    SceneSource source;
    // One thing with a copy of two parts and a copy of three, and one with
    // none.
    SceneSource::Item &item = source.items.emplace_back();
    item.model = triangles(1);
    item.coarser.push_back({.model = triangles(2), .grain = 2.0F});
    item.coarser.push_back({.model = triangles(3), .grain = 8.0F});
    source.items.push_back(
        {.model = triangles(1),
         .placement = glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, 0.0F, 5000.0F})});
    Scene scene{*device, source, shared.surroundings()};
    // Its own parts are what it is said to have, whatever is drawn.
    CHECK(scene.part_count() == 2);
    // Before anything is chosen, everything is drawn as it is.
    CHECK(scene.copy_drawn(0) == 0);
    CHECK(scene.drawn(1));

    const auto from = [&](float away) {
      const glm::vec3 eye{0.0F, 0.0F, away};
      scene.choose(looking(eye, glm::vec3{0.0F}), eye, 1080.0F);
    };
    // 935 pixels a metre at one metre: close to, the thing itself; at 400 m,
    // 2.3 pixels a metre, its first copy; at 2 km, under half a pixel, its
    // second.
    from(3.0F);
    CHECK(scene.copy_drawn(0) == 0);
    from(400.0F);
    CHECK(scene.copy_drawn(0) == 1);
    from(2000.0F);
    CHECK(scene.copy_drawn(0) == 2);
    // The other thing is behind that camera, and is not drawn; a thing with
    // no copies is always itself.
    CHECK_FALSE(scene.drawn(1));
    CHECK(scene.copy_drawn(1) == 0);
    CHECK(scene.drawn(0));
    // Rays are followed through what is drawn: the second copy's three
    // parts, and the unseen thing's one, whose shadow may still show.
    if (device->traces_rays()) {
      CHECK(scene.placed_solids().size() == 4);
    }
    CHECK_THROWS_AS(scene.copy_drawn(2), Error);
    CHECK_THROWS_AS(scene.drawn(2), Error);
  }
  device->retired().flush();
  CHECK(device->validation_message_count() == 0);
}
