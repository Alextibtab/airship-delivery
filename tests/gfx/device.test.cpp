#include <catch2/catch_test_macros.hpp>

import std;
import airship.gfx;

using namespace airship::gfx;

namespace {

// Opens a device. On a machine with no Vulkan driver, such as GitHub's Windows
// runners, the test is skipped instead; where AIRSHIP_TESTS_REQUIRE_VULKAN is set
// that is a failure, so the tests cannot be skipped by accident.
std::unique_ptr<Device> open_device(Validation validation) {
  try {
    return std::make_unique<Device>(DeviceOptions{.validation = validation});
  } catch (const Unavailable &error) {
#if AIRSHIP_TESTS_REQUIRE_VULKAN
    FAIL(error.what());
#else
    SKIP(error.what());
#endif
  }
  return nullptr;
}

} // namespace

TEST_CASE("A device opens, describes its GPU and starts without validation messages", "[gfx]") {
  const auto device = open_device(Validation::Required);
  const DeviceInfo &info = device->info();
  INFO("GPU: " << info.name << ", Vulkan " << info.api_version);

  CHECK_FALSE(info.name.empty());
  CHECK(info.api_version.starts_with("1."));
  CHECK(info.validation_enabled);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A device opened with validation off reports that it is off", "[gfx]") {
  const auto device = open_device(Validation::Off);

  CHECK_FALSE(device->info().validation_enabled);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Two devices can be open at once, and again after closing", "[gfx]") {
  {
    const auto first = open_device(Validation::IfAvailable);
    const auto second = open_device(Validation::IfAvailable);
    CHECK(first->info().name == second->info().name);
  }
  const auto third = open_device(Validation::IfAvailable);
  CHECK(third->validation_message_count() == 0);
}
