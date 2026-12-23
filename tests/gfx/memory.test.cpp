#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

constexpr auto vertex_usage = vk::BufferUsageFlagBits::eVertexBuffer;

} // namespace

TEST_CASE("A buffer holds what was written to it", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  Buffer buffer{*device, 64, vertex_usage};
  const std::array<std::uint32_t, 4> values{1, 2, 3, 0xdeadbeef};

  buffer.write(std::as_bytes(std::span{values}), 8);

  CHECK(buffer.size() == 64);
  CHECK(buffer.handle() != nullptr);
  CHECK(std::ranges::equal(buffer.bytes().subspan(8, 16), std::as_bytes(std::span{values})));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A buffer can be written from its own contents", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  Buffer buffer{*device, 8, vertex_usage};
  const std::array<std::uint8_t, 8> values{1, 2, 3, 4, 5, 6, 7, 8};
  buffer.write(std::as_bytes(std::span{values}));

  // Shifts the first six bytes along by two. Source and destination overlap.
  buffer.write(buffer.bytes().first(6), 2);

  const std::array<std::uint8_t, 8> expected{1, 2, 1, 2, 3, 4, 5, 6};
  CHECK(std::ranges::equal(buffer.bytes(), std::as_bytes(std::span{expected})));
}

TEST_CASE("Writing nothing to a buffer is allowed", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  Buffer buffer{*device, 8, vertex_usage};

  CHECK_NOTHROW(buffer.write(std::span<const std::byte>{}));
  CHECK_NOTHROW(buffer.write(std::span<const std::byte>{}, 8));
}

TEST_CASE("Writing past the end of a buffer is an error", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  Buffer buffer{*device, 16, vertex_usage};
  const std::array<std::byte, 16> data{};

  SECTION("data that exactly fills the buffer is accepted") {
    CHECK_NOTHROW(buffer.write(data));
  }
  SECTION("data that overhangs the end") {
    CHECK_THROWS_WITH(buffer.write(data, 1), ContainsSubstring("does not fit"));
  }
  SECTION("an offset past the end") {
    CHECK_THROWS_AS(buffer.write(std::span{data}.first(1), 17), Error);
  }
  SECTION("an offset so large that offset plus size wraps around") {
    CHECK_THROWS_AS(buffer.write(data, std::numeric_limits<std::size_t>::max() - 4), Error);
  }
}

TEST_CASE("A buffer of no bytes is an error", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});

  CHECK_THROWS_AS((Buffer{*device, 0, vertex_usage}), Error);
  CHECK(memory_usage(*device).allocations == 0);
}

