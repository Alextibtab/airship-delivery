export module airship.assets:image;

import std;
import airship.core;

export namespace airship::assets {

// Thrown when a file is missing, damaged or not of a kind the game reads. The
// message names the file.
class Error : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// A picture decoded into memory.
struct Image {
  // One pixel: red, green, blue and alpha, each from 0 to 255.
  using Pixel = std::array<std::uint8_t, 4>;

  core::Extent size;
  // Four bytes per pixel in the order above, row after row from the top, with
  // nothing between the rows: size.width * size.height * 4 bytes. A picture
  // with no alpha of its own is fully opaque (255).
  std::vector<std::byte> pixels;

  // The pixel `x` across and `y` down from the top left corner. Throws
  // std::out_of_range outside the picture. It also throws if `pixels` has been
  // changed and no longer reaches as far as the pixel asked for; pixels the
  // buffer does still hold can be read.
  [[nodiscard]] Pixel pixel(int x, int y) const;
};

// The largest width or height accepted. Far beyond anything the game uses.
//
// The limits in this file are there so that a damaged file among the game's own
// assets produces an error message and not a crash. They are not a memory
// budget for pictures from strangers. A picture of this size is 256 MiB of
// pixels, and decoding takes more than it returns: the data as unpacked from
// the file, the pixels the decoder makes of it, and the copy returned are all
// held at once for a moment. In the worst case (sixteen bits a channel, stored
// interlaced) that comes to about 1.75 GiB, on top of the file itself. Code
// that reads pictures the game did not ship needs smaller limits of its own,
// applied before it calls these functions.
inline constexpr int max_image_dimension = 8192;

// Decodes the contents of a PNG file. `name` is only used in error messages.
// Throws Error if the bytes are not a PNG that can be read, or if they unpack
// to far more than the picture they claim to be. "Far more" is measured against
// the larger of that picture and the file itself, so this is a guard against
// damage and not an exact limit on memory: see allocation_limit in image.cpp.
[[nodiscard]] Image decode_image(std::span<const std::byte> file, std::string_view name = "image");

// Reads and decodes a PNG file. Throws Error if it cannot be opened or read. A
// file of 2 GiB or more is refused without being read.
[[nodiscard]] Image load_image(const std::filesystem::path &path);

// A picture as the bytes of a PNG file: the other way from decode_image.
// `rgba` is the picture's rows from the top, four bytes a pixel (red, green,
// blue, alpha), which is what Image::pixels holds too. Throws Error if there
// are not exactly that many bytes for the size, or a side is nought or longer
// than max_image_dimension.
[[nodiscard]] std::vector<std::byte> encode_png(core::Extent size,
                                                std::span<const std::uint8_t> rgba);

// Writes a picture to a PNG file, replacing any that is there. Throws Error
// as encode_png does, or if the file cannot be written.
void save_png(const std::filesystem::path &path, core::Extent size,
              std::span<const std::uint8_t> rgba);

} // namespace airship::assets
