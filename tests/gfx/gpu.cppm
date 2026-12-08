module;

#include <catch2/catch_test_macros.hpp>

// Shared by the tests that need a GPU.
export module airship.tests.gpu;

import std;
import airship.gfx;

export namespace airship::tests {

// Opens a device. On a machine with no Vulkan driver, such as GitHub's Windows
// runners, the test is skipped instead; where AIRSHIP_TESTS_REQUIRE_VULKAN is set
// that is a failure, so the tests cannot be skipped by accident.
std::unique_ptr<gfx::Device> open_device(const gfx::DeviceOptions &options) {
  try {
    return std::make_unique<gfx::Device>(options);
  } catch (const gfx::Unavailable &error) {
#if AIRSHIP_TESTS_REQUIRE_VULKAN
    FAIL(error.what());
#else
    SKIP(error.what());
#endif
  }
  return nullptr;
}

} // namespace airship::tests
