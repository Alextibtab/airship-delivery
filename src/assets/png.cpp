module;

// stb_image_write is stb_image's counterpart for writing, and is brought in
// the same way (image.cpp): one header that is also the code, in the one file
// that defines the IMPLEMENTATION macro first. STB_IMAGE_WRITE_STATIC keeps
// its functions private to this file, and STBI_WRITE_NO_STDIO leaves out
// writing files by itself: it hands back bytes and the file is ours to write.
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>

module airship.assets;

import std;
import airship.core;

namespace airship::assets {

std::vector<std::byte> encode_png(core::Extent size, std::span<const std::uint8_t> rgba) {
  if (size.width <= 0 || size.height <= 0 || size.width > max_image_dimension ||
      size.height > max_image_dimension) {
    throw Error{std::format("A picture of {} by {} pixels cannot be written as a PNG.", size.width,
                            size.height)};
  }
  const std::size_t wanted =
      std::size_t{4} * static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
  if (rgba.size() != wanted) {
    throw Error{std::format("A picture of {} by {} pixels has {} bytes, and was given {}.",
                            size.width, size.height, wanted, rgba.size())};
  }
  int length = 0;
  // The numbers after the pixels: how many bytes a row has, the picture's
  // size, and how many bytes a pixel has.
  unsigned char *const file =
      stbi_write_png_to_mem(rgba.data(), size.width * 4, size.width, size.height, 4, &length);
  if (file == nullptr || length <= 0) {
    std::free(file); // NOLINT(cppcoreguidelines-no-malloc): stb_image_write's memory is malloc's.
    throw Error{"The picture could not be written as a PNG: out of memory."};
  }
  // stb_image_write hands back memory from malloc, which is ours to free. The
  // bytes are copied out first, and into a vector made before the copy can
  // fail, so the block is freed whatever happens.
  std::vector<std::byte> bytes(static_cast<std::size_t>(length));
  std::ranges::transform(std::span{file, bytes.size()}, bytes.begin(),
                         [](unsigned char byte) { return std::byte{byte}; });
  std::free(file); // NOLINT(cppcoreguidelines-no-malloc): as above.
  return bytes;
}

void save_png(const std::filesystem::path &path, core::Extent size,
              std::span<const std::uint8_t> rgba) {
  const std::vector<std::byte> bytes = encode_png(size, rgba);
  std::ofstream file{path, std::ios::binary};
  file.write(reinterpret_cast<const char *>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  file.close();
  if (!file) {
    throw Error{std::format("Could not write the picture {}.", path.string())};
  }
}

} // namespace airship::assets
