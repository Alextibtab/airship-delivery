module;

// stb_image is one header that holds both the declarations and, in the one
// file that defines STB_IMAGE_IMPLEMENTATION first, the code itself. The other
// macros leave out what is not needed: every format but PNG, reading files by
// itself (we hand it bytes), and high-dynamic-range images. STB_IMAGE_STATIC
// keeps its functions private to this file. stb_image_allocator.h, which has to
// come first, limits the memory stb_image may use.
#include "stb_image_allocator.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#include <stb_image.h>

module airship.assets;

import std;
import airship.core;

namespace airship::assets {

namespace {

constexpr int channels = 4;

// stb_image counts in `int`, so this is the largest file it can be handed.
constexpr std::size_t max_file_bytes = std::numeric_limits<int>::max();

std::string too_large(std::string_view name, std::uintmax_t bytes) {
  return std::format("{} is too large to be an image: {} bytes.", name, bytes);
}

// The largest block of memory stb_image has a use for while decoding a PNG of
// this size from a file of this length. Its three big blocks are:
//  - the compressed data gathered from the file, in a buffer that doubles as it
//    fills: at most twice the file;
//  - that data unpacked. At its largest (four channels of sixteen bits) a row is
//    eight bytes per pixel and one more that says how the row was packed. An
//    "interlaced" file stores the rows in seven passes and needs a little more
//    than stb_image's first guess, which makes the buffer double once;
//  - the finished pixels, which are never larger than the unpacked data.
// The few kilobytes on top cover small pictures, where the decoder's fixed
// starting sizes are larger than any of these.
//
// This limits each block, not their total: two or three can be held at once.
// And because stb_image takes all its memory the same way, the limit cannot
// tell the first kind of block from the second. A small picture in a large
// file may therefore unpack to as much as twice the file's length before it is
// refused, which is memory of the order the caller has already spent on reading
// the file.
std::size_t allocation_limit(int width, int height, std::size_t file_bytes) {
  const auto rows = static_cast<std::size_t>(height);
  const std::size_t unpacked = static_cast<std::size_t>(width) * rows * 8 + rows;
  return 2 * std::max(unpacked, file_bytes) + 64 * 1024;
}

// stb_image allocates the decoded pixels and they must be given back to it.
struct FreeDecoded {
  void operator()(stbi_uc *pixels) const noexcept { stbi_image_free(pixels); }
};

std::vector<std::byte> read_file(const std::filesystem::path &path) {
  // std::ios::ate opens the file positioned at its end, which gives its size.
  std::ifstream file{path, std::ios::binary | std::ios::ate};
  if (!file) {
    throw Error{std::format("Could not open the image file {}.", path.string())};
  }
  // The size is checked before any memory is set aside for the contents.
  const std::streamoff size = file.tellg();
  if (size < 0) {
    throw Error{std::format("Could not read the image file {}.", path.string())};
  }
  if (static_cast<std::uintmax_t>(size) > max_file_bytes) {
    throw Error{too_large(path.string(), static_cast<std::uintmax_t>(size))};
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!file) {
    throw Error{std::format("Could not read the image file {}.", path.string())};
  }
  return bytes;
}

} // namespace

Image::Pixel Image::pixel(int x, int y) const {
  if (x < 0 || y < 0 || x >= size.width || y >= size.height) {
    throw std::out_of_range{std::format("Pixel {}, {} is outside an image of {} by {}.", x, y,
                                        size.width, size.height)};
  }
  const std::size_t first = (static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) +
                             static_cast<std::size_t>(x)) *
                            channels;
  if (pixels.size() < first + channels) {
    throw std::out_of_range{std::format(
        "An image of {} by {} should hold {} bytes, but holds {}.", size.width, size.height,
        static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * channels,
        pixels.size())};
  }
  Pixel result{};
  for (std::size_t channel = 0; channel < result.size(); ++channel) {
    result[channel] = std::to_integer<std::uint8_t>(pixels[first + channel]);
  }
  return result;
}

Image decode_image(std::span<const std::byte> file, std::string_view name) {
  if (file.empty()) {
    throw Error{std::format("{} is empty.", name)};
  }
  if (file.size() > max_file_bytes) {
    throw Error{too_large(name, file.size())};
  }
  const auto *const data = reinterpret_cast<const stbi_uc *>(file.data());
  const int length = static_cast<int>(file.size());

  // The size is read first, from the file's header alone, so that an absurd
  // one is refused before any memory is allocated for the pixels.
  int width = 0;
  int height = 0;
  int channels_in_file = 0;
  if (stbi_info_from_memory(data, length, &width, &height, &channels_in_file) == 0) {
    throw Error{std::format("{} is not a PNG image ({}).", name, stbi_failure_reason())};
  }
  if (width > max_image_dimension || height > max_image_dimension) {
    throw Error{std::format("{} is {} by {} pixels; the largest image accepted is {} by {}.", name,
                            width, height, max_image_dimension, max_image_dimension)};
  }

  // The last argument asks for four channels whatever the file holds, so grey
  // and no-alpha images come out in the one layout the rest of the game uses.
  // stb_image may only allocate while the limit is set: see
  // stb_image_allocator.h.
  airship_stb_allocation_limit = allocation_limit(width, height, file.size());
  const std::unique_ptr<stbi_uc, FreeDecoded> decoded{
      stbi_load_from_memory(data, length, &width, &height, &channels_in_file, channels)};
  airship_stb_allocation_limit = 0;
  if (!decoded) {
    const std::string_view reason = stbi_failure_reason();
    if (reason == "outofmem") {
      throw Error{std::format("{} needs more memory to decode than a picture of {} by {} pixels "
                              "should. It is damaged, or was made to waste memory.",
                              name, width, height)};
    }
    throw Error{std::format("{} is a damaged PNG image ({}).", name, reason)};
  }

  const std::size_t size =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * channels;
  const auto bytes = std::as_bytes(std::span{decoded.get(), size});
  return Image{
      .size = {.width = width, .height = height},
      .pixels = {bytes.begin(), bytes.end()},
  };
}

Image load_image(const std::filesystem::path &path) {
  return decode_image(read_file(path), path.string());
}

} // namespace airship::assets
