export module airship.gfx:shader;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// Reads a compiled shader from a file.
//
// Shaders are written in Slang and compiled when the game is built, to SPIR-V:
// a compact binary form that every Vulkan driver accepts, so no shader source is
// parsed while the game runs. A SPIR-V file is a sequence of 32-bit words, and
// that is what this returns. Throws Error if the file cannot be read, or if its
// size or its first word shows it is not SPIR-V. The rest is not checked.
// docs/notes/shaders.md has more.
[[nodiscard]] std::vector<std::uint32_t> load_spirv(const std::filesystem::path &path);

// Hands compiled shader code to the GPU driver. The result is used to build
// pipelines and can be destroyed once they exist.
[[nodiscard]] vk::raii::ShaderModule create_shader_module(const Device &device,
                                                          std::span<const std::uint32_t> code);

} // namespace airship::gfx
