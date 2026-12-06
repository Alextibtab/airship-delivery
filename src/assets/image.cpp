module;

// stb_image is one header that holds both the declarations and, in the one
// file that defines STB_IMAGE_IMPLEMENTATION first, the code itself. The other
// macros leave out what is not needed: every format but PNG, reading files by
// itself (we hand it bytes), and high-dynamic-range images. STB_IMAGE_STATIC
// keeps its functions private to this file.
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
  std::vector<std::byte> bytes(static_cast<std::size_t>(file.tellg()));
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
  // stb_image counts in `int`.
  if (file.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
    throw Error{std::format("{} is too large to be an image: {} bytes.", name, file.size())};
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
  const std::unique_ptr<stbi_uc, FreeDecoded> decoded{
      stbi_load_from_memory(data, length, &width, &height, &channels_in_file, channels)};
  if (!decoded) {
    throw Error{std::format("{} is a damaged PNG image ({}).", name, stbi_failure_reason())};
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
