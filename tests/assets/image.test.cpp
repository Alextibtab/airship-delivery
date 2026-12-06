#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import airship.assets;
import airship.core;

using namespace airship::assets;
using airship::core::Extent;
using Catch::Matchers::ContainsSubstring;

namespace {

const std::filesystem::path checker =
    std::filesystem::path{AIRSHIP_ASSET_DIRECTORY} / "textures/uv-checker.png";

std::vector<std::byte> read(const std::filesystem::path &path) {
  std::ifstream file{path, std::ios::binary};
  REQUIRE(file);
  std::vector<std::byte> bytes;
  for (char c{}; file.get(c);) {
    bytes.push_back(static_cast<std::byte>(c));
  }
  return bytes;
}

} // namespace

// The expected colours are the ones tools/make-test-texture.py writes.
TEST_CASE("The test texture loads with its corners the right way round", "[assets][image]") {
  const Image image = load_image(checker);

  REQUIRE(image.size == Extent{.width = 256, .height = 256});
  REQUIRE(image.pixels.size() == 256U * 256U * 4U);

  CHECK(image.pixel(0, 0) == Image::Pixel{230, 60, 60, 255});      // top left: red
  CHECK(image.pixel(255, 0) == Image::Pixel{60, 200, 80, 255});    // top right: green
  CHECK(image.pixel(0, 255) == Image::Pixel{60, 90, 230, 255});    // bottom left: blue
  CHECK(image.pixel(255, 255) == Image::Pixel{240, 210, 60, 255}); // bottom right: yellow
  // The first row of cells after the red corner: dark, then light.
  CHECK(image.pixel(32, 0) == Image::Pixel{90, 90, 90, 255});
  CHECK(image.pixel(64, 0) == Image::Pixel{200, 200, 200, 255});
  // And the first column below it, which tells rows from columns.
  CHECK(image.pixel(0, 32) == Image::Pixel{90, 90, 90, 255});
  CHECK(image.pixel(31, 31) == Image::Pixel{230, 60, 60, 255});
}

TEST_CASE("A file with no alpha comes out fully opaque", "[assets][image]") {
  const Image image = load_image(checker);

  const bool opaque = std::ranges::all_of(std::views::iota(0, image.size.width),
                                          [&](int x) { return image.pixel(x, x)[3] == 255; });
  CHECK(opaque);
}

TEST_CASE("Asking for a pixel outside the image throws", "[assets][image]") {
  const Image image = load_image(checker);

  CHECK_THROWS_AS(image.pixel(256, 0), std::out_of_range);
  CHECK_THROWS_AS(image.pixel(0, 256), std::out_of_range);
  CHECK_THROWS_AS(image.pixel(-1, 0), std::out_of_range);
}

TEST_CASE("Files that are not readable PNG images are refused by name", "[assets][image]") {
  SECTION("a file that does not exist") {
    CHECK_THROWS_WITH(load_image("no-such-file.png"), ContainsSubstring("no-such-file.png"));
    CHECK_THROWS_AS(load_image("no-such-file.png"), Error);
  }
  SECTION("no bytes at all") {
    CHECK_THROWS_WITH(decode_image({}, "nothing.png"), ContainsSubstring("nothing.png is empty"));
  }
  SECTION("bytes that are not an image") {
    const std::string text = "This is a text file, not a picture.";
    CHECK_THROWS_WITH(decode_image(std::as_bytes(std::span{text}), "notes.png"),
                      ContainsSubstring("notes.png is not a PNG image"));
  }
  SECTION("another image format") {
    // The first bytes of a BMP file. stb_image could read BMP, but it is built
    // for PNG only.
    const std::array<std::uint8_t, 8> bmp{'B', 'M', 0x46, 0, 0, 0, 0, 0};
    CHECK_THROWS_AS(decode_image(std::as_bytes(std::span{bmp}), "old.bmp"), Error);
  }
  SECTION("a PNG cut off half way") {
    const std::vector<std::byte> whole = read(checker);
    const std::span half{whole.data(), whole.size() / 2};
    CHECK_THROWS_WITH(decode_image(half, "half.png"),
                      ContainsSubstring("half.png is a damaged PNG image"));
  }
  SECTION("a PNG whose header claims an enormous size") {
    std::vector<std::byte> huge = read(checker);
    // The width is the four bytes at offset 16, most significant first. A
    // real file would also have a checksum that now fails; the size is
    // refused before anything looks at that.
    huge[16] = std::byte{0x00};
    huge[17] = std::byte{0x10};
    huge[18] = std::byte{0x00};
    huge[19] = std::byte{0x00};
    CHECK_THROWS_WITH(decode_image(huge, "huge.png"), ContainsSubstring("largest image accepted"));
  }
}
