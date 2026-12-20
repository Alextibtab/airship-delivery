#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import airship.gfx;

using namespace airship::gfx;
using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

// The Earth's, as Hillaire gives it: the defaults.
const Atmosphere earth{};

double wide(float number) {
  return static_cast<double>(number);
}

// The air's thickness straight up through a layer whose density is
// e^(-height / scale) from the ground to the top: the integral of that from 0
// to the top's height, scale (1 - e^(-top / scale)).
double through_layer(double scale, double top) {
  return scale * (1.0 - std::exp(-top / scale));
}

} // namespace

TEST_CASE("Straight up from the ground, the light left is the sum over the three layers",
          "[gfx][atmosphere]") {
  const double top = wide(earth.top_radius) - wide(earth.ground_radius);
  // Each layer's coefficient times its thickness straight up. The ozone's
  // tent rises from nothing to 1 and falls back over twice its half width:
  // a triangle whose area is the half width.
  const glm::dvec3 depth =
      glm::dvec3{earth.rayleigh_scattering} * through_layer(wide(earth.rayleigh_height), top) +
      (wide(earth.mie_scattering) + wide(earth.mie_absorption)) *
          through_layer(wide(earth.mie_height), top) +
      glm::dvec3{earth.ozone_absorption} * wide(earth.ozone_half_width);
  const glm::vec3 expected{glm::exp(-depth)};

  const glm::vec3 worked_out = transmittance_to_top(earth, 0.0F, 1.0F);
  for (int part = 0; part < 3; ++part) {
    CHECK_THAT(worked_out[part], WithinRel(expected[part], 1e-5F));
  }
  // The same worked out by hand: red's depth is 5.802e-3 * 8 + 4.44e-3 * 1.2
  // + 0.650e-3 * 15 = 0.0615, so e^-0.0615, 94%, gets through; blue's is
  // 33.1e-3 * 8 + 4.44e-3 * 1.2 + 0.085e-3 * 15 = 0.2714, so 76%.
  CHECK_THAT(worked_out.r, WithinAbs(0.940, 0.001));
  CHECK_THAT(worked_out.b, WithinAbs(0.762, 0.001));
}

TEST_CASE("A level ray from the ground goes as far as the horizon of the top of the air",
          "[gfx][atmosphere]") {
  // Air that does not thin out with height, and only one layer of it: the
  // light left is e^(-coefficient * length), and the length of a level ray
  // from the ground to the top's sphere is sqrt(top^2 - ground^2).
  Atmosphere even{};
  even.rayleigh_scattering = glm::vec3{1e-4F};
  even.rayleigh_height = 1e9F;
  even.mie_scattering = 0.0F;
  even.mie_absorption = 0.0F;
  even.ozone_absorption = glm::vec3{0.0F};
  const double length = std::sqrt(wide(even.top_radius) * wide(even.top_radius) -
                                  wide(even.ground_radius) * wide(even.ground_radius));
  const auto expected = static_cast<float>(std::exp(-1e-4 * length));
  CHECK_THAT(transmittance_to_top(even, 0.0F, 0.0F).g, WithinRel(expected, 1e-5F));
}

TEST_CASE("A layer far thinner than the Earth's is still added up accurately",
          "[gfx][atmosphere]") {
  // Haze 10 m thick and nothing else: straight up, its thickness is
  // 0.01 (1 - e^(-100 / 0.01)), all but exactly 0.01 km, and the light left
  // e^(-10 * 0.01) = e^-0.1. 2000 even steps of 50 m would miss most of it.
  Atmosphere thin{};
  thin.rayleigh_scattering = glm::vec3{0.0F};
  thin.ozone_absorption = glm::vec3{0.0F};
  thin.mie_absorption = 0.0F;
  thin.mie_scattering = 10.0F;
  thin.mie_height = 0.01F;
  CHECK_THAT(transmittance_to_top(thin, 0.0F, 1.0F).g,
             WithinRel(static_cast<float>(std::exp(-0.1)), 1e-4F));
}

TEST_CASE("There is no air above the top", "[gfx][atmosphere]") {
  // A shell of air 1 km thick: 2 km up is above it.
  Atmosphere shell{};
  shell.top_radius = shell.ground_radius + 1.0F;
  CHECK(extinction(shell, 2.0F) == glm::vec3{0.0F});
  CHECK(extinction(shell, 0.5F).r > 0.0F);
}

TEST_CASE("At the top of the air nothing is in the way up, and the ground lets nothing through",
          "[gfx][atmosphere]") {
  const float top = earth.top_radius - earth.ground_radius;
  CHECK(transmittance_to_top(earth, top, 1.0F) == glm::vec3{1.0F});
  // Above the top is taken as the top.
  CHECK(transmittance_to_top(earth, top + 50.0F, 0.5F) == glm::vec3{1.0F});
  CHECK(transmittance_to_top(earth, 0.0F, -0.1F) == glm::vec3{0.0F});
  CHECK(transmittance_to_top(earth, 10.0F, -1.0F) == glm::vec3{0.0F});
  // The ray from the top that grazes the ground, which is the edge of the
  // transmittance table, gets light through, a direction a little steeper
  // none. The grazing ray points down by sqrt(top^2 - ground^2) / top.
  const auto grazing =
      static_cast<float>(-std::sqrt(wide(earth.top_radius) * wide(earth.top_radius) -
                                    wide(earth.ground_radius) * wide(earth.ground_radius)) /
                         wide(earth.top_radius));
  CHECK(transmittance_to_top(earth, top, grazing).r > 0.0F);
  CHECK(transmittance_to_top(earth, top, grazing - 0.001F) == glm::vec3{0.0F});
}

