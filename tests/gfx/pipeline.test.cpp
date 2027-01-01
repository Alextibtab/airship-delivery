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
  CHECK(look_count == 5);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A pipeline builds from the ground shader", "[gfx][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const Pipeline pipeline{
      *device,
      {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "ground.spv"),
       // Ground has no picture of bumps: its bumps are worked out.
       .reads = Corners::WithoutTangents,
       .target_format = vk::Format::eR16G16B16A16Sfloat,
       .frame_layout = *frame_layout,
       .material_layout = *material_layout}};
  CHECK(pipeline.target_format() == vk::Format::eR16G16B16A16Sfloat);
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

TEST_CASE("What the pass that draws how far things moved is sent is two matrices",
          "[gfx][pipeline]") {
  // The shader declares the same struct and reads these bytes as they are.
  STATIC_CHECK(sizeof(MovedConstants) == std::size_t{2} * 16 * sizeof(float));
  STATIC_CHECK(offsetof(MovedConstants, model_before) == 16 * sizeof(float));
  // Every Vulkan GPU takes at least 128 bytes of push constants, and this is
  // all of them.
  STATIC_CHECK(sizeof(MovedConstants) <= 128);
  STATIC_CHECK(std::is_trivially_copyable_v<MovedConstants>);
  // Said of a thing nothing is known about: it is where it was.
  CHECK(MovedConstants{}.model == MovedConstants{}.model_before);
  // The picture's 16-bit numbers can hold the mark for "was not in view".
  CHECK(from_half_float(0x7BFF) > not_in_view);
}

TEST_CASE("A pipeline that draws how far things moved is sent only its own values",
          "[gfx][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout material_layout = create_material_layout(*device);
  const std::filesystem::path shaders{AIRSHIP_SHADER_DIRECTORY};
  const Pipeline moved{*device,
                       {.code = load_spirv(shaders / "moved.spv"),
                        .reads = Corners::PlacesOnly,
                        .movement = true,
                        .target_format = movement_format,
                        .frame_layout = *frame_layout,
                        .material_layout = *material_layout}};
  CHECK(moved.target_format() == movement_format);
  const Pipeline depths{*device,
                        {.code = load_spirv(shaders / "shadow.spv"),
                         .reads = Corners::PlacesOnly,
                         .depth_only = true,
                         .frame_layout = *frame_layout,
                         .material_layout = *material_layout}};
  // The two kinds of values are different sizes, and a shader handed the
  // wrong one would read a colour as part of a matrix.
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(moved.push(commands, DrawConstants{}),
                      ContainsSubstring("draws how far things moved was sent"));
    CHECK_THROWS_WITH(depths.push(commands, MovedConstants{}),
                      ContainsSubstring("does not draw how far things moved"));
    CHECK_NOTHROW(moved.push(commands, MovedConstants{}));
    CHECK_NOTHROW(depths.push(commands, DrawConstants{}));
  });
  CHECK(device->validation_message_count() == 0);
}
