#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

std::vector<std::uint32_t> display_shader() {
  return load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "display.spv");
}

// What a test needs to draw a picture through the display shader: the pass and
// the picture it reads. The pass draws to plain 8-bit numbers unless the test
// asks for another format.
struct Through {
  const Device *device;
  vk::Format format;
  vk::raii::DescriptorSetLayout layout;
  vk::raii::Sampler sampler;
  ScreenPass pass;

  explicit Through(const Device &gpu, ScreenBlend blend = ScreenBlend::Replace,
                   vk::Format target_format = vk::Format::eR8G8B8A8Unorm)
      : device{&gpu}, format{target_format}, layout{create_screen_source_layout(gpu)},
        sampler{create_screen_sampler(gpu)}, pass{gpu,
                                                  {.code = display_shader(),
                                                   .target_format = target_format,
                                                   .source_layout = *layout,
                                                   .constants_size = sizeof(DisplayConstants),
                                                   .blend = blend}} {}

  // Draws `pixels`, a picture of `extent` with four bytes a pixel, through the
  // pass and returns what arrived. The numbers are stored and read as they are
  // ("linear"), so that no conversion but the shader's comes into it, unless
  // `format` is an sRGB one: then the GPU encodes what the shader returns, and
  // the encoded bytes are what comes back. `over` is the colour the image
  // holds everywhere before the pass draws, for a pass that is blended with
  // what is there. `frame` and `encoded` are what DisplayConstants::from
  // takes: the frame's number, and whether the shader is to treat the image as
  // an sRGB one.
  [[nodiscard]] std::vector<std::byte> draw(std::span<const std::byte> pixels, vk::Extent2D extent,
                                            const Display &display,
                                            std::optional<std::array<float, 4>> over = std::nullopt,
                                            std::uint32_t frame = 0, bool encoded = false) const {
    const Texture picture{
        *device, pixels, {.extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false}};
    const ScreenSource source{*device, *layout, picture.view(), *sampler};
    // Drawn to by the pass, then copied to a buffer the test can read.
    const Image target{
        *device,
        {.extent = extent,
         .format = format,
         .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc}};
    const Buffer copy{*device, pixels.size(), vk::BufferUsageFlagBits::eTransferDst};
    const DisplayConstants constants = DisplayConstants::from(display, frame, encoded);

    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const auto change_layout =
          [&](vk::ImageLayout from, vk::ImageLayout to, vk::PipelineStageFlags2 stage_before,
              vk::AccessFlags2 access_before, vk::PipelineStageFlags2 stage_after,
              vk::AccessFlags2 access_after) {
            const vk::ImageMemoryBarrier2 barrier{
                .srcStageMask = stage_before,
                .srcAccessMask = access_before,
                .dstStageMask = stage_after,
                .dstAccessMask = access_after,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                .image = target.handle(),
                .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                                     .levelCount = 1,
                                     .layerCount = 1},
            };
            commands.pipelineBarrier2(
                vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
          };
      change_layout(vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput, {},
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::AccessFlagBits2::eColorAttachmentWrite);
      const vk::RenderingAttachmentInfo attachment{
          .imageView = target.view(),
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = over ? vk::AttachmentLoadOp::eClear : vk::AttachmentLoadOp::eDontCare,
          .storeOp = vk::AttachmentStoreOp::eStore,
          .clearValue = vk::ClearValue{vk::ClearColorValue{over.value_or({})}},
      };
      commands.beginRendering(vk::RenderingInfo{
          .renderArea = {.extent = extent},
          .layerCount = 1,
          .colorAttachmentCount = 1,
          .pColorAttachments = &attachment,
      });
      commands.setViewport(0, vk::Viewport{
                                  .width = static_cast<float>(extent.width),
                                  .height = static_cast<float>(extent.height),
                                  .minDepth = 0.0F,
                                  .maxDepth = 1.0F,
                              });
      commands.setScissor(0, vk::Rect2D{.extent = extent});
      pass.draw(commands, source, std::as_bytes(std::span{&constants, 1}));
      commands.endRendering();
      change_layout(vk::ImageLayout::eColorAttachmentOptimal, vk::ImageLayout::eTransferSrcOptimal,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eCopy,
                    vk::AccessFlagBits2::eTransferRead);
      commands.copyImageToBuffer(
          target.handle(), vk::ImageLayout::eTransferSrcOptimal, copy.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
              .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
          });
    });
    const std::span<const std::byte> arrived = copy.bytes();
    return {arrived.begin(), arrived.end()};
  }
};

