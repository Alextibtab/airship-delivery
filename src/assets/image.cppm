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
  // std::out_of_range outside the picture.
  [[nodiscard]] Pixel pixel(int x, int y) const;
};

// The largest width or height accepted. Far beyond anything the game uses; it
// stops a damaged or hostile file from asking for gigabytes of memory. A
// picture of this size is 256 MiB of pixels, and decoding it needs two to four
// times that for a moment: the data as unpacked from the file, the pixels the
// decoder makes of it, and the copy returned.
inline constexpr int max_image_dimension = 8192;

// Decodes the contents of a PNG file. `name` is only used in error messages.
// Throws Error if the bytes are not a PNG that can be read, or if decoding them
// would take more memory than a picture of the size they claim can need.
[[nodiscard]] Image decode_image(std::span<const std::byte> file, std::string_view name = "image");

// Reads and decodes a PNG file. Throws Error if it cannot be opened or read. A
// file of 2 GiB or more is refused without being read.
[[nodiscard]] Image load_image(const std::filesystem::path &path);

} // namespace airship::assets
