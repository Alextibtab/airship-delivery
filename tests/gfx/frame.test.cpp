#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("The frame constants are one 4 by 4 matrix of floats", "[gfx][frame]") {
  // The shader declares the same struct and reads these bytes as they are.
  STATIC_CHECK(sizeof(FrameConstants) == 16 * sizeof(float));
  STATIC_CHECK(std::is_trivially_copyable_v<FrameConstants>);
}

TEST_CASE("The frame's values live in one small buffer", "[gfx][frame]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout layout = create_frame_layout(*device);
  const auto before = memory_usage(*device).allocations;

  {
    FrameUniforms frame{*device, *layout};
    CHECK(memory_usage(*device).allocations == before + 1);

    // Written every frame, with nothing made or freed.
    frame.write({.view_projection = glm::mat4{2.0F}});
    frame.write({.view_projection = glm::mat4{3.0F}});
    CHECK(memory_usage(*device).allocations == before + 1);
  }

  CHECK(memory_usage(*device).allocations == before);
  CHECK(device->validation_message_count() == 0);
}