using Light = std::array<float, 3>;

// The curves again, written out from their published formulas and not copied
// from the shader, so that a slip in either shows up as a difference.
Light expected(Light light, ToneMap tone_map) {
  const auto each = [&](auto curve) {
    return Light{curve(light[0]), curve(light[1]), curve(light[2])};
  };
  switch (tone_map) {
  case ToneMap::Clamp:
    return each([](float x) { return std::clamp(x, 0.0F, 1.0F); });
  case ToneMap::Reinhard:
    return each([](float x) { return x / (1.0F + x); });
  case ToneMap::Aces:
    return each([](float x) {
      return std::clamp((x * (2.51F * x + 0.03F)) / (x * (2.43F * x + 0.59F) + 0.14F), 0.0F, 1.0F);
    });
  case ToneMap::Neutral: {
    const float darkest = std::ranges::min(light);
    const float offset = darkest < 0.08F ? darkest - 6.25F * darkest * darkest : 0.04F;
    for (float &part : light) {
      part -= offset;
    }
    const float peak = std::ranges::max(light);
    const float start = 0.8F - 0.04F;
    if (peak < start) {
      return light;
    }
    const float room = 1.0F - start;
    const float new_peak = 1.0F - room * room / (peak + room - start);
    const float fade = 1.0F - 1.0F / (0.15F * (peak - new_peak) + 1.0F);
    for (float &part : light) {
      part = std::lerp(part * new_peak / peak, new_peak, fade);
    }
    return light;
  }
  }
  return light;
}

} // namespace

TEST_CASE("The display's settings are five numbers of four bytes each", "[gfx][screen]") {
  // The shader declares the same struct and reads these bytes as they are.
  STATIC_CHECK(sizeof(DisplayConstants) == 20);
  STATIC_CHECK(offsetof(DisplayConstants, tone_map) == 4);
  STATIC_CHECK(offsetof(DisplayConstants, rounding_noise) == 8);
  STATIC_CHECK(offsetof(DisplayConstants, frame) == 12);
  STATIC_CHECK(offsetof(DisplayConstants, encoded) == 16);
  STATIC_CHECK(std::is_trivially_copyable_v<DisplayConstants>);
}

TEST_CASE("Each stop of exposure doubles the light", "[gfx][screen]") {
  CHECK(DisplayConstants::from({}).exposure == 1.0F);
  CHECK(DisplayConstants::from({.exposure_stops = 1.0F}).exposure == 2.0F);
  CHECK(DisplayConstants::from({.exposure_stops = 3.0F}).exposure == 8.0F);
  CHECK(DisplayConstants::from({.exposure_stops = -2.0F}).exposure == 0.25F);
  // The curve's number is the one the shader switches on.
  CHECK(DisplayConstants::from({}).tone_map == 0);
  CHECK(DisplayConstants::from({.tone_map = ToneMap::Reinhard}).tone_map == 1);
  CHECK(DisplayConstants::from({.tone_map = ToneMap::Aces}).tone_map == 2);
  CHECK(DisplayConstants::from({.tone_map = ToneMap::Neutral}).tone_map == 3);
}

