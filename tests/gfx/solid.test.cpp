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

constexpr std::array square{
    Vertex{.position = {-1.0F, -1.0F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}},
    Vertex{.position = {1.0F, -1.0F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},
    Vertex{.position = {1.0F, 1.0F, 0.0F}, .colour = {0.0F, 0.0F, 1.0F}},
    Vertex{.position = {-1.0F, 1.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
};
constexpr std::array<std::uint32_t, 6> two_triangles{0, 1, 2, 2, 3, 0};

// A device that follows rays, or the test is skipped: there is nothing to
// build on a GPU that does not.
std::unique_ptr<Device> device_that_follows_rays() {
  auto device = open_device({.validation = Validation::Required});
  if (!device->traces_rays()) {
    SKIP("This GPU does not follow rays.");
  }
  return device;
}

} // namespace

TEST_CASE("A solid is built from a mesh and kept in the GPU's own memory", "[gfx][solid]") {
  const auto device = device_that_follows_rays();
  const Mesh mesh{*device, square, two_triangles};
  const std::uint64_t before = memory_usage(*device).allocations;
  {
    const Solid solid{*device, mesh};
    CHECK(solid.address() != 0);
    CHECK(solid.size() > 0);
    // What the building worked in is given back when it is done.
    CHECK(memory_usage(*device).allocations == before + 1);
  }
  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A scene of solids is built from none, from some, and from more than it had room for",
          "[gfx][solid]") {
  const auto device = device_that_follows_rays();
  const Mesh mesh{*device, square, two_triangles};
  const Solid solid{*device, mesh};
  SolidScene scene{*device, 2};
  CHECK(scene.room() == 2);

  run_commands(*device,
               [&](const vk::raii::CommandBuffer &commands) { scene.build(commands, {}); });
  CHECK(scene.count() == 0);

  std::vector<PlacedSolid> placed;
  for (int each = 0; each < 5; ++each) {
    const glm::vec3 along{3.0F * static_cast<float>(each), 0.0F, 0.0F};
    placed.push_back(
        {.solid = solid.address(), .placement = glm::translate(glm::mat4{1.0F}, along)});
  }
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    scene.build(commands, std::span{placed}.first(2));
  });
  CHECK(scene.count() == 2);
  CHECK(scene.room() == 2);
  const vk::AccelerationStructureKHR small = scene.handle();

  // More than there was room for: it grows, and what a shader is handed is
  // a new one.
  run_commands(*device,
               [&](const vk::raii::CommandBuffer &commands) { scene.build(commands, placed); });
  CHECK(scene.count() == 5);
  CHECK(scene.room() >= 5);
  CHECK(scene.handle() != small);
  // What was outgrown waits for the frames that may still be using it.
  CHECK(device->retired().size() == 4);
  device->retired().flush();
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Nothing is built for following rays on a GPU that does not follow them",
          "[gfx][solid]") {
  const auto device = open_device({.validation = Validation::Required, .trace_rays = false});
  const Mesh mesh{*device, square, two_triangles};
  CHECK_THROWS_WITH((Solid{*device, mesh}), ContainsSubstring("does not follow rays"));
  CHECK_THROWS_WITH(SolidScene{*device}, ContainsSubstring("does not follow rays"));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A buffer in the GPU's own memory is not written or read from here", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  Buffer buffer{*device, 64, vk::BufferUsageFlagBits::eStorageBuffer, BufferMemory::GpuOnly};
  const std::array<std::byte, 4> data{};
  CHECK_THROWS_WITH(buffer.write(data), ContainsSubstring("cannot be written"));
  CHECK_THROWS_WITH(buffer.bytes(), ContainsSubstring("cannot be read"));
  CHECK(device->validation_message_count() == 0);
}
