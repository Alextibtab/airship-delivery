#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("The draw constants are a 4 by 4 matrix and a colour, all floats", "[gfx][pipeline]") {
  // The shader declares the same struct and reads these bytes as they are.
  STATIC_CHECK(sizeof(DrawConstants) == (16 + 4) * sizeof(float));
  STATIC_CHECK(offsetof(DrawConstants, colour) == 16 * sizeof(float));
  STATIC_CHECK(std::is_trivially_copyable_v<DrawConstants>);
}

TEST_CASE("A pipeline builds from the compiled mesh shader", "[gfx][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv");

  // No window is involved: a pipeline only needs to know the format of the image
  // it will draw to, not the image itself.
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const Pipeline pipeline{*device,
                          {.code = code,
                           .target_format = vk::Format::eB8G8R8A8Srgb,
                           .frame_layout = *frame_layout,
                           .material_layout = *material_layout}};

  CHECK(pipeline.target_format() == vk::Format::eB8G8R8A8Srgb);
  CHECK(device->validation_message_count() == 0);
}
