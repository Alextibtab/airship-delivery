#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("One-off commands have finished when run_commands returns", "[gfx][commands]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::array<std::byte, 4> data{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
  Buffer source{*device, data.size(), vk::BufferUsageFlagBits::eTransferSrc};
  const Buffer target{*device, data.size(), vk::BufferUsageFlagBits::eTransferDst};
  source.write(data);

  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    commands.copyBuffer(source.handle(), target.handle(), vk::BufferCopy{.size = data.size()});
  });

  CHECK(std::ranges::equal(target.bytes(), data));
  CHECK(device->validation_message_count() == 0);
}
