#include <catch2/catch_test_macros.hpp>

import std;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A device opens, describes its GPU and starts without validation messages", "[gfx]") {
  const auto device = open_device({.validation = Validation::Required});
  const DeviceInfo &info = device->info();
  INFO("GPU: " << info.name << ", Vulkan " << info.api_version);

  CHECK_FALSE(info.name.empty());
  CHECK(info.api_version.starts_with("1."));
  CHECK(info.validation_enabled);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A device opened with validation off reports that it is off", "[gfx]") {
  const auto device = open_device({.validation = Validation::Off});

  CHECK_FALSE(device->info().validation_enabled);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A device follows rays where the GPU can, and never when told not to", "[gfx]") {
  const auto device = open_device({.validation = Validation::Required});
  // What the GPU offers, asked of it directly.
  const auto offered = device->physical_device().enumerateDeviceExtensionProperties();
  const auto offers = [&](std::string_view name) {
    return std::ranges::any_of(offered, [&](const auto &extension) {
      return std::string_view{extension.extensionName.data()} == name;
    });
  };
  const bool can = offers("VK_KHR_ray_query") && offers("VK_KHR_acceleration_structure") &&
                   offers("VK_KHR_deferred_host_operations");
  // A GPU that offers the extensions has their features too, on every
  // driver there is. One without them does not follow rays.
  CAPTURE(device->info().name);
  CHECK(device->traces_rays() == can);
  CHECK(device->info().traces_rays == device->traces_rays());
  CHECK(device->validation_message_count() == 0);

  const auto without = open_device({.validation = Validation::Required, .trace_rays = false});
  CHECK_FALSE(without->traces_rays());
  CHECK(without->validation_message_count() == 0);
}

TEST_CASE("Two devices can be open at once, and again after closing", "[gfx]") {
  {
    const auto first = open_device({.validation = Validation::IfAvailable});
    const auto second = open_device({.validation = Validation::IfAvailable});
    CHECK(first->info().name == second->info().name);
  }
  const auto third = open_device({.validation = Validation::IfAvailable});
  CHECK(third->validation_message_count() == 0);
}

TEST_CASE("A window system that asks for an unknown Vulkan extension is an error", "[gfx]") {
  const DeviceOptions options{.surface = SurfaceSource{
                                  .instance_extensions = {"VK_AIRSHIP_no_such_extension"},
                                  .create = [](void *) -> void * { return nullptr; },
                              }};
  // Open a plain device first, so that a machine with no Vulkan skips this test.
  const auto plain = open_device({});

  CHECK_THROWS_AS(Device{options}, Error);
}

TEST_CASE("A window that provides no surface is an error", "[gfx]") {
  bool asked = false;
  const DeviceOptions options{.surface = SurfaceSource{
                                  .instance_extensions = {},
                                  .create = [&asked](void *instance) -> void * {
                                    asked = instance != nullptr;
                                    return nullptr;
                                  },
                              }};
  const auto plain = open_device({});

  CHECK_THROWS_AS(Device{options}, Error);
  CHECK(asked);
}
