#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

import std;
import glm;
import airship.assets;
import airship.core;
import airship.demo;

using namespace airship;

namespace {

// One pixel of a picture as four numbers from 0 to 1, counting round the
// picture's edges.
glm::vec4 pixel(const assets::Image &image, int x, int y) {
  const int width = image.size.width;
  const int height = image.size.height;
  const auto first = 4 * (static_cast<std::size_t>(((y % height) + height) % height) *
                              static_cast<std::size_t>(width) +
                          static_cast<std::size_t>(((x % width) + width) % width));
  const auto number = [&](std::size_t channel) {
    return static_cast<float>(std::to_integer<int>(image.pixels.at(first + channel))) / 255.0F;
  };
  return {number(0), number(1), number(2), number(3)};
}

// The way a pixel of a picture of bumps says the surface faces: to the
// picture's right, up it, and straight out.
glm::vec3 facing(const assets::Image &bumps, int x, int y) {
  return glm::vec3{pixel(bumps, x, y)} * 2.0F - 1.0F;
}

// The brightness a picture file's number stands for (sRGB), from the
// standard and not from the code under test.
float light_of(float stored) {
  return stored <= 0.04045F ? stored / 12.92F : std::pow((stored + 0.055F) / 1.055F, 2.4F);
}

// How much a picture changes from one column to the next, on average down
// the column: between column `x` and the one to its right, counting round.
float step_across(const assets::Image &image, int x) {
  float total = 0.0F;
  for (int y = 0; y < image.size.height; ++y) {
    const glm::vec4 change = glm::abs(pixel(image, x + 1, y) - pixel(image, x, y));
    total += change.r + change.g + change.b;
  }
  return total / static_cast<float>(image.size.height);
}

// The same from one row to the next.
float step_down(const assets::Image &image, int y) {
  float total = 0.0F;
  for (int x = 0; x < image.size.width; ++x) {
    const glm::vec4 change = glm::abs(pixel(image, x, y + 1) - pixel(image, x, y));
    total += change.r + change.g + change.b;
  }
  return total / static_cast<float>(image.size.width);
}

const demo::Surface &named(std::span<const demo::Surface> surfaces, std::string_view name) {
  const auto found = std::ranges::find(surfaces, name, &demo::Surface::name);
  REQUIRE(found != surfaces.end());
  return *found;
}

// The least and the most of one channel anywhere in a picture.
std::pair<float, float> range_of(const assets::Image &image, int channel) {
  float least = 1.0F;
  float most = 0.0F;
  for (int y = 0; y < image.size.height; ++y) {
    for (int x = 0; x < image.size.width; ++x) {
      const float value = pixel(image, x, y)[channel];
      least = std::min(least, value);
      most = std::max(most, value);
    }
  }
  return {least, most};
}

} // namespace

TEST_CASE("Each made-up surface is three square pictures of one size", "[demo][surfaces]") {
  SECTION("of the size that is asked for") {
    for (const int size : {2, 64}) {
      CAPTURE(size);
      const auto surfaces = demo::make_surfaces(size);
      std::set<std::string_view> names;
      for (const demo::Surface &surface : surfaces) {
        CAPTURE(surface.name);
        CHECK_FALSE(surface.name.empty());
        names.insert(surface.name);
        for (const assets::Image *picture : {&surface.colours, &surface.numbers, &surface.bumps}) {
          CHECK(picture->size == core::Extent{.width = size, .height = size});
          const auto pixels = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
          REQUIRE(picture->pixels.size() == 4 * pixels);
          // Nothing shows through any of them.
          for (std::size_t i = 3; i < picture->pixels.size(); i += 4) {
            REQUIRE(picture->pixels[i] == std::byte{255});
          }
        }
      }
      CHECK(names.size() == demo::surface_count);
    }
  }
  SECTION("which is one a texture can be made at, unless another is asked for") {
    const auto surfaces = demo::make_surfaces();
    CHECK(surfaces[0].colours.size.width == demo::surface_picture_size);
    CHECK(std::has_single_bit(static_cast<unsigned>(demo::surface_picture_size)));
  }
  SECTION("and a picture too small to have slopes is refused") {
    CHECK_THROWS_AS(demo::make_surfaces(1), assets::Error);
    CHECK_THROWS_AS(demo::make_surfaces(0), assets::Error);
    CHECK_THROWS_AS(demo::make_surfaces(-4), assets::Error);
  }
}

TEST_CASE("The made-up surfaces are the same every time they are made", "[demo][surfaces]") {
  const auto once = demo::make_surfaces(64);
  const auto again = demo::make_surfaces(64);
  for (std::size_t i = 0; i < once.size(); ++i) {
    CAPTURE(once[i].name);
    CHECK(once[i].colours.pixels == again[i].colours.pixels);
    CHECK(once[i].numbers.pixels == again[i].numbers.pixels);
    CHECK(once[i].bumps.pixels == again[i].bumps.pixels);
    CHECK(once[i].colour == again[i].colour);
  }
  // And no two of them are one surface under two names.
  for (std::size_t i = 0; i < once.size(); ++i) {
    for (std::size_t other = 0; other < i; ++other) {
      CHECK(once[i].colours.pixels != once[other].colours.pixels);
      CHECK(once[i].bumps.pixels != once[other].bumps.pixels);
    }
  }
}

