module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

namespace {

// The first word of every SPIR-V file.
constexpr std::uint32_t spirv_magic = 0x07230203;
// A SPIR-V file starts with five words of header.
constexpr std::size_t spirv_header_bytes = 5 * sizeof(std::uint32_t);

} // namespace

std::vector<std::uint32_t> load_spirv(const std::filesystem::path &path) {
  // std::ios::ate opens the file positioned at its end, which gives its size.
  std::ifstream file{path, std::ios::binary | std::ios::ate};
  if (!file) {
    throw Error{std::format("Could not open the shader file {}.", path.string())};
  }
  const auto size = static_cast<std::size_t>(file.tellg());
  if (size < spirv_header_bytes || size % sizeof(std::uint32_t) != 0) {
    throw Error{std::format("{} is not a compiled shader: its size, {} bytes, is not that of a "
                            "SPIR-V file.",
                            path.string(), size)};
  }

  std::vector<std::uint32_t> words(size / sizeof(std::uint32_t));
  file.seekg(0);
  // Reading straight into the words assumes the file and this machine store
  // numbers the same way round (little-endian), which holds on every system we
  // build for. The check below would catch one where it did not.
  file.read(reinterpret_cast<char *>(words.data()), static_cast<std::streamsize>(size));
  if (!file) {
    throw Error{std::format("Could not read the shader file {}.", path.string())};
  }
  if (words.front() != spirv_magic) {
    throw Error{std::format("{} is not a compiled shader: it does not start with the SPIR-V "
                            "marker.",
                            path.string())};
  }
  return words;
}

vk::raii::ShaderModule create_shader_module(const Device &device,
                                            std::span<const std::uint32_t> code) {
  try {
    return vk::raii::ShaderModule{device.handle(), vk::ShaderModuleCreateInfo{
                                                       // The size is in bytes, not words.
                                                       .codeSize = code.size_bytes(),
                                                       .pCode = code.data(),
                                                   }};
  } catch (...) {
    rethrow_as_gfx_error("creating a shader module");
  }
}

} // namespace airship::gfx
