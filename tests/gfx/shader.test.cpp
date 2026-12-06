#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// A file in the system's temporary folder that is deleted when the test ends.
class TemporaryFile {
public:
  TemporaryFile(std::string_view name, std::span<const std::uint32_t> words, std::size_t bytes)
      : m_path{std::filesystem::temp_directory_path() / name} {
    std::ofstream file{m_path, std::ios::binary};
    file.write(reinterpret_cast<const char *>(words.data()), static_cast<std::streamsize>(bytes));
  }
  ~TemporaryFile() {
    std::error_code ignored;
    std::filesystem::remove(m_path, ignored);
  }
  TemporaryFile(const TemporaryFile &) = delete;
  TemporaryFile &operator=(const TemporaryFile &) = delete;

  [[nodiscard]] const std::filesystem::path &path() const { return m_path; }

private:
  std::filesystem::path m_path;
};

// The shader the build compiles from shaders/triangle.slang.
std::filesystem::path triangle_shader() {
  return std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "triangle.spv";
}

constexpr std::uint32_t spirv_magic = 0x07230203;

} // namespace

TEST_CASE("The shader compiled by the build is SPIR-V", "[gfx][shader]") {
  const auto words = load_spirv(triangle_shader());

  REQUIRE(words.size() > 5);
  CHECK(words.front() == spirv_magic);
}

TEST_CASE("A missing shader file is an error that names the file", "[gfx][shader]") {
  CHECK_THROWS_WITH(load_spirv("no-such-folder/no-such-shader.spv"),
                    ContainsSubstring("no-such-shader.spv"));
}

TEST_CASE("A file that is not SPIR-V is rejected", "[gfx][shader]") {
  const std::array<std::uint32_t, 6> valid_start{spirv_magic, 0x00010600, 0, 1, 0, 0};

  SECTION("too short to hold a header") {
    const TemporaryFile file{"airship-short.spv", valid_start, 8};
    CHECK_THROWS_AS(load_spirv(file.path()), Error);
  }
  SECTION("not a whole number of words") {
    const TemporaryFile file{"airship-ragged.spv", valid_start, 22};
    CHECK_THROWS_AS(load_spirv(file.path()), Error);
  }
  SECTION("the wrong first word") {
    const std::array<std::uint32_t, 6> other{0x12345678, 0, 0, 0, 0, 0};
    const TemporaryFile file{"airship-other.spv", other, sizeof(other)};
    CHECK_THROWS_WITH(load_spirv(file.path()), ContainsSubstring("SPIR-V marker"));
  }
  SECTION("a well-formed start is accepted") {
    const TemporaryFile file{"airship-valid.spv", valid_start, sizeof(valid_start)};
    CHECK(load_spirv(file.path()).size() == valid_start.size());
  }
}

// Every .spv file in the build's shader folder, so a new shader is covered
// without a change here. This is where a shader that uses a GPU feature the
// device has not switched on is caught: the validation layers report it.
TEST_CASE("The GPU driver accepts every compiled shader", "[gfx][shader]") {
  const auto device = open_device({.validation = Validation::Required});

  std::size_t shaders = 0;
  for (const auto &entry : std::filesystem::directory_iterator{AIRSHIP_SHADER_DIRECTORY}) {
    if (entry.path().extension() != ".spv") {
      continue;
    }
    ++shaders;
    // Names the file in the report if a check below fails.
    INFO(entry.path().filename().string());
    const auto messages_before = device->validation_message_count();

    const auto shader = create_shader_module(*device, load_spirv(entry.path()));

    CHECK(*shader != nullptr);
    CHECK(device->validation_message_count() == messages_before);
  }
  CHECK(shaders > 0);
}
