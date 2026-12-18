#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("The draw constants are a 4 by 4 matrix and three groups of four floats",
          "[gfx][pipeline]") {
  // The shader declares the same struct and reads these bytes as they are.
  STATIC_CHECK(sizeof(DrawConstants) == (16 + 3 * 4) * sizeof(float));
  STATIC_CHECK(offsetof(DrawConstants, colour) == 16 * sizeof(float));
  STATIC_CHECK(offsetof(DrawConstants, material) == 20 * sizeof(float));
  STATIC_CHECK(offsetof(DrawConstants, emissive) == 24 * sizeof(float));
  // Every Vulkan GPU takes at least 128 bytes of push constants.
  STATIC_CHECK(sizeof(DrawConstants) <= 128);
  // Something drawn with no word on what it is made of is not metal and is
  // as rough as can be.
  CHECK(DrawConstants{}.material == glm::vec4{0.0F, 1.0F, 0.0F, 0.0F});
  STATIC_CHECK(std::is_trivially_copyable_v<DrawConstants>);
}

TEST_CASE("A pipeline builds from each of the effects shader's fragment shaders",
          "[gfx][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "effects.spv");
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);

  // One for each Look that is not Lit. The file's one vertex shader serves both.
  for (const char *const entry : {"rings_main", "plasma_main"}) {
    CAPTURE(entry);
    const Pipeline pipeline{*device,
                            {.code = code,
                             .fragment_entry = entry,
                             // These shaders have no use for tangents.
                             .reads = Corners::WithoutTangents,
                             .target_format = vk::Format::eR16G16B16A16Sfloat,
                             .frame_layout = *frame_layout,
                             .material_layout = *material_layout}};
    CHECK(pipeline.target_format() == vk::Format::eR16G16B16A16Sfloat);
  }
  CHECK(look_count == 3);
  CHECK(device->validation_message_count() == 0);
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
