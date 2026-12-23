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