TEST_CASE("A made-up surface's bumps are directions that face outwards", "[demo][surfaces]") {
  for (const demo::Surface &surface : demo::make_surfaces()) {
    CAPTURE(surface.name);
    float steepest = 0.0F;
    for (int y = 0; y < surface.bumps.size.height; ++y) {
      for (int x = 0; x < surface.bumps.size.width; ++x) {
        const glm::vec3 faces = facing(surface.bumps, x, y);
        // One unit long, as near as a byte for each number can say.
        REQUIRE(std::abs(glm::length(faces) - 1.0F) < 0.02F);
        // Leaning, never turned away.
        REQUIRE(faces.z > 0.2F);
        steepest = std::max(steepest, glm::length(glm::vec2{faces}));
      }
    }
    // There is something to see: somewhere it leans a good way over.
    CHECK(steepest > 0.3F);
  }
}

TEST_CASE("Round a made-up surface, its bumps climb as far as they fall", "[demo][surfaces]") {
  // The bumps are the slopes of a surface that joins up with itself, so
  // along any row of the picture, round to where it started, the climbs and
  // the falls come to nothing; and down any column. Slopes worked out
  // without counting round the edges, or from heights that do not join up,
  // do not. Small pictures show it best: the fewer the pixels, the more of
  // them are at an edge.
  const int size = GENERATE(16, 64, 256);
  CAPTURE(size);
  for (const demo::Surface &surface : demo::make_surfaces(size)) {
    CAPTURE(surface.name);
    for (int i = 0; i < size; ++i) {
      float along_row = 0.0F;
      float down_column = 0.0F;
      // What rounding each number to a byte can have added to a sum: half a
      // step, a 255th, in the lean and the same in how far it faces out,
      // which the lean is divided by. A tenth more for what that leaves out.
      float row_allowance = 0.0F;
      float column_allowance = 0.0F;
      const auto allowance = [](float slope, float out) {
        return 1.1F * (1.0F + std::abs(slope)) / (255.0F * out);
      };
      for (int j = 0; j < size; ++j) {
        const glm::vec3 in_row = facing(surface.bumps, j, i);
        along_row += in_row.x / in_row.z;
        row_allowance += allowance(in_row.x / in_row.z, in_row.z);
        const glm::vec3 in_column = facing(surface.bumps, i, j);
        down_column += in_column.y / in_column.z;
        column_allowance += allowance(in_column.y / in_column.z, in_column.z);
      }
      CAPTURE(i);
      CHECK(std::abs(along_row) <= row_allowance);
      CHECK(std::abs(down_column) <= column_allowance);
    }
  }
}

TEST_CASE("A made-up surface's pictures join up with themselves at their edges",
          "[demo][surfaces]") {
  for (const demo::Surface &surface : demo::make_surfaces()) {
    for (const auto &[which, picture] :
         {std::pair{"colours", &surface.colours}, std::pair{"numbers", &surface.numbers},
          std::pair{"bumps", &surface.bumps}}) {
      CAPTURE(surface.name, which);
      // From the last column round to the first is about as rough a step
      // as the roughest between two columns inside the picture, and likewise
      // from the last row to the first. Not "no rougher": some column must
      // be the roughest, and now and then it is that one. Half as rough
      // again is the allowance. Where a picture did not join up, the step
      // would be from one place to another nothing like it, many times
      // rougher than any step inside.
      const int last = picture->size.width - 1;
      float roughest_across = 0.0F;
      float roughest_down = 0.0F;
      for (int i = 0; i < last; ++i) {
        roughest_across = std::max(roughest_across, step_across(*picture, i));
        roughest_down = std::max(roughest_down, step_down(*picture, i));
      }
      CHECK(step_across(*picture, last) <= 1.5F * roughest_across);
      CHECK(step_down(*picture, last) <= 1.5F * roughest_down);
    }
  }
}

