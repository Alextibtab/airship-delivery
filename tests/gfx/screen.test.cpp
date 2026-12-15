#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A full-screen pass builds from the compiled display shader", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "display.spv");

  // No window is involved: the pass only needs to know the format of the image
  // it will draw to. The validation layers compare what the shader reads (one
  // picture with a sampler, at binding 0 of set 0) with the layout.
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device);
  const ScreenPass pass{
      *device,
      {.code = code, .target_format = vk::Format::eB8G8R8A8Srgb, .source_layout = *layout}};

  CHECK(pass.target_format() == vk::Format::eB8G8R8A8Srgb);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A picture that can be drawn to can be a full-screen pass's source", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device);
  const vk::raii::Sampler sampler = create_screen_sampler(*device);
  // As the renderer makes the scene's image: drawn to, then read by a shader.
  const Image picture{
      *device,
      {.extent = {.width = 64, .height = 32},
       .format = vk::Format::eR8G8B8A8Srgb,
       .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled}};

  const ScreenSource source{*device, *layout, picture.view(), *sampler};

  CHECK(source.set() != vk::DescriptorSet{});
  CHECK(device->validation_message_count() == 0);
}
