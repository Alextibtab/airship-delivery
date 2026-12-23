#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

TEST_CASE("A compute pass needs to be told what it reads and writes", "[gfx][gpu][compute]") {
  const auto device = open_device({.validation = Validation::Required});
  // Refused before the shader's code is looked at, so none is given.
  CHECK_THROWS_WITH((ComputePass{*device, {}}), ContainsSubstring("what it reads and writes"));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A compute pass says what is wrong with how it is run", "[gfx][gpu][compute]") {
  const auto device = open_device({.validation = Validation::Required});
  // The pass that works out the air in front of the scene, built here with
  // a layout like its own: two tables, its values and the picture it fills.
  const std::vector<std::uint32_t> code =
      load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "air-in-front.spv");
  const auto binding = [](std::uint32_t number, vk::DescriptorType type) {
    return vk::DescriptorSetLayoutBinding{.binding = number,
                                          .descriptorType = type,
                                          .descriptorCount = 1,
                                          .stageFlags = vk::ShaderStageFlagBits::eCompute};
  };
  const std::array bindings{
      binding(0, vk::DescriptorType::eCombinedImageSampler),
      binding(1, vk::DescriptorType::eCombinedImageSampler),
      binding(2, vk::DescriptorType::eUniformBuffer),
      binding(3, vk::DescriptorType::eStorageImage),
  };
  const vk::raii::DescriptorSetLayout layout{
      device->handle(), vk::DescriptorSetLayoutCreateInfo{
                            .bindingCount = static_cast<std::uint32_t>(bindings.size()),
                            .pBindings = bindings.data(),
                        }};
  const ComputePass pass{*device, {.code = code, .layout = *layout}};
  // Each is refused before anything is recorded, so no set is needed.
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(pass.run(commands, vk::DescriptorSet{}, {4, 0, 1}),
                      ContainsSubstring("4 by 0 by 1 groups"));
    const std::array<std::byte, 8> settings{};
    CHECK_THROWS_WITH(pass.run(commands, vk::DescriptorSet{}, {4, 4, 1}, settings),
                      ContainsSubstring("built for 0 bytes of settings was given 8"));
  });
  CHECK(device->validation_message_count() == 0);
}
