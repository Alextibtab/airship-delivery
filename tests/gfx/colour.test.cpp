#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import airship.gfx;

using airship::gfx::Colour;
using Catch::Approx;

TEST_CASE("sRGB black and white are linear zero and one", "[gfx]") {
  const Colour black = Colour::from_srgb(0, 0, 0);
  const Colour white = Colour::from_srgb(255, 255, 255);

  CHECK(black.red == 0.0F);
  CHECK(white.red == Approx(1.0F));
  CHECK(white.alpha == 1.0F);
}

TEST_CASE("sRGB mid grey is much darker than half in linear light", "[gfx]") {
  // Reference values from the sRGB standard's decoding formula.
  CHECK(Colour::from_srgb(128, 0, 0).red == Approx(0.21586F).margin(1e-4));
  CHECK(Colour::from_srgb(10, 0, 0).red == Approx(0.0030353F).margin(1e-6));
}

TEST_CASE("Each sRGB channel is converted on its own, and brighter stays brighter", "[gfx]") {
  const Colour colour = Colour::from_srgb(64, 128, 192);

  CHECK(colour.red < colour.green);
  CHECK(colour.green < colour.blue);
  CHECK(colour.green == Colour::from_srgb(0, 128, 0).green);
}
