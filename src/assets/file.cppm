// Reading a whole file into memory, shared by the loaders in this module.
//
// This is a module partition with no `export`: other files of airship.assets
// can `import :file;`, and nothing outside the module can see it.
module airship.assets:file;

import std;
import :image;

namespace airship::assets {

// Returns the contents of the file. `kind` is a word for the messages, such as
// "image". Throws Error if the file cannot be opened or read, or if it is
// larger than `max_bytes`, in which case nothing is read.
std::vector<std::byte> read_file(const std::filesystem::path &path, std::string_view kind,
                                 std::size_t max_bytes) {
  // std::ios::ate opens the file positioned at its end, which gives its size.
  std::ifstream file{path, std::ios::binary | std::ios::ate};
  if (!file) {
    throw Error{std::format("Could not open the {} file {}.", kind, path.string())};
  }
  // The size is checked before any memory is set aside for the contents.
  const std::streamoff size = file.tellg();
  if (size < 0) {
    throw Error{std::format("Could not read the {} file {}.", kind, path.string())};
  }
  if (static_cast<std::uintmax_t>(size) > max_bytes) {
    throw Error{std::format("The {} file {} is too large: {} bytes, and the most read is {}.", kind,
                            path.string(), size, max_bytes)};
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  file.seekg(0);
  file.read(reinterpret_cast<char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!file) {
    throw Error{std::format("Could not read the {} file {}.", kind, path.string())};
  }
  return bytes;
}

} // namespace airship::assets