TEST_CASE("Towards the horizon, red light gets through the air better than green and blue",
          "[gfx][atmosphere]") {
  const glm::vec3 level = transmittance_to_top(earth, 0.0F, 0.0F);
  const glm::vec3 up = transmittance_to_top(earth, 0.0F, 1.0F);
  CHECK(level.r > level.g);
  CHECK(level.g > level.b);
  CHECK(level.r < up.r);
  CHECK(level.b < up.b);
  // The sun on the horizon is red: far less than a tenth of its blue is left.
  CHECK(level.b < 0.1F * level.r);
}

TEST_CASE("The air is thickest at the ground, and the ozone at its centre", "[gfx][atmosphere]") {
  // At the ground the haze and the air are at their full amount and there
  // is no ozone, which starts 10 km up.
  const glm::vec3 ground = extinction(earth, 0.0F);
  CHECK_THAT(
      ground.r,
      WithinRel(earth.rayleigh_scattering.r + earth.mie_scattering + earth.mie_absorption, 1e-6F));
  // At the ozone's centre all of it, and the others thinned by e^(-25 / 8)
  // and e^(-25 / 1.2).
  const glm::vec3 middle = extinction(earth, earth.ozone_centre);
  const auto expected = static_cast<float>(
      wide(earth.rayleigh_scattering.b) * std::exp(-25.0 / 8.0) +
      (wide(earth.mie_scattering) + wide(earth.mie_absorption)) * std::exp(-25.0 / 1.2) +
      wide(earth.ozone_absorption.b));
  CHECK_THAT(middle.b, WithinRel(expected, 1e-5F));
}

TEST_CASE("The transmittance table's corners are the ground and the top, up and level",
          "[gfx][atmosphere]") {
  const float top = earth.top_radius - earth.ground_radius;
  // The top's horizon: the ray from the top that grazes the ground points
  // down by sqrt(top^2 - ground^2) / top.
  const auto grazing =
      static_cast<float>(-std::sqrt(wide(earth.top_radius) * wide(earth.top_radius) -
                                    wide(earth.ground_radius) * wide(earth.ground_radius)) /
                         wide(earth.top_radius));
  const std::array corners{
      std::pair{glm::vec2{0.0F, 0.0F}, TablePlace{.height = 0.0F, .cos_zenith = 1.0F}},
      std::pair{glm::vec2{1.0F, 0.0F}, TablePlace{.height = 0.0F, .cos_zenith = 0.0F}},
      std::pair{glm::vec2{0.0F, 1.0F}, TablePlace{.height = top, .cos_zenith = 1.0F}},
      std::pair{glm::vec2{1.0F, 1.0F}, TablePlace{.height = top, .cos_zenith = grazing}},
  };
  for (const auto &[spot, expected] : corners) {
    const TablePlace place = transmittance_table_place(earth, spot);
    CAPTURE(spot.x, spot.y);
    CHECK_THAT(place.height, WithinAbs(wide(expected.height), 1e-3));
    CHECK_THAT(place.cos_zenith, WithinAbs(wide(expected.cos_zenith), 1e-5));
  }
}

TEST_CASE("A spot in the transmittance table and its place go there and back",
          "[gfx][atmosphere]") {
  for (int down = 0; down <= 8; ++down) {
    for (int across = 0; across <= 8; ++across) {
      const glm::vec2 spot{static_cast<float>(across) / 8.0F, static_cast<float>(down) / 8.0F};
      const TablePlace place = transmittance_table_place(earth, spot);
      const glm::vec2 back = transmittance_table_spot(earth, place.height, place.cos_zenith);
      CAPTURE(spot.x, spot.y);
      CHECK_THAT(back.x, WithinAbs(wide(spot.x), 1e-4));
      CHECK_THAT(back.y, WithinAbs(wide(spot.y), 1e-4));
    }
  }
  // A direction into the ground is put at the edge, as the grazing ray.
  CHECK_THAT(transmittance_table_spot(earth, 5.0F, -1.0F).x, WithinAbs(1.0, 1e-6));
}

TEST_CASE("An atmosphere that cannot be worked out is refused", "[gfx][atmosphere]") {
  CHECK_NOTHROW(check(earth));
  Atmosphere upside_down{};
  upside_down.top_radius = upside_down.ground_radius;
  CHECK_THROWS_WITH(check(upside_down), ContainsSubstring("top above"));
  Atmosphere glowing{};
  glowing.mie_absorption = -1.0F;
  CHECK_THROWS_WITH(check(glowing), ContainsSubstring("below 0"));
  Atmosphere flat{};
  flat.rayleigh_height = 0.0F;
  CHECK_THROWS_WITH(check(flat), ContainsSubstring("at least 10 m"));
  Atmosphere film{};
  film.ozone_half_width = 0.005F;
  CHECK_THROWS_WITH(check(film), ContainsSubstring("at least 10 m"));
  Atmosphere broken{};
  broken.ozone_absorption.g = std::numeric_limits<float>::quiet_NaN();
  CHECK_THROWS_WITH(check(broken), ContainsSubstring("ordinary number"));
}
