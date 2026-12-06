#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A pipeline builds from the compiled triangle shader", "[gfx][pipeline]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "triangle.spv");

  // No window is involved: a pipeline only needs to know the format of the image
  // it will draw to, not the image itself.
  const Pipeline pipeline{*device, {.code = code, .target_format = vk::Format::eB8G8R8A8Srgb}};

  CHECK(pipeline.target_format() == vk::Format::eB8G8R8A8Srgb);
  CHECK(device->validation_message_count() == 0);
}