TEST_CASE("A full-screen pass builds from the compiled display shader", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});

  // No window is involved: the pass only needs to know the format of the image
  // it will draw to. The validation layers compare what the shader reads (one
  // picture with a sampler, at binding 0 of set 0, and its settings) with the
  // layout.
  const Through through{*device};

  CHECK(through.pass.target_format() == through.format);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A picture that can be drawn to can be a full-screen pass's source", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device);
  const vk::raii::Sampler sampler = create_screen_sampler(*device);
  // As the renderer makes the scene's image: drawn to, then read by a shader.
  const Image picture{
      *device,
      {.extent = {.width = 64, .height = 32},
       .format = vk::Format::eR16G16B16A16Sfloat,
       .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled}};

  const ScreenSource source{*device, *layout, picture.view(), *sampler};

  CHECK(source.set() != vk::DescriptorSet{});
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A full-screen pass refuses settings of the wrong size", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};
  const std::array<std::byte, 4> pixel{};

  // The pass was built for a DisplayConstants and is handed nothing.
  const Texture picture{*device, pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}};
  const ScreenSource source{*device, *through.layout, picture.view(), *through.sampler};
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    CHECK_THROWS_WITH(through.pass.draw(commands, source), ContainsSubstring("20 bytes"));
  });
}

TEST_CASE("A pass laid over a picture as a veil adds its colour to what is there",
          "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through veil{*device, ScreenBlend::Veil};
  // Two pixels drawn over an image that holds one colour everywhere. The
  // display shader's alpha is always 1, so all of what was there is kept,
  // and the pass's colour is added to it. (A veil that lets less through
  // is the clouds' to test: no shader here gives an alpha below 1.)
  const std::array<std::uint8_t, 8> picture{51, 102, 0, 255, 0, 26, 153, 255};
  const std::vector<std::byte> arrived = veil.draw(
      std::as_bytes(std::span{picture}), {.width = 2, .height = 1},
      {.tone_map = ToneMap::Clamp, .rounding_noise = 0.0F}, std::array{0.2F, 0.4F, 0.1F, 0.6F});
  const auto number = [&](std::size_t which) { return std::to_integer<int>(arrived.at(which)); };
  // 0.2, 0.4 and 0.1 are 51, 102 and 26 in bytes; a byte may be one out for
  // rounding.
  const std::array expected{51 + 51, 102 + 102, 0 + 26, 0 + 51, 26 + 102, 153 + 26};
  for (std::size_t pixel = 0; pixel < 2; ++pixel) {
    for (std::size_t part = 0; part < 3; ++part) {
      CAPTURE(pixel, part);
      CHECK(std::abs(number(pixel * 4 + part) - expected.at(pixel * 3 + part)) <= 1);
    }
    // The image's own alpha is left as it was: 0.6, which is 153.
    CHECK(number(pixel * 4 + 3) == 153);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A pass that reads the frame's values reads a picture as well", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const vk::raii::DescriptorSetLayout frame_layout = create_frame_layout(*device);
  const std::vector<std::uint32_t> code = display_shader();
  CHECK_THROWS_WITH((ScreenPass{*device,
                                {.code = code,
                                 .target_format = vk::Format::eR8G8B8A8Unorm,
                                 .frame_layout = *frame_layout}}),
                    ContainsSubstring("reads a picture as well"));
}

TEST_CASE("With no curve and no exposure the picture arrives pixel for pixel", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};

  // Every byte different, so that a copy that turns the picture over, mirrors
  // it or misses a corner cannot pass. The fourth byte of each pixel is its
  // opacity, which the display shader always writes as fully opaque.
  const vk::Extent2D extent{.width = 5, .height = 3};
  std::vector<std::byte> pixels(static_cast<std::size_t>(extent.width) * extent.height * 4);
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    pixels[index] = index % 4 == 3 ? std::byte{255} : static_cast<std::byte>(index * 7 % 251);
  }

  CHECK(through.draw(pixels, extent, {.rounding_noise = 0.0F}) == pixels);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Exposure and each curve do to a picture what their formulas say", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};
  const ToneMap tone_map =
      GENERATE(ToneMap::Clamp, ToneMap::Reinhard, ToneMap::Aces, ToneMap::Neutral);
  CAPTURE(std::to_underlying(tone_map));

  // Greys from black to white, then some colours. Three stops up multiplies
  // them by 8, so most of the picture is brighter than a screen's white.
  const std::vector<std::array<std::uint8_t, 3>> colours{
      {0, 0, 0},   {4, 4, 4},     {16, 16, 16}, {40, 40, 40},   {96, 96, 96}, {255, 255, 255},
      {255, 0, 0}, {30, 200, 90}, {8, 16, 24},  {200, 180, 20}, {3, 90, 255}, {25, 25, 30},
  };
  std::vector<std::byte> pixels;
  for (const auto &colour : colours) {
    for (const std::uint8_t part : colour) {
      pixels.push_back(std::byte{part});
    }
    pixels.push_back(std::byte{255});
  }
  const vk::Extent2D extent{.width = static_cast<std::uint32_t>(colours.size()), .height = 1};
  const float stops = 3.0F;

  const std::vector<std::byte> arrived = through.draw(
      pixels, extent, {.exposure_stops = stops, .tone_map = tone_map, .rounding_noise = 0.0F});

  REQUIRE(arrived.size() == pixels.size());
  for (std::size_t index = 0; index < colours.size(); ++index) {
    CAPTURE(index);
    Light light{};
    for (std::size_t part = 0; part < 3; ++part) {
      light[part] = static_cast<float>(colours[index][part]) / 255.0F * 8.0F;
    }
    const Light wanted = expected(light, tone_map);
    for (std::size_t part = 0; part < 3; ++part) {
      CAPTURE(part);
      const int got = std::to_integer<int>(arrived[index * 4 + part]);
      // One step of the 255 either way, for rounding.
      CHECK(std::abs(got - static_cast<int>(std::lround(wanted[part] * 255.0F))) <= 1);
    }
    CHECK(std::to_integer<int>(arrived[index * 4 + 3]) == 255);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The noise before rounding reaches the shader with the frame's number", "[gfx][screen]") {
  // As a display comes, the noise is one step of the 8 bits either way.
  CHECK(DisplayConstants::from({}).rounding_noise == 1.0F);
  CHECK(DisplayConstants::from({.rounding_noise = 0.5F}).rounding_noise == 0.5F);
  // Less than none is none.
  CHECK(DisplayConstants::from({.rounding_noise = -1.0F}).rounding_noise == 0.0F);
  CHECK(DisplayConstants::from({}).frame == 0);
  CHECK(DisplayConstants::from({}, 7).frame == 7);
  CHECK(DisplayConstants::from({}).encoded == 0);
  CHECK(DisplayConstants::from({}, 0, true).encoded == 1);
}

