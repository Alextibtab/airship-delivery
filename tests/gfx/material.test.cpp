#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A material is made from its pictures, a sampler and the layout", "[gfx][material]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::array pixel{std::byte{255}, std::byte{128}, std::byte{0}, std::byte{255}};
  const Texture texture{*device, pixel, {.extent = {.width = 1, .height = 1}}};
  const Texture numbers{
      *device, pixel, {.extent = {.width = 1, .height = 1}, .colour_space = ColourSpace::Linear}};
  const vk::raii::Sampler sampler = create_sampler(*device);
  const vk::raii::DescriptorSetLayout layout = create_material_layout(*device);

  {
    // Two from one layout and one sampler, as the renderer does.
    const MaterialPictures pictures{
        .base_colour = texture, .metal_rough = numbers, .normal = numbers};
    const Material first{*device, *layout, pictures, *sampler};
    const Material second{*device, *layout, pictures, *sampler};
  }

  CHECK(*sampler != nullptr);
  CHECK(*layout != nullptr);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A pipeline built for the material layout accepts the compiled shader",
          "[gfx][material]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv");
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const vk::raii::DescriptorSetLayout layout = create_material_layout(*device);

  // The validation layers compare what the shader reads (a uniform buffer at
  // binding 0 of set 0, textures at bindings 0 to 2 of set 1, a third
  // vertex input) with what the pipeline provides.
  const Pipeline pipeline{*device,
                          {.code = code,
                           .target_format = vk::Format::eB8G8R8A8Srgb,
                           .frame_layout = *frame_layout,
                           .material_layout = *layout}};

  CHECK(pipeline.layout() != nullptr);
  CHECK(device->validation_message_count() == 0);
}
