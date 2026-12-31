#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// A file in a folder of its own, inside the system's temporary folder. Both are
// deleted when the test ends. The folder has a random name and is only used if
// this test made it, so two test runs at once (the dev and asan builds, say)
// cannot touch each other's files, and nothing that was already there is
// written to or removed.
class TemporaryFile {
public:
  TemporaryFile(std::string_view name, std::span<const std::uint32_t> words, std::size_t bytes)
      : m_directory{make_directory()}, m_path{m_directory / name} {
    std::ofstream file{m_path, std::ios::binary};
    file.write(reinterpret_cast<const char *>(words.data()), static_cast<std::streamsize>(bytes));
  }
  ~TemporaryFile() {
    std::error_code ignored;
    std::filesystem::remove_all(m_directory, ignored);
  }
  TemporaryFile(const TemporaryFile &) = delete;
  TemporaryFile &operator=(const TemporaryFile &) = delete;

  [[nodiscard]] const std::filesystem::path &path() const { return m_path; }

private:
  static std::filesystem::path make_directory() {
    std::random_device random;
    auto directory = std::filesystem::temp_directory_path() /
                     std::format("airship-tests-{:08x}{:08x}", random(), random());
    // create_directory returns false, and changes nothing, if the name is taken.
    if (!std::filesystem::create_directory(directory)) {
      throw std::runtime_error{std::format("{} already exists.", directory.string())};
    }
    // Readable and writable by the account running the tests only.
    std::filesystem::permissions(directory, std::filesystem::perms::owner_all);
    return directory;
  }

  std::filesystem::path m_directory;
  std::filesystem::path m_path;
};

// The shader the build compiles from shaders/mesh.slang.
std::filesystem::path mesh_shader() {
  return std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "mesh.spv";
}

constexpr std::uint32_t spirv_magic = 0x07230203;

} // namespace

TEST_CASE("The shader compiled by the build is SPIR-V", "[gfx][shader]") {
  const auto words = load_spirv(mesh_shader());

  REQUIRE(words.size() > 5);
  CHECK(words.front() == spirv_magic);
}

TEST_CASE("A missing shader file is an error that names the file", "[gfx][shader]") {
  CHECK_THROWS_WITH(load_spirv("no-such-folder/no-such-shader.spv"),
                    ContainsSubstring("no-such-shader.spv"));
}

TEST_CASE("A file that is plainly not SPIR-V is rejected", "[gfx][shader]") {
  const std::array<std::uint32_t, 6> valid_start{spirv_magic, 0x00010600, 0, 1, 0, 0};

  SECTION("too short to hold a header") {
    const TemporaryFile file{"short.spv", valid_start, 8};
    CHECK_THROWS_AS(load_spirv(file.path()), Error);
  }
  SECTION("not a whole number of words") {
    const TemporaryFile file{"ragged.spv", valid_start, 22};
    CHECK_THROWS_AS(load_spirv(file.path()), Error);
  }
  SECTION("the wrong first word") {
    const std::array<std::uint32_t, 6> other{0x12345678, 0, 0, 0, 0, 0};
    const TemporaryFile file{"other.spv", other, sizeof(other)};
    CHECK_THROWS_WITH(load_spirv(file.path()), ContainsSubstring("SPIR-V marker"));
  }
  // load_spirv looks at the size and the first word and no further.
  SECTION("a well-formed start is accepted") {
    const TemporaryFile file{"valid.spv", valid_start, sizeof(valid_start)};
    CHECK(load_spirv(file.path()).size() == valid_start.size());
  }
}

// Every .spv file in the build's shader folder, so a new shader is covered
// without a change here. This is where a shader that uses a GPU feature the
// device has not switched on is caught: the validation layers report it. The
// shaders that ask rays are left out on a GPU that does not follow them.
TEST_CASE("The GPU driver accepts every compiled shader", "[gfx][shader]") {
  const auto device = open_device({.validation = Validation::Required});

  std::size_t shaders = 0;
  for (const auto &entry : std::filesystem::directory_iterator{AIRSHIP_SHADER_DIRECTORY}) {
    if (entry.path().extension() != ".spv") {
      continue;
    }
    // A shader compiled to ask rays (TRACED_SOURCES in
    // shaders/CMakeLists.txt) is for a GPU that follows them, and is never
    // loaded on one that does not.
    if (!device->traces_rays() && entry.path().stem().string().ends_with("-traced")) {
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