TEST_CASE("The usual window formats are known to be sRGB or plain", "[gfx][screen]") {
  STATIC_CHECK(encodes_srgb(vk::Format::eB8G8R8A8Srgb));
  STATIC_CHECK(encodes_srgb(vk::Format::eR8G8B8A8Srgb));
  STATIC_CHECK_FALSE(encodes_srgb(vk::Format::eB8G8R8A8Unorm));
  STATIC_CHECK_FALSE(encodes_srgb(vk::Format::eR8G8B8A8Unorm));
}

namespace {

// A square of one grey, 64 pixels each way, and how it arrives two stops
// down: a quarter as bright. A grey of 101 becomes 25.25 steps, which no
// byte can hold.
constexpr vk::Extent2D grey_square{.width = 64, .height = 64};

std::vector<std::byte> one_grey(std::uint8_t grey) {
  std::vector<std::byte> pixels(std::size_t{grey_square.width} * grey_square.height * 4,
                                std::byte{grey});
  for (std::size_t index = 3; index < pixels.size(); index += 4) {
    pixels[index] = std::byte{255};
  }
  return pixels;
}

// The red, green and blue bytes of a picture, as whole numbers.
std::vector<int> colours_of(std::span<const std::byte> pixels) {
  std::vector<int> colours;
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    if (index % 4 != 3) {
      colours.push_back(std::to_integer<int>(pixels[index]));
    }
  }
  return colours;
}

} // namespace