TEST_CASE("A made-up surface without its pictures is the average of them", "[demo][surfaces]") {
  for (const demo::Surface &surface : demo::make_surfaces()) {
    CAPTURE(surface.name);
    // Added up as doubles: a float's seven digits are too few for a sum
    // over this many pixels.
    glm::dvec3 colour{0.0};
    double metallic = 0.0;
    double roughness = 0.0;
    const int size = surface.colours.size.width;
    for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) {
        const glm::vec4 stored = pixel(surface.colours, x, y);
        colour += glm::dvec3{light_of(stored.r), light_of(stored.g), light_of(stored.b)};
        // Green is how rough and blue how metallic, as glTF packs them.
        const glm::vec4 numbers = pixel(surface.numbers, x, y);
        roughness += static_cast<double>(numbers.g);
        metallic += static_cast<double>(numbers.b);
      }
    }
    const auto count = static_cast<double>(size) * static_cast<double>(size);
    // To within what rounding each to a byte loses. That does not average
    // away where a surface is one colour over most of its picture, as the
    // plates are: every such pixel is rounded the same way.
    CHECK(glm::distance(colour / count, glm::dvec3{surface.colour}) < 0.005);
    CHECK(std::abs(metallic / count - static_cast<double>(surface.metallic)) < 0.005);
    CHECK(std::abs(roughness / count - static_cast<double>(surface.roughness)) < 0.005);
  }
}

TEST_CASE("The made-up surfaces are different kinds of stuff", "[demo][surfaces]") {
  const auto surfaces = demo::make_surfaces();

  SECTION("each is rougher in some places than in others") {
    for (const demo::Surface &surface : surfaces) {
      CAPTURE(surface.name);
      const auto [least, most] = range_of(surface.numbers, 1);
      CHECK(most - least > 0.2F);
      // And never so smooth that the sun's highlight is one bright pixel.
      CHECK(least > 0.1F);
    }
  }
  SECTION("the plates and the copper are metal all over") {
    for (const std::string_view name : {"Riveted plates", "Hammered copper"}) {
      CAPTURE(name);
      CHECK(range_of(named(surfaces, name).numbers, 2) == std::pair{1.0F, 1.0F});
      CHECK(named(surfaces, name).metallic == 1.0F);
    }
    // Copper is redder than it is blue, and iron is near enough grey.
    const glm::vec3 copper = named(surfaces, "Hammered copper").colour;
    CHECK(copper.r > 1.5F * copper.b);
    const glm::vec3 iron = named(surfaces, "Riveted plates").colour;
    CHECK(std::abs(iron.r - iron.b) < 0.05F);
  }
  SECTION("the planks are not metal anywhere") {
    CHECK(range_of(named(surfaces, "Planks").numbers, 2) == std::pair{0.0F, 0.0F});
  }
  SECTION("the chipped paint is metal where the paint has gone and not where it has not") {
    const demo::Surface &paint = named(surfaces, "Chipped paint");
    CHECK(range_of(paint.numbers, 2) == std::pair{0.0F, 1.0F});
    // A fair share of each.
    CHECK(paint.metallic > 0.2F);
    CHECK(paint.metallic < 0.8F);
    int bare = 0;
    int bare_and_grey = 0;
    int painted = 0;
    int painted_and_blue = 0;
    for (int y = 0; y < paint.colours.size.height; ++y) {
      for (int x = 0; x < paint.colours.size.width; ++x) {
        const glm::vec4 colour = pixel(paint.colours, x, y);
        const float metallic = pixel(paint.numbers, x, y).b;
        if (metallic == 1.0F) {
          ++bare;
          bare_and_grey += std::abs(colour.r - colour.b) < 0.05F ? 1 : 0;
        } else if (metallic == 0.0F) {
          ++painted;
          painted_and_blue += colour.b > 1.3F * colour.r ? 1 : 0;
        }
      }
    }
    // The colour and the numbers are of one surface: grey where it is
    // metal, blue where it is not.
    CHECK(bare > 0);
    CHECK(bare_and_grey == bare);
    CHECK(painted > 0);
    CHECK(painted_and_blue == painted);
  }
}

TEST_CASE("A rivet stands out of its plate, in the picture of bumps", "[demo][surfaces]") {
  // Which way is which in a picture of bumps is a convention (glTF's), and a
  // dome is the shape that shows all of it: its left side faces left and its
  // top side faces up the picture. A picture made with either sign the
  // other way round would show a dent, or a dome lit from the wrong side.
  const auto surfaces = demo::make_surfaces();
  const assets::Image &bumps = named(surfaces, "Riveted plates").bumps;
  // The plates are half the picture across, and the first rivet is a tenth
  // of a plate in from the picture's top left corner, and nine pixels wide.
  const int middle = demo::surface_picture_size / 20;
  REQUIRE(middle == 12);
  constexpr int out = 3;
  CHECK(facing(bumps, middle - out, middle).x < -0.2F);
  CHECK(facing(bumps, middle + out, middle).x > 0.2F);
  // Up the picture is towards its first row.
  CHECK(facing(bumps, middle, middle - out).y > 0.2F);
  CHECK(facing(bumps, middle, middle + out).y < -0.2F);
  // Its crown faces straight out, near enough, and so does the plate well
  // away from rivets and grooves.
  CHECK(facing(bumps, middle, middle).z > 0.9F);
  CHECK(facing(bumps, demo::surface_picture_size / 4, demo::surface_picture_size / 4).z > 0.98F);
}
