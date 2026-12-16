#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

constexpr std::array square{
    Vertex{.position = {-1.0F, -1.0F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}},
    Vertex{.position = {1.0F, -1.0F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},
    Vertex{.position = {1.0F, 1.0F, 0.0F}, .colour = {0.0F, 0.0F, 1.0F}},
    Vertex{.position = {-1.0F, 1.0F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}},
};

} // namespace

TEST_CASE("A vertex is fifteen floats with no padding", "[gfx][mesh]") {
  // Position and colour, three each, two for the place on the texture, three
  // for the normal and four for the tangent. The pipeline and the shader
  // both rely on this layout.
  STATIC_CHECK(sizeof(Vertex) == 15 * sizeof(float));
  STATIC_CHECK(std::is_trivially_copyable_v<Vertex>);
}

TEST_CASE("A mesh keeps its vertices and indices in two buffers", "[gfx][mesh]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::array<std::uint32_t, 6> indices{0, 1, 2, 2, 3, 0};

  {
    const Mesh mesh{*device, square, indices};

    CHECK(mesh.index_count() == 6);
    const MemoryUsage usage = memory_usage(*device);
    CHECK(usage.allocations == 2);
    CHECK(usage.bytes_used >= sizeof(square) + sizeof(indices));
  }

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A mesh that cannot be drawn is refused", "[gfx][mesh]") {
  const auto device = open_device({.validation = Validation::Required});

  SECTION("no vertices") {
    const std::array<std::uint32_t, 3> indices{0, 1, 2};
    CHECK_THROWS_WITH((Mesh{*device, std::span<const Vertex>{}, indices}),
                      ContainsSubstring("at least one triangle"));
  }
  SECTION("no indices") {
    CHECK_THROWS_WITH((Mesh{*device, square, std::span<const std::uint32_t>{}}),
                      ContainsSubstring("at least one triangle"));
  }
  SECTION("indices that do not make whole triangles") {
    const std::array<std::uint32_t, 4> indices{0, 1, 2, 3};
    CHECK_THROWS_WITH((Mesh{*device, square, indices}), ContainsSubstring("in threes"));
  }
  SECTION("an index past the last vertex") {
    const std::array<std::uint32_t, 3> indices{0, 1, 4};
    CHECK_THROWS_WITH((Mesh{*device, square, indices}), ContainsSubstring("vertex 4"));
  }
  // Nothing was left behind by the attempts.
  CHECK(memory_usage(*device).allocations == 0);
}