TEST_CASE("Noise before rounding turns a colour between two steps into a mix of both",
          "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};
  const std::vector<std::byte> pixels = one_grey(101);

  // Without the noise every pixel rounds the same way, and the quarter of a
  // step is lost.
  const std::vector<int> plain = colours_of(
      through.draw(pixels, grey_square, {.exposure_stops = -2.0F, .rounding_noise = 0.0F}));
  CHECK(std::ranges::all_of(plain, [](int colour) { return colour == 25; }));

  // With it, each pixel lands on a step next to 25.25, and over the square
  // they average what the colour really was.
  const std::vector<int> noisy =
      colours_of(through.draw(pixels, grey_square, {.exposure_stops = -2.0F}));
  REQUIRE(noisy.size() == plain.size());
  CHECK(std::ranges::all_of(noisy, [](int colour) { return colour >= 24 && colour <= 26; }));
  const double mean =
      std::accumulate(noisy.begin(), noisy.end(), 0.0) / static_cast<double>(noisy.size());
  CHECK(std::abs(mean - 25.25) < 0.05);

  // Another frame, another pattern: by the shape of the noise a little under
  // half the numbers should differ, and far fewer would mean the pattern
  // stands still.
  const std::vector<int> next =
      colours_of(through.draw(pixels, grey_square, {.exposure_stops = -2.0F}, std::nullopt, 1));
  std::size_t changed = 0;
  for (std::size_t index = 0; index < noisy.size(); ++index) {
    changed += noisy[index] != next[index] ? 1U : 0U;
  }
  CHECK(changed * 4 > noisy.size());
  CHECK(changed * 4 < noisy.size() * 3);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Noise before rounding leaves black black and white white", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};
  for (const std::uint8_t grey : {std::uint8_t{0}, std::uint8_t{255}}) {
    CAPTURE(grey);
    const std::vector<std::byte> pixels = one_grey(grey);
    CHECK(through.draw(pixels, grey_square, {.rounding_noise = 2.0F}) == pixels);
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The shader's sRGB encoding and its undoing cancel out", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const Through through{*device};
  // Every grey a byte can hold, drawn as if to an sRGB image with a noise
  // too small to move anything: each is encoded, left alone and decoded, and
  // must arrive as it left.
  const vk::Extent2D extent{.width = 256, .height = 1};
  std::vector<std::byte> pixels;
  for (int grey = 0; grey < 256; ++grey) {
    pixels.insert(pixels.end(), 3, static_cast<std::byte>(grey));
    pixels.push_back(std::byte{255});
  }
  CHECK(through.draw(pixels, extent, {.rounding_noise = 0.001F}, std::nullopt, 0, true) == pixels);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Noise for an sRGB image is one step of the encoded number", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const std::vector<std::byte> pixels = one_grey(3);

  // Into an image that keeps the numbers as they are. This near black one
  // encoded step is about a sixth of a step of the light itself, too little
  // to move a 3 to a 2 or a 4. Were the noise added to the light and not to
  // the encoded number, some pixels would be moved.
  const Through plain{*device};
  CHECK(plain.draw(pixels, grey_square, {}, std::nullopt, 0, true) == pixels);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Drawn into an sRGB image, a dark grey is a mix of neighbouring encoded steps",
          "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  // As the game's window is: the GPU encodes what the shader returns, then
  // rounds it, and the bytes read back are the encoded ones.
  const Through window{*device, ScreenBlend::Replace, vk::Format::eR8G8B8A8Srgb};
  const std::vector<int> arrived =
      colours_of(window.draw(one_grey(3), grey_square, {}, std::nullopt, 0, true));

  // The sRGB encoding of a light of 3 steps in 255, from its published
  // formula: about 28.2, a quarter of the way from one step to the next.
  const double encoded = (1.055 * std::pow(3.0 / 255.0, 1.0 / 2.4) - 0.055) * 255.0;

  // One step either way of that, and no more. This is what catches noise
  // added before the encoding: one step of the light is about six encoded
  // steps this near black, so bytes from about 22 to 34 would arrive.
  CHECK(std::ranges::all_of(arrived, [](int colour) { return colour >= 27 && colour <= 29; }));
  const double mean =
      std::accumulate(arrived.begin(), arrived.end(), 0.0) / static_cast<double>(arrived.size());
  CAPTURE(mean, encoded);
  CHECK(std::abs(mean - encoded) < 0.1);
  CHECK(device->validation_message_count() == 0);
}
