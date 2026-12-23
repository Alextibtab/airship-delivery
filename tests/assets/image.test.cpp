#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import airship.assets;
import airship.core;

using namespace airship::assets;
using airship::core::Extent;
using Catch::Matchers::ContainsSubstring;

namespace {

// A function and not a constant: making a path can fail, and a failure while
// a constant is being set up, before the tests start, could not be reported.
std::filesystem::path checker() {
  return std::filesystem::path{AIRSHIP_ASSET_DIRECTORY} / "textures/uv-checker.png";
}

std::vector<std::byte> read(const std::filesystem::path &path) {
  std::ifstream file{path, std::ios::binary};
  REQUIRE(file);
  std::vector<std::byte> bytes;
  for (char c{}; file.get(c);) {
    bytes.push_back(static_cast<std::byte>(c));
  }
  return bytes;
}

// A whole PNG file, two pixels by two: red and green above blue and half-clear
// white. It is "interlaced": the rows are stored in seven passes, coarse to
// fine, so that a slow download can show a rough picture early. Written by a
// few lines of Python with zlib and checked with Pillow.
constexpr std::array<std::uint8_t, 77> interlaced{
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x08, 0x06, 0x00, 0x00, 0x01, 0x05, 0xb1, 0x3d,
    0xb2, 0x00, 0x00, 0x00, 0x14, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0xf8, 0xcf, 0xc0, 0x00,
    0x46, 0x40, 0x82, 0xe1, 0x3f, 0x08, 0x34, 0x00, 0x00, 0x4b, 0x48, 0x09, 0x78, 0x1c, 0x79, 0x3b,
    0x24, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};

// A PNG that says it is one pixel by one and whose compressed data unpacks to
// one byte and then `runs` runs of 258 more, all zero. One clear pixel takes the
// first five bytes; the rest is padding no picture of that size has a use for.
//
// A PNG is a signature and then "chunks": a length, a four-letter name, the
// data and a checksum. The checksums here are left as zero, which stb_image
// does not look at.
std::vector<std::byte> padded_one_pixel_png(std::size_t runs) {
  // The compressed data is a stream of bits, filled into each byte from its
  // lowest bit up. Codes go in highest bit first.
  std::vector<bool> bits;
  const auto code = [&bits](unsigned value, unsigned length) {
    for (unsigned bit = length; bit-- > 0;) {
      bits.push_back(((value >> bit) & 1U) != 0);
    }
  };
  bits.append_range(std::array{true, true, false}); // The last block; fixed codes.
  code(0b0011'0000, 8);                             // One byte of zero.
  for (std::size_t run = 0; run < runs; ++run) {
    code(0b1100'0101, 8); // Repeat 258 bytes...
    code(0b0'0000, 5);    // ...starting one byte back.
  }
  code(0b000'0000, 7); // The end of the block.

  std::vector<std::uint8_t> packed{0x78, 0x01}; // "Compressed with deflate."
  packed.resize(2 + (bits.size() + 7) / 8);
  for (std::size_t i = 0; i < bits.size(); ++i) {
    packed[2 + i / 8] |= static_cast<std::uint8_t>((bits[i] ? 1U : 0U) << (i % 8));
  }

  std::vector<std::uint8_t> file{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  const auto chunk = [&file](std::string_view name, std::span<const std::uint8_t> data) {
    for (const unsigned shift : {24U, 16U, 8U, 0U}) {
      file.push_back(static_cast<std::uint8_t>(data.size() >> shift));
    }
    for (const char letter : name) {
      file.push_back(static_cast<std::uint8_t>(letter));
    }
    file.append_range(data);
    file.append_range(std::array<std::uint8_t, 4>{});
  };
  // Width 1, height 1, eight bits a channel, red green blue and alpha.
  chunk("IHDR", std::array<std::uint8_t, 13>{0, 0, 0, 1, 0, 0, 0, 1, 8, 6, 0, 0, 0});
  chunk("IDAT", packed);
  chunk("IEND", {});

  const auto bytes = std::as_bytes(std::span{file});
  return {bytes.begin(), bytes.end()};
}

} // namespace

// The expected colours are the ones tools/make-test-texture.py writes.
TEST_CASE("The test texture loads with its corners the right way round", "[assets][image]") {
  const Image image = load_image(checker());

  REQUIRE(image.size == Extent{.width = 256, .height = 256});
  REQUIRE(image.pixels.size() == 256UZ * 256 * 4);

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
  const Image image = load_image(checker());

  const bool opaque = std::ranges::all_of(std::views::iota(0, image.size.width),
                                          [&](int x) { return image.pixel(x, x)[3] == 255; });
  CHECK(opaque);
}

TEST_CASE("An interlaced file decodes", "[assets][image]") {
  // The seven passes take a little more room than the same rows stored plainly,
  // which is the one case where the decoder has to enlarge its buffer for an
  // honest file. The memory limit must leave room for that.
  const Image image = decode_image(std::as_bytes(std::span{interlaced}), "interlaced.png");

  REQUIRE(image.size == Extent{.width = 2, .height = 2});
  CHECK(image.pixel(0, 0) == Image::Pixel{255, 0, 0, 255});
  CHECK(image.pixel(1, 0) == Image::Pixel{0, 255, 0, 255});
  CHECK(image.pixel(0, 1) == Image::Pixel{0, 0, 255, 255});
  CHECK(image.pixel(1, 1) == Image::Pixel{255, 255, 255, 128});
}

TEST_CASE("A file may not unpack to far more than its picture needs", "[assets][image]") {
  SECTION("a little padding after the pixels is harmless") {
    const Image image = decode_image(padded_one_pixel_png(4), "padded.png");

    REQUIRE(image.size == Extent{.width = 1, .height = 1});
    CHECK(image.pixel(0, 0) == Image::Pixel{0, 0, 0, 0});
  }
  SECTION("sixteen megabytes of it is refused") {
    // About 100 KiB of file that unpacks to 16 MiB, for a picture of one pixel.
    // The same trick can turn a megabyte into a gigabyte.
    const std::vector<std::byte> bomb = padded_one_pixel_png(65536);
    REQUIRE(bomb.size() < 128UZ * 1024);

    CHECK_THROWS_WITH(decode_image(bomb, "bomb.png"),
                      ContainsSubstring("bomb.png needs more memory to decode"));
    CHECK_THROWS_AS(decode_image(bomb, "bomb.png"), Error);
  }
}

TEST_CASE("Asking for a pixel outside the image throws", "[assets][image]") {
  const Image image = load_image(checker());

  CHECK_THROWS_AS(image.pixel(256, 0), std::out_of_range);
  CHECK_THROWS_AS(image.pixel(0, 256), std::out_of_range);
  CHECK_THROWS_AS(image.pixel(-1, 0), std::out_of_range);
}

TEST_CASE("Asking for a pixel the image no longer holds throws", "[assets][image]") {
  // Both members are public, so nothing stops them being changed apart.
  Image image{.size = {.width = 2, .height = 2}, .pixels = std::vector<std::byte>(16)};
  CHECK(image.pixel(1, 1) == Image::Pixel{0, 0, 0, 0});

  image.pixels.resize(12);

  CHECK(image.pixel(0, 1) == Image::Pixel{0, 0, 0, 0});
  CHECK_THROWS_AS(image.pixel(1, 1), std::out_of_range);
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
    const std::vector<std::byte> whole = read(checker());
    const std::span half{whole.data(), whole.size() / 2};
    CHECK_THROWS_WITH(decode_image(half, "half.png"),
                      ContainsSubstring("half.png is a damaged PNG image"));
  }
  SECTION("a PNG whose header claims an enormous size") {
    std::vector<std::byte> huge = read(checker());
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

TEST_CASE("A picture written as a PNG reads back the same", "[assets][image]") {
  // Every byte different, so that a row or a colour out of place would show.
  const Extent size{.width = 7, .height = 5};
  std::vector<std::uint8_t> rgba(std::size_t{4} * size.width * size.height);
  std::ranges::iota(rgba, std::uint8_t{3});

  const std::vector<std::byte> file = encode_png(size, rgba);
  const Image read = decode_image(file, "the picture just written");
  CHECK(read.size == size);
  REQUIRE(read.pixels.size() == rgba.size());
  CHECK(std::ranges::equal(read.pixels, rgba, {},
                           [](std::byte byte) { return std::to_integer<std::uint8_t>(byte); }));
}

TEST_CASE("A picture that is not the size it says is not written", "[assets][image]") {
  const std::vector<std::uint8_t> rgba(std::size_t{4} * 4 * 4);
  CHECK_THROWS_AS(encode_png({.width = 4, .height = 3}, rgba), Error);
  CHECK_THROWS_AS(encode_png({.width = 0, .height = 4}, {}), Error);
  CHECK_NOTHROW(encode_png({.width = 4, .height = 4}, rgba));
}