TEST_CASE("A buffer gives its memory back when it is destroyed", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  REQUIRE(memory_usage(*device).allocations == 0);

  {
    const Buffer buffer{*device, 1024, vertex_usage};
    const MemoryUsage usage = memory_usage(*device);
    CHECK(usage.allocations == 1);
    CHECK(usage.bytes_used >= 1024);
    CHECK(usage.bytes_reserved >= usage.bytes_used);
  }

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(memory_usage(*device).bytes_used == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Moving a buffer moves its memory with it", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::array<std::byte, 4> data{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};

  SECTION("into a new buffer") {
    Buffer first{*device, 4, vertex_usage};
    first.write(data);
    const vk::Buffer handle = first.handle();

    const Buffer second{std::move(first)};

    CHECK(second.handle() == handle);
    CHECK(std::ranges::equal(second.bytes(), data));
    CHECK(memory_usage(*device).allocations == 1);
  }
  SECTION("over an existing buffer, which is released") {
    Buffer first{*device, 4, vertex_usage};
    Buffer second{*device, 8, vertex_usage};
    REQUIRE(memory_usage(*device).allocations == 2);

    second = std::move(first);

    CHECK(second.size() == 4);
    CHECK(memory_usage(*device).allocations == 1);
  }
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image has the size and format it was asked for, and a view", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});

  {
    const Image image{*device,
                      {.extent = {.width = 64, .height = 32},
                       .format = vk::Format::eD32Sfloat,
                       .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
                       .aspect = vk::ImageAspectFlagBits::eDepth}};

    CHECK(image.extent() == vk::Extent2D{.width = 64, .height = 32});
    CHECK(image.format() == vk::Format::eD32Sfloat);
    CHECK(image.handle() != nullptr);
    CHECK(image.view() != nullptr);
    CHECK(memory_usage(*device).allocations == 1);
    CHECK(memory_usage(*device).bytes_used >= std::uint64_t{64} * 32 * 4);
  }

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image can hold smaller copies of itself", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const ImageOptions options{.extent = {.width = 8, .height = 8},
                             .format = vk::Format::eR8G8B8A8Unorm,
                             .usage = vk::ImageUsageFlagBits::eSampled,
                             .mip_levels = 4};

  CHECK(Image{*device, options}.mip_levels() == 4);

  ImageOptions none = options;
  none.mip_levels = 0;
  CHECK_THROWS_AS((Image{*device, none}), Error);
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image can be the six faces of a cube", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const ImageOptions options{.extent = {.width = 8, .height = 8},
                             .format = vk::Format::eR16G16B16A16Sfloat,
                             .usage = vk::ImageUsageFlagBits::eSampled,
                             .mip_levels = 4,
                             .cube = true};

  {
    const Image cube{*device, options};
    CHECK(cube.extent() == vk::Extent2D{.width = 8, .height = 8});
    CHECK(cube.mip_levels() == 4);
    CHECK(cube.view() != nullptr);
    // Six faces of four half-floats a pixel, and the smaller copies: more
    // than one face's worth, which is all a plain image of this size takes.
    CHECK(memory_usage(*device).bytes_used >= std::uint64_t{6} * 8 * 8 * 8);
  }

  // The faces of a cube are square.
  ImageOptions oblong = options;
  oblong.extent.height = 4;
  CHECK_THROWS_AS((Image{*device, oblong}), Error);
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image can be a stack of pictures", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const ImageOptions options{.extent = {.width = 16, .height = 16},
                             .format = vk::Format::eR8G8B8A8Unorm,
                             .usage = vk::ImageUsageFlagBits::eSampled,
                             .stack = 3};
  {
    const Image stack{*device, options};
    CHECK(stack.layers() == 3);
    CHECK(stack.view() != nullptr);
    // Three pictures' worth of pixels, four bytes each.
    CHECK(memory_usage(*device).bytes_used >= std::uint64_t{3} * 16 * 16 * 4);
    // A stack of one is still a stack, and a plain picture is one picture.
    ImageOptions one = options;
    one.stack = 1;
    CHECK(Image{*device, one}.layers() == 1);
    one.stack = 0;
    CHECK(Image{*device, one}.layers() == 1);
    one.cube = true;
    CHECK(Image{*device, one}.layers() == 6);
  }
  // A cube is six pictures already, and not a stack as well.
  ImageOptions both = options;
  both.cube = true;
  CHECK_THROWS_WITH((Image{*device, both}), ContainsSubstring("not both"));
  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image can be a 3D picture", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const Image block{*device,
                    {.extent = {.width = 8, .height = 4},
                     .format = vk::Format::eR16G16B16A16Sfloat,
                     .usage = vk::ImageUsageFlagBits::eStorage | vk::ImageUsageFlagBits::eSampled,
                     .depth = 16}};
  CHECK(block.depth() == 16);
  CHECK(block.layers() == 1);
  // A flat picture is one slice deep.
  const Image flat{*device,
                   {.extent = {.width = 8, .height = 4},
                    .format = vk::Format::eR8G8B8A8Unorm,
                    .usage = vk::ImageUsageFlagBits::eSampled}};
  CHECK(flat.depth() == 1);
  // It is not a cube or a stack as well.
  CHECK_THROWS_WITH((Image{*device,
                           {.extent = {.width = 8, .height = 8},
                            .format = vk::Format::eR8G8B8A8Unorm,
                            .usage = vk::ImageUsageFlagBits::eSampled,
                            .stack = 2,
                            .depth = 4}}),
                    ContainsSubstring("A 3D image is not a cube or a stack"));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("An image with no area is an error", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});

  CHECK_THROWS_AS((Image{*device,
                         {.extent = {.width = 0, .height = 32},
                          .format = vk::Format::eD32Sfloat,
                          .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
                          .aspect = vk::ImageAspectFlagBits::eDepth}}),
                  Error);
  CHECK(memory_usage(*device).allocations == 0);
}

TEST_CASE("Moving an image moves its memory and its view with it", "[gfx][memory]") {
  const auto device = open_device({.validation = Validation::Required});
  const ImageOptions options{.extent = {.width = 16, .height = 16},
                             .format = vk::Format::eD32Sfloat,
                             .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
                             .aspect = vk::ImageAspectFlagBits::eDepth};

  {
    Image first{*device, options};
    const vk::Image handle = first.handle();
    const vk::ImageView view = first.view();
    Image second{*device, options};
    REQUIRE(memory_usage(*device).allocations == 2);

    second = std::move(first);

    CHECK(second.handle() == handle);
    CHECK(second.view() == view);
    CHECK(memory_usage(*device).allocations == 1);
  }

  CHECK(memory_usage(*device).allocations == 0);
  CHECK(device->validation_message_count() == 0);
}
