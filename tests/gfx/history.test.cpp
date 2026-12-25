#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;
using Catch::Matchers::ContainsSubstring;

namespace {

// A pixel as the tests write and read it: red, green, blue and alpha, each
// from 0 to 255 for 0 to 1.
using Pixel = std::array<int, 4>;

// A small picture, 6 pixels across and 4 down, for the pass to read or for
// what it drew.
struct Picture {
  static constexpr vk::Extent2D extent{.width = 6, .height = 4};
  std::vector<std::byte> bytes = std::vector<std::byte>(std::size_t{6} * 4 * 4);

  void set(std::uint32_t across, std::uint32_t down, Pixel pixel) {
    for (std::size_t part = 0; part < 4; ++part) {
      bytes.at(((std::size_t{down} * extent.width) + across) * 4 + part) =
          static_cast<std::byte>(pixel.at(part));
    }
  }
  [[nodiscard]] Pixel at(std::uint32_t across, std::uint32_t down) const {
    Pixel pixel{};
    for (std::size_t part = 0; part < 4; ++part) {
      pixel.at(part) =
          std::to_integer<int>(bytes.at(((std::size_t{down} * extent.width) + across) * 4 + part));
    }
    return pixel;
  }
  // One colour all over.
  [[nodiscard]] static Picture of(Pixel pixel) {
    Picture picture;
    for (std::uint32_t down = 0; down < extent.height; ++down) {
      for (std::uint32_t across = 0; across < extent.width; ++across) {
        picture.set(across, down, pixel);
      }
    }
    return picture;
  }
  // Black on the left three columns and white on the right three: an edge
  // down the middle.
  [[nodiscard]] static Picture edge() {
    Picture picture = of({0, 0, 0, 255});
    for (std::uint32_t down = 0; down < extent.height; ++down) {
      for (std::uint32_t across = 3; across < extent.width; ++across) {
        picture.set(across, down, {255, 255, 255, 255});
      }
    }
    return picture;
  }
  // Black on the top two rows and white on the bottom two: an edge across.
  [[nodiscard]] static Picture edge_across() {
    Picture picture = of({0, 0, 0, 255});
    for (std::uint32_t down = 2; down < extent.height; ++down) {
      for (std::uint32_t across = 0; across < extent.width; ++across) {
        picture.set(across, down, {255, 255, 255, 255});
      }
    }
    return picture;
  }
};

// Whether two pixels are the same to within one step of 255, which is what
// rounding to a byte on the way in and on the way out can cost.
bool close(Pixel one, Pixel other) {
  for (std::size_t part = 0; part < 4; ++part) {
    if (std::abs(one.at(part) - other.at(part)) > 1) {
      return false;
    }
  }
  return true;
}

// A 16-bit "half" float, as an image of that format holds them, as a float:
// one bit of sign, five of exponent and ten of fraction.
float from_half(std::uint16_t half) {
  const auto exponent = static_cast<int>((std::uint32_t{half} >> 10U) & 0x1FU);
  const auto fraction = static_cast<float>(half & 0x3FF);
  const float sign = (half & 0x8000) != 0 ? -1.0F : 1.0F;
  if (exponent == 0) {
    return sign * std::ldexp(fraction, -24);
  }
  if (exponent == 31) {
    return fraction != 0.0F ? std::numeric_limits<float>::quiet_NaN()
                            : sign * std::numeric_limits<float>::infinity();
  }
  return sign * std::ldexp(fraction + 1024.0F, exponent - 25);
}

// Depths for a test that moves nothing: everything infinitely far away.
// Depth is read from the red part of a picture, 255 for 1, at the camera.
Picture far_away() {
  return Picture::of({0, 0, 0, 255});
}

// How far each pixel's thing moved by itself, as the pass that draws that
// picture leaves it (gfx::Movement): across and down, in pictures. In a
// picture 6 wide and 4 high, half across is 3 pixels and a quarter down is
// 1, and both are exact in a 16-bit float. Nothing moved unless said.
struct Moves {
  std::vector<glm::vec2> each =
      std::vector<glm::vec2>(std::size_t{Picture::extent.width} * Picture::extent.height);

  [[nodiscard]] static Moves all(glm::vec2 by) {
    Moves moves;
    std::ranges::fill(moves.each, by);
    return moves;
  }
  void set(std::uint32_t across, std::uint32_t down, glm::vec2 by) {
    each.at(down * Picture::extent.width + across) = by;
  }
};

// The picture of how far things moved, on the GPU, ready to be read by a
// shader. Copied in from a buffer: a Texture holds 8-bit numbers, and these
// can be less than nothing.
Image moved_picture(const Device &device, const Moves &moves) {
  const vk::Extent2D extent = Picture::extent;
  Image image{device,
              {.extent = extent,
               .format = movement_format,
               .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst}};
  std::vector<std::uint16_t> halves;
  for (const glm::vec2 by : moves.each) {
    halves.push_back(half_float(by.x));
    halves.push_back(half_float(by.y));
  }
  Buffer in{device, halves.size() * sizeof(std::uint16_t), vk::BufferUsageFlagBits::eTransferSrc};
  in.write(std::as_bytes(std::span{halves}));
  run_commands(device, [&](const vk::raii::CommandBuffer &commands) {
    const auto change = [&](vk::ImageLayout from, vk::ImageLayout to,
                            vk::PipelineStageFlags2 stage_before, vk::AccessFlags2 access_before,
                            vk::PipelineStageFlags2 stage_after, vk::AccessFlags2 access_after) {
      const vk::ImageMemoryBarrier2 barrier{
          .srcStageMask = stage_before,
          .srcAccessMask = access_before,
          .dstStageMask = stage_after,
          .dstAccessMask = access_after,
          .oldLayout = from,
          .newLayout = to,
          .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
          .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
          .image = image.handle(),
          .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                               .levelCount = 1,
                               .layerCount = 1},
      };
      commands.pipelineBarrier2(
          vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    };
    change(vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal,
           vk::PipelineStageFlagBits2::eNone, {}, vk::PipelineStageFlagBits2::eCopy,
           vk::AccessFlagBits2::eTransferWrite);
    commands.copyBufferToImage(
        in.handle(), image.handle(), vk::ImageLayout::eTransferDstOptimal,
        vk::BufferImageCopy{
            .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
            .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
        });
    change(vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal,
           vk::PipelineStageFlagBits2::eCopy, vk::AccessFlagBits2::eTransferWrite,
           vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead);
  });
  return image;
}

// What a test needs to draw through the history pass: the pass, reading
// four pictures and built to draw to plain 8-bit numbers unless told otherwise.
struct Mixer {
  static constexpr vk::Format floats = vk::Format::eR16G16B16A16Sfloat;

  const Device *device;
  vk::Format format;
  vk::raii::DescriptorSetLayout layout;
  vk::raii::Sampler sampler;
  ScreenPass pass;

  explicit Mixer(const Device &gpu, vk::Format target = vk::Format::eR8G8B8A8Unorm)
      : device{&gpu}, format{target}, layout{create_screen_source_layout(gpu, history_pictures)},
        sampler{create_screen_sampler(gpu)},
        pass{gpu,
             {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "history.spv"),
              .target_format = format,
              .source_layout = *layout,
              .constants_size = sizeof(HistoryConstants)}} {}

  // Draws a new frame and a history through the pass and returns what
  // arrived, for a pass that draws to 8-bit numbers.
  [[nodiscard]] Picture mix(const Picture &fresh, const Picture &history,
                            HistoryConstants constants, const Picture &depth = far_away(),
                            const Moves &moved = {}) const {
    Picture arrived;
    arrived.bytes = draw(fresh, history, constants, depth, moved);
    return arrived;
  }

  // The same for a pass that draws to floats: red, green and blue of one
  // pixel, which may be more than 1 or less than 0.
  [[nodiscard]] std::array<float, 3> mix_at(const Picture &fresh, const Picture &history,
                                            HistoryConstants constants, std::uint32_t across,
                                            std::uint32_t down) const {
    const std::vector<std::byte> bytes = draw(fresh, history, constants, far_away());
    std::array<float, 3> light{};
    for (std::size_t part = 0; part < 3; ++part) {
      std::uint16_t half = 0;
      std::memcpy(&half,
                  &bytes.at(((std::size_t{down} * Picture::extent.width) + across) * 8 + part * 2),
                  sizeof(half));
      light.at(part) = from_half(half);
    }
    return light;
  }

  // The bytes that arrived, four a pixel or eight. The pictures read are
  // stored and read as they are ("linear").
  [[nodiscard]] std::vector<std::byte> draw(const Picture &fresh, const Picture &history,
                                            HistoryConstants constants, const Picture &depth,
                                            const Moves &moved = {}) const {
    const vk::Extent2D extent = Picture::extent;
    const TextureOptions plain{
        .extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false};
    const Texture new_frame{*device, fresh.bytes, plain};
    const Texture so_far{*device, history.bytes, plain};
    const Texture depths{*device, depth.bytes, plain};
    const Image moves = moved_picture(*device, moved);
    const std::array views{new_frame.view(), so_far.view(), depths.view(), moves.view()};
    const ScreenSource source{*device, *layout, views, *sampler};
    const Image target{
        *device,
        {.extent = extent,
         .format = format,
         .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc}};
    const Buffer copy{*device, fresh.bytes.size() * (format == floats ? 2 : 1),
                      vk::BufferUsageFlagBits::eTransferDst};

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
          .loadOp = vk::AttachmentLoadOp::eDontCare,
          .storeOp = vk::AttachmentStoreOp::eStore,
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
    const std::span<const std::byte> bytes = copy.bytes();
    return {bytes.begin(), bytes.end()};
  }
};

// What a test needs to draw frames one after another through a History: a
// picture the frames are drawn to, a pass that copies a test's picture into
// it, and the history itself. All in plain 8-bit numbers.
struct Frames {
  static constexpr vk::Format format = vk::Format::eR8G8B8A8Unorm;

  const Device *device;
  vk::raii::Sampler sampler;
  vk::raii::DescriptorSetLayout one_picture;
  ScreenPass copy;
  Image fresh;
  // Standing in for the scene's depths: everything infinitely far away.
  Texture depth;
  // And for the picture of how far things moved.
  Image moved;
  History history;

  explicit Frames(const Device &gpu, const Moves &moves = {})
      : device{&gpu}, sampler{create_screen_sampler(gpu)},
        one_picture{create_screen_source_layout(gpu)},
        // The pass to the window, which with its usual settings copies a
        // picture as it is.
        copy{gpu,
             {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "display.spv"),
              .target_format = format,
              .source_layout = *one_picture,
              .constants_size = sizeof(DisplayConstants)}},
        fresh{
            gpu,
            {.extent = Picture::extent,
             .format = format,
             .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled}},
        depth{gpu,
              far_away().bytes,
              {.extent = Picture::extent, .colour_space = ColourSpace::Linear, .mipmaps = false}},
        moved{moved_picture(gpu, moves)},
        history{
            gpu,
            {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "history.spv"),
             .fresh = fresh.view(),
             .depth = depth.view(),
             .moved = moved.view(),
             .extent = Picture::extent,
             .format = format,
             .sampler = *sampler}} {}

  // One frame: `drawn` is what the scene would have drawn, and `back` where
  // its places were a frame ago. Returns what the history then shows.
  [[nodiscard]] Picture show(const Picture &drawn, float fresh_share = 0.1F, float spread = 1.0F,
                             const glm::mat4 &back = glm::mat4{1.0F}) {
    const vk::Extent2D extent = Picture::extent;
    const Texture picture{
        *device,
        drawn.bytes,
        {.extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false}};
    const ScreenSource source{*device, *one_picture, picture.view(), *sampler};
    const Buffer out{*device, drawn.bytes.size(), vk::BufferUsageFlagBits::eTransferDst};
    const DisplayConstants as_it_is = DisplayConstants::from(Display{.rounding_noise = 0.0F});

    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      const auto change_layout =
          [&](vk::Image image, vk::ImageLayout from, vk::ImageLayout to,
              vk::PipelineStageFlags2 stage_before, vk::AccessFlags2 access_before,
              vk::PipelineStageFlags2 stage_after, vk::AccessFlags2 access_after) {
            const vk::ImageMemoryBarrier2 barrier{
                .srcStageMask = stage_before,
                .srcAccessMask = access_before,
                .dstStageMask = stage_after,
                .dstAccessMask = access_after,
                .oldLayout = from,
                .newLayout = to,
                .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                .image = image,
                .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                                     .levelCount = 1,
                                     .layerCount = 1},
            };
            commands.pipelineBarrier2(
                vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
          };
      // The scene's pass, standing in: the picture copied to where frames go.
      change_layout(
          fresh.handle(), vk::ImageLayout::eUndefined, vk::ImageLayout::eColorAttachmentOptimal,
          vk::PipelineStageFlagBits2::eFragmentShader, vk::AccessFlagBits2::eShaderSampledRead,
          vk::PipelineStageFlagBits2::eColorAttachmentOutput,
          vk::AccessFlagBits2::eColorAttachmentWrite);
      const vk::RenderingAttachmentInfo attachment{
          .imageView = fresh.view(),
          .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
          .loadOp = vk::AttachmentLoadOp::eDontCare,
          .storeOp = vk::AttachmentStoreOp::eStore,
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
      copy.draw(commands, source, std::as_bytes(std::span{&as_it_is, 1}));
      commands.endRendering();
      change_layout(fresh.handle(), vk::ImageLayout::eColorAttachmentOptimal,
                    vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::AccessFlagBits2::eColorAttachmentWrite,
                    vk::PipelineStageFlagBits2::eFragmentShader,
                    vk::AccessFlagBits2::eShaderSampledRead);

      const Image &shown = history.picture(history.mix(commands, fresh_share, spread, back));

      // Copied out for the test to read, and put back as the history left it.
      change_layout(shown.handle(), vk::ImageLayout::eShaderReadOnlyOptimal,
                    vk::ImageLayout::eTransferSrcOptimal,
                    vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                    vk::AccessFlagBits2::eColorAttachmentWrite, vk::PipelineStageFlagBits2::eCopy,
                    vk::AccessFlagBits2::eTransferRead);
      commands.copyImageToBuffer(
          shown.handle(), vk::ImageLayout::eTransferSrcOptimal, out.handle(),
          vk::BufferImageCopy{
              .imageSubresource = {.aspectMask = vk::ImageAspectFlagBits::eColor, .layerCount = 1},
              .imageExtent = {.width = extent.width, .height = extent.height, .depth = 1},
          });
      change_layout(shown.handle(), vk::ImageLayout::eTransferSrcOptimal,
                    vk::ImageLayout::eShaderReadOnlyOptimal, vk::PipelineStageFlagBits2::eCopy,
                    vk::AccessFlagBits2::eTransferRead, vk::PipelineStageFlagBits2::eFragmentShader,
                    vk::AccessFlagBits2::eShaderSampledRead);
    });
    Picture arrived;
    const std::span<const std::byte> bytes = out.bytes();
    arrived.bytes.assign(bytes.begin(), bytes.end());
    return arrived;
  }
};

// The pixels of the edge picture that the tests look at, in row 1, which has
// a row above it and one below. Column 3 is the first white one: of the nine
// pixels round it three are black and six white. Column 2 is the last black
// one, with six black and three white. Column 5 is the picture's right edge,
// where every one of the nine is white.
constexpr std::uint32_t row = 1;
constexpr std::uint32_t white_by_the_edge = 3;
constexpr std::uint32_t black_by_the_edge = 2;
constexpr std::uint32_t white_all_round = 5;

} // namespace

TEST_CASE("The history pass's settings are laid out as its shader reads them", "[gfx][history]") {
  STATIC_CHECK(sizeof(HistoryConstants) == 18 * sizeof(float));
  STATIC_CHECK(offsetof(HistoryConstants, back) == 0);
  STATIC_CHECK(offsetof(HistoryConstants, fresh_share) == 16 * sizeof(float));
  STATIC_CHECK(offsetof(HistoryConstants, spread) == 17 * sizeof(float));
  STATIC_CHECK(history_pictures == 4);
  // Unless told otherwise nothing has moved.
  CHECK(HistoryConstants{}.back == glm::mat4{1.0F});
  // Unless told otherwise the pass shows the new frame alone.
  CHECK(HistoryConstants{}.fresh_share == 1.0F);
}

TEST_CASE("A full-screen pass needs something to read", "[gfx][history][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  CHECK_THROWS_WITH(create_screen_source_layout(*device, 0), ContainsSubstring("at least one"));
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device, 2);
  const vk::raii::Sampler sampler = create_screen_sampler(*device);
  CHECK_THROWS_WITH((ScreenSource{*device, *layout, std::span<const vk::ImageView>{}, *sampler}),
                    ContainsSubstring("at least one"));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("With no share for the history, the new frame is shown as it is", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  // Colours of every sort, each pixel different from the ones round it.
  Picture fresh;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      fresh.set(across, down,
                {static_cast<int>(across * 51), static_cast<int>(down * 85),
                 static_cast<int>(255 - across * 40 - down * 10), 255});
    }
  }
  const Picture history = Picture::of({255, 0, 255, 255});
  const Picture arrived = mixer.mix(fresh, history, {.fresh_share = 1.0F, .spread = 1.0F});
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      CAPTURE(across, down);
      CHECK(close(arrived.at(across, down), fresh.at(across, down)));
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A history the same as the new frame leaves it as it is", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  Picture fresh;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      fresh.set(across, down,
                {static_cast<int>(255 - across * 51), static_cast<int>(40 + down * 60),
                 static_cast<int>(across * 30 + down * 25), 255});
    }
  }
  // A spread so wide that nothing is pulled in: what is tested is that a
  // colour comes back from being squeezed, split, mixed with itself, put
  // together and let out again.
  const Picture arrived = mixer.mix(fresh, fresh, {.fresh_share = 0.1F, .spread = 100.0F});
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      CAPTURE(across, down);
      CHECK(close(arrived.at(across, down), fresh.at(across, down)));
    }
  }
}

TEST_CASE("A history unlike a flat neighbourhood is refused", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  // Nine pixels all the same spread no way at all, so the history is pulled
  // all the way to them, and a tenth of the new frame mixed with nine tenths
  // of the same is the new frame.
  const Picture arrived =
      mixer.mix(Picture::of({102, 102, 102, 255}), Picture::of({204, 30, 90, 255}),
                {.fresh_share = 0.1F, .spread = 1.0F});
  CHECK(close(arrived.at(2, 1), {102, 102, 102, 255}));
  CHECK(close(arrived.at(0, 0), {102, 102, 102, 255}));
  // The same where an edge is somewhere else in the picture, and at the
  // picture's own edge, where the pixels beyond it count as the edge's.
  const Picture by_an_edge = mixer.mix(Picture::edge(), Picture::of({0, 0, 0, 255}),
                                       {.fresh_share = 0.1F, .spread = 1.0F});
  CHECK(close(by_an_edge.at(white_all_round, row), {255, 255, 255, 255}));
  CHECK(close(by_an_edge.at(white_all_round, 0), {255, 255, 255, 255}));
  CHECK(close(by_an_edge.at(0, 3), {0, 0, 0, 255}));
}

TEST_CASE("A history within its neighbourhood's spread is mixed in, squeezed", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  // Light is squeezed to light / (1 + light) before anything else: white, 1,
  // to 1/2, and black stays 0. By the edge, six of the nine pixels are white:
  //     mean      = 6 x 1/2 / 9             = 1/3
  //     variance  = 6 x 1/4 / 9 - (1/3)^2   = 1/18
  //     deviation = root of that            = 0.2357
  // so the history may be from 0.0976 to 0.5690. A grey of 102, which is 0.4,
  // squeezes to 0.4 / 1.4 = 0.2857 and is inside. Nine tenths of it and a
  // tenth of white's 1/2 is 0.3071, which let out is 0.3071 / (1 - 0.3071) =
  // 0.4433: 113 of 255. (Mixed without squeezing it would be 0.46: 117.)
  const Picture arrived = mixer.mix(Picture::edge(), Picture::of({102, 102, 102, 255}),
                                    {.fresh_share = 0.1F, .spread = 1.0F});
  CHECK(close(arrived.at(white_by_the_edge, row), {113, 113, 113, 255}));
}

TEST_CASE("A history outside its neighbourhood's spread is pulled in to it", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture black = Picture::of({0, 0, 0, 255});
  const Picture white = Picture::of({255, 255, 255, 255});

  // The white pixel by the edge (see the test above): the history may be no
  // darker than 1/3 - 0.2357 = 0.0976. A black history is pulled up to that.
  // Nine tenths of it and a tenth of 1/2 is 0.1379; let out, 0.1599: 41.
  CHECK(close(mixer.mix(Picture::edge(), black, {.fresh_share = 0.1F, .spread = 1.0F})
                  .at(white_by_the_edge, row),
              {41, 41, 41, 255}));
  // The same with the edge running across the picture: row 2 is the first
  // white one, and of the nine pixels round one in it the three above are
  // black. The pixels above and below count as much as those to the sides.
  CHECK(close(
      mixer.mix(Picture::edge_across(), black, {.fresh_share = 0.1F, .spread = 1.0F}).at(3, 2),
      {41, 41, 41, 255}));
  // Allowed twice the deviation, down to 1/3 - 0.4714, which is below
  // nothing, black is let be: a tenth of 1/2 is 0.05; let out, 0.0526: 13.
  CHECK(close(mixer.mix(Picture::edge(), black, {.fresh_share = 0.1F, .spread = 2.0F})
                  .at(white_by_the_edge, row),
              {13, 13, 13, 255}));

  // The black pixel by the edge: three of its nine are white, so the mean is
  // 3 x 1/2 / 9 = 1/6, the variance 3 x 1/4 / 9 - (1/6)^2 = 1/18 again, and
  // the history may be no brighter than 1/6 + 0.2357 = 0.4024. A white
  // history, 1/2 squeezed, is pulled down to that. Nine tenths of it and a
  // tenth of black is 0.3621; let out, 0.5677: 145.
  CHECK(close(mixer.mix(Picture::edge(), white, {.fresh_share = 0.1F, .spread = 1.0F})
                  .at(black_by_the_edge, row),
              {145, 145, 145, 255}));
  // Only the pixels that touch count. With one white column, column 3, in a
  // black picture, a black pixel next to it has three white among its nine
  // and is as the one above: 145. A black pixel two columns away has none,
  // so its neighbourhood is flat and the white history is refused: black.
  Picture stripe = black;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    stripe.set(3, down, {255, 255, 255, 255});
  }
  const Picture striped = mixer.mix(stripe, white, {.fresh_share = 0.1F, .spread = 1.0F});
  CHECK(close(striped.at(2, row), {145, 145, 145, 255}));
  CHECK(close(striped.at(4, row), {145, 145, 145, 255}));
  CHECK(close(striped.at(1, row), {0, 0, 0, 255}));
  CHECK(close(striped.at(5, row), {0, 0, 0, 255}));
  // Allowed twice the deviation, up to 0.6381, white's 1/2 is let be: nine
  // tenths of it is 0.45; let out, 0.8182: 209.
  CHECK(close(mixer.mix(Picture::edge(), white, {.fresh_share = 0.1F, .spread = 2.0F})
                  .at(black_by_the_edge, row),
              {209, 209, 209, 255}));
}

TEST_CASE("A history of the wrong colour loses its colour", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  // The edge picture is all greys, so round any pixel the two differences of
  // colour are nothing and spread no way: whatever colour the history has is
  // pulled to none. Its brightness is kept if that is in range. Red squeezes
  // to (1/2, 0, 0), whose brightness is a quarter of the red: 0.125, inside
  // 0.0976 to 0.5690 at the white pixel by the edge. So the history counts
  // as a grey of 0.125. Nine tenths of it and a tenth of 1/2 is 0.1625; let
  // out, 0.1940: 49, the same in red, green and blue. (Held to the range of
  // red, green and blue each, it would have stayed red.)
  const Picture arrived = mixer.mix(Picture::edge(), Picture::of({255, 0, 0, 255}),
                                    {.fresh_share = 0.1F, .spread = 1.0F});
  CHECK(close(arrived.at(white_by_the_edge, row), {49, 49, 49, 255}));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Colours pulled in to their ranges never make less than no light", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  // Drawn to floats, which can hold a number below nothing as bytes cannot.
  const Mixer mixer{*device, Mixer::floats};
  // A red picture with one green pixel, and the red pixel beside it. Squeezed,
  // red is (1/2, 0, 0) and green (0, 1/2, 0); as brightness and the two
  // differences of colour, red is (0.125, 0.25, -0.125) and green
  // (0.25, 0, 0.25). Of the nine pixels eight are red:
  //     means       0.1389   0.2222  -0.0833
  //     deviations  0.0393   0.0786   0.1179
  // A black history is pulled up to 0.0996 in brightness and 0.1437 in the
  // first difference, and is in range in the second: (0.0996, 0.1437, 0).
  // Nine tenths of that and a tenth of red is (0.1021, 0.1543, -0.0125),
  // which put together is red 0.2689, green 0.0896 and blue -0.0396: less
  // than none. Blue is held at nothing, and the colour let out, by dividing
  // by 1 - 0.2689, is (0.3679, 0.1226, 0).
  Picture fresh = Picture::of({255, 0, 0, 255});
  fresh.set(3, row, {0, 255, 0, 255});
  const std::array<float, 3> light = mixer.mix_at(fresh, Picture::of({0, 0, 0, 255}),
                                                  {.fresh_share = 0.1F, .spread = 1.0F}, 2, row);
  CHECK(std::abs(light[0] - 0.3679F) < 2e-3F);
  CHECK(std::abs(light[1] - 0.1226F) < 2e-3F);
  CHECK(light[2] == 0.0F);
  // With the whole share its own, the new frame arrives exactly as drawn.
  const std::array<float, 3> alone = mixer.mix_at(fresh, Picture::of({0, 0, 0, 255}),
                                                  {.fresh_share = 1.0F, .spread = 1.0F}, 3, row);
  CHECK(alone == std::array{0.0F, 1.0F, 0.0F});
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The first frame is shown alone, and the ones after are mixed into it",
          "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  Frames frames{*device};
  const Picture black = Picture::of({0, 0, 0, 255});
  const Picture edge = Picture::edge();

  // Nothing has been drawn, so there is nothing to mix the first frame into:
  // it is shown as it is, whatever was in the memory the history was given.
  CHECK_FALSE(frames.history.remembers());
  const Picture first = frames.show(black);
  CHECK(frames.history.remembers());
  for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
    CAPTURE(across);
    CHECK(close(first.at(across, row), {0, 0, 0, 255}));
  }

  // The second frame has an edge, and its history is the black first frame.
  // At the white pixel by the edge a black history is pulled up to 0.0976
  // and mixed: 41, as worked out in the test of the pass above. At the black
  // pixel beside it black is in range and stays black.
  const Picture second = frames.show(edge);
  CHECK(close(second.at(white_by_the_edge, row), {41, 41, 41, 255}));
  CHECK(close(second.at(black_by_the_edge, row), {0, 0, 0, 255}));

  // The third frame's history is the second's result, not the first frame.
  // 41 of 255 is 0.1608, which squeezes to 0.1608 / 1.1608 = 0.1385: inside
  // 0.0976 to 0.5690, so it is kept. Nine tenths of it and a tenth of
  // white's 1/2 is 0.1747; let out, 0.2116: 54. (Read from the first frame
  // again, it would be 41 again.)
  const Picture third = frames.show(edge);
  CHECK(close(third.at(white_by_the_edge, row), {54, 54, 54, 255}));
  // And the fourth's is the third's: 54 is 0.2118, squeezed 0.1748; nine
  // tenths and a tenth of 1/2 is 0.2073; let out, 0.2615: 67.
  const Picture fourth = frames.show(edge);
  CHECK(close(fourth.at(white_by_the_edge, row), {67, 67, 67, 255}));

  // The share and the spread asked for are the ones used. Starting again
  // from black, with twice the spread the black history is let be, as in the
  // test of the pass: 13. And with half the mix the new frame's, black
  // pulled up to 0.0976 and white's 1/2 come to 0.2988; let out, 0.4261: 109.
  frames.history.forget();
  static_cast<void>(frames.show(black));
  CHECK(close(frames.show(edge, 0.1F, 2.0F).at(white_by_the_edge, row), {13, 13, 13, 255}));
  frames.history.forget();
  static_cast<void>(frames.show(black));
  CHECK(close(frames.show(edge, 0.5F, 1.0F).at(white_by_the_edge, row), {109, 109, 109, 255}));
  CHECK(device->validation_message_count() == 0);
}

namespace {

// For the tests of where the history is read from. A new frame of greys with
// no two neighbours alike, so that round every pixel there is a spread; a
// history of greys in which every pixel says where it is, 40 a column and 10
// a row; and settings under which what arrives is the history as it was
// read, to within a step: a thousandth of the new frame, and a spread so
// wide that nothing is pulled in.
Picture varied() {
  Picture picture;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      const int grey = static_cast<int>((across * 37 + down * 91) % 157 + 40);
      picture.set(across, down, {grey, grey, grey, 255});
    }
  }
  return picture;
}
int numbered_at(std::uint32_t across, std::uint32_t down) {
  return static_cast<int>(across * 40 + down * 10);
}
Picture numbered() {
  Picture picture;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      const int grey = numbered_at(across, down);
      picture.set(across, down, {grey, grey, grey, 255});
    }
  }
  return picture;
}
Pixel grey(int value) {
  return {value, value, value, 255};
}
constexpr float nearly_all_history = 0.001F;
constexpr float nothing_pulled_in = 1000.0F;
// The matrix that moves every place by so many pixels across and down. The
// picture is 2 wide and 2 high to a matrix, from -1 to 1, so a pixel is a
// sixth of 2 across and a quarter of 2 down.
glm::mat4 moved_by(float across, float down) {
  glm::mat4 back{1.0F};
  back[3][0] = across * 2.0F / static_cast<float>(Picture::extent.width);
  back[3][1] = down * 2.0F / static_cast<float>(Picture::extent.height);
  return back;
}

} // namespace

TEST_CASE("The history is read from where each place was a frame ago", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  // Every place was one pixel further to the right: what is at column 2 now
  // was drawn at column 3 then, and that is the history it is mixed into.
  // What is in the last column now was off the picture's edge then, has no
  // history, and arrives as the new frame drew it.
  const Picture across = mixer.mix(fresh, numbered(),
                                   {.back = moved_by(1.0F, 0.0F),
                                    .fresh_share = nearly_all_history,
                                    .spread = nothing_pulled_in});
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
      CAPTURE(column, down);
      if (column + 1 < Picture::extent.width) {
        CHECK(close(across.at(column, down), grey(numbered_at(column + 1, down))));
      } else {
        CHECK(close(across.at(column, down), fresh.at(column, down)));
      }
    }
  }
  // A matrix's fourth row is what the other three are divided by. Twice the
  // matrix that changes nothing still changes nothing: every place comes out
  // twice as far across and down, and is halved again.
  const Picture doubled = mixer.mix(
      fresh, numbered(),
      {.back = glm::mat4{2.0F}, .fresh_share = nearly_all_history, .spread = nothing_pulled_in});
  for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(doubled.at(column, row), grey(numbered_at(column, row))));
  }
  // A matrix measures across from the picture's middle, from -1 at the left
  // edge to 1 at the right, so the middle of column 2 is at -1/6 and of
  // column 3 at 1/6. One that makes every place three times as far from the
  // middle, as if the last frame had been drawn closer up, puts them at -1/2
  // and 1/2: the middles of columns 1 and 4.
  glm::mat4 closer{1.0F};
  closer[0][0] = 3.0F;
  const Picture spread_out =
      mixer.mix(fresh, numbered(),
                {.back = closer, .fresh_share = nearly_all_history, .spread = nothing_pulled_in});
  CHECK(close(spread_out.at(2, row), grey(numbered_at(1, row))));
  CHECK(close(spread_out.at(3, row), grey(numbered_at(4, row))));
  // And one pixel further down: row 1 is mixed into the history's row 2, and
  // the last row has none.
  const Picture downwards = mixer.mix(fresh, numbered(),
                                      {.back = moved_by(0.0F, 1.0F),
                                       .fresh_share = nearly_all_history,
                                       .spread = nothing_pulled_in});
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
      CAPTURE(column, down);
      if (down + 1 < Picture::extent.height) {
        CHECK(close(downwards.at(column, down), grey(numbered_at(column, down + 1))));
      } else {
        CHECK(close(downwards.at(column, down), fresh.at(column, down)));
      }
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("With nothing moved, a pixel's history is that pixel's and no other's",
          "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  // Drawn to floats, which show a hundred-thousandth as bytes do not.
  const Mixer mixer{*device, Mixer::floats};
  // Two black pixels side by side in the history, with white to the left of
  // the one and to the right of the other, and black in the new frame too.
  // Read exactly, black mixed into black is nothing at all. Read a little to
  // either side, the curve lets in that much of a white neighbour, and one
  // of the two is not quite black.
  //
  // In a picture this small and no brighter than white, this shows a place
  // out by a ten-thousandth of a pixel, not the millionths that rounding
  // costs: those matter in a picture thousands of pixels wide beside light
  // thousands of times white, which these tests cannot make. The shader's
  // arithmetic is arranged to be exact for that; this checks it stays near.
  Picture history = Picture::of({255, 255, 255, 255});
  Picture fresh = varied();
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (const std::uint32_t across : {2U, 3U}) {
      history.set(across, down, {0, 0, 0, 255});
      fresh.set(across, down, {0, 0, 0, 255});
    }
  }
  const HistoryConstants constants{.fresh_share = nearly_all_history, .spread = nothing_pulled_in};
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    CAPTURE(down);
    CHECK(mixer.mix_at(fresh, history, constants, 2, down) == std::array{0.0F, 0.0F, 0.0F});
    CHECK(mixer.mix_at(fresh, history, constants, 3, down) == std::array{0.0F, 0.0F, 0.0F});
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("Between its pixels the history is read through a curve, not blended evenly",
          "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  // A history of dark grey, 16, on the left three columns and light grey,
  // 240, on the right three, read half a pixel to the right of each pixel's
  // middle. Half way between two pixels the curve's weights are -1/16, 9/16,
  // 9/16 and -1/16, for the pixel before, the two either side and the one
  // after:
  //   column 0:  16, 16, 16, 16 (the edge's pixel counts again beyond it): 16
  //   column 1:  16, 16, 16, 240:  (-16 + 144 + 144 - 240) / 16    =   2
  //   column 2:  16, 16, 240, 240: (-16 + 144 + 2160 - 240) / 16   = 128
  //   column 3:  16, 240, 240, 240: (-16 + 2160 + 2160 - 240) / 16 = 254
  //   column 4:  all 240: 240
  // Blended evenly, columns 1 and 3 would be 16 and 240. The curve's dip
  // before the edge and its rise after are what keep an edge sharp when it
  // is read between pixels again and again.
  Picture history = Picture::of(grey(16));
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 3; across < Picture::extent.width; ++across) {
      history.set(across, down, grey(240));
    }
  }
  const Picture arrived = mixer.mix(varied(), history,
                                    {.back = moved_by(0.5F, 0.0F),
                                     .fresh_share = nearly_all_history,
                                     .spread = nothing_pulled_in});
  CHECK(close(arrived.at(0, row), grey(16)));
  CHECK(close(arrived.at(1, row), grey(2)));
  CHECK(close(arrived.at(2, row), grey(128)));
  CHECK(close(arrived.at(3, row), grey(254)));
  CHECK(close(arrived.at(4, row), grey(240)));
  // The same down the picture: rows 0 and 1 dark and rows 2 and 3 light, read
  // half a pixel below. Row 0 has the dark row above it (itself, counted
  // again), two dark and a light: 2 as column 1 was. Row 1 is 128.
  Picture rows = Picture::of(grey(16));
  for (std::uint32_t down = 2; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      rows.set(across, down, grey(240));
    }
  }
  const Picture below = mixer.mix(varied(), rows,
                                  {.back = moved_by(0.0F, 0.5F),
                                   .fresh_share = nearly_all_history,
                                   .spread = nothing_pulled_in});
  CHECK(close(below.at(2, 0), grey(2)));
  CHECK(close(below.at(2, 1), grey(128)));
  CHECK(close(below.at(2, 2), grey(254)));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("How far a place has moved goes by its depth, and by the nearest depth round it",
          "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  // A matrix that moves a place across by its depth: 5 pixels for a depth of
  // 1, at the camera, and not at all for a depth of 0, infinitely far away.
  // That is what a camera stepping sideways does.
  glm::mat4 by_depth{1.0F};
  by_depth[2][0] = 5.0F * 2.0F / static_cast<float>(Picture::extent.width);
  const HistoryConstants constants{
      .back = by_depth, .fresh_share = nearly_all_history, .spread = nothing_pulled_in};

  // Everything at a depth of 51 in 255, a fifth: one pixel, as in the test
  // above.
  const Picture level = mixer.mix(fresh, numbered(), constants, Picture::of({51, 0, 0, 255}));
  for (std::uint32_t column = 0; column + 1 < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(level.at(column, row), grey(numbered_at(column + 1, row))));
  }
  // Everything infinitely far away: nothing moves.
  const Picture distant = mixer.mix(fresh, numbered(), constants);
  for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(distant.at(column, row), grey(numbered_at(column, row))));
  }

  // The left three columns far away and the right three at a fifth. A pixel
  // goes by the nearest of five depths: its own and those two pixels off
  // towards each corner. For column 0 those are in columns 0 and 2, all far:
  // it has not moved. For columns 1 and 2 they reach columns 3 and 4, which
  // are near, so those two go with the near thing beside them and are read
  // one pixel along, though they are far themselves. So are columns 3 and 4.
  Picture depths = far_away();
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 3; across < Picture::extent.width; ++across) {
      depths.set(across, down, {51, 0, 0, 255});
    }
  }
  const Picture stepped = mixer.mix(fresh, numbered(), constants, depths);
  CHECK(close(stepped.at(0, row), grey(numbered_at(0, row))));
  CHECK(close(stepped.at(1, row), grey(numbered_at(2, row))));
  CHECK(close(stepped.at(2, row), grey(numbered_at(3, row))));
  CHECK(close(stepped.at(3, row), grey(numbered_at(4, row))));
  CHECK(close(stepped.at(4, row), grey(numbered_at(5, row))));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A place that was behind the camera, or nowhere, has no history", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  // A matrix's fourth row gives how far in front of the last frame's camera
  // a place was, and the rest is divided by it. With every sign turned over
  // the division comes to the same places as if nothing had moved, but the
  // distance is less than nothing: behind the camera. The new frame arrives
  // as it was drawn.
  const Picture behind = mixer.mix(
      fresh, numbered(),
      {.back = glm::mat4{-1.0F}, .fresh_share = nearly_all_history, .spread = nothing_pulled_in});
  // And with a matrix that is not numbers at all, as the inverse of a view
  // with no size would be.
  const Picture nowhere = mixer.mix(fresh, numbered(),
                                    {.back = glm::mat4{std::numeric_limits<float>::quiet_NaN()},
                                     .fresh_share = nearly_all_history,
                                     .spread = nothing_pulled_in});
  // And with one whose fourth row is a number without end. Everything
  // divided by that is nothing, which taken at its word is the middle of the
  // picture, a place with a history like any other.
  glm::mat4 endless{1.0F};
  endless[3][3] = std::numeric_limits<float>::infinity();
  const Picture without_end =
      mixer.mix(fresh, numbered(),
                {.back = endless, .fresh_share = nearly_all_history, .spread = nothing_pulled_in});
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      CAPTURE(across, down);
      CHECK(behind.at(across, down) == fresh.at(across, down));
      CHECK(nowhere.at(across, down) == fresh.at(across, down));
      CHECK(without_end.at(across, down) == fresh.at(across, down));
    }
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A thing that moved by itself is read from where it was", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  const HistoryConstants still{.fresh_share = nearly_all_history, .spread = nothing_pulled_in};
  // Every place was half the picture, 3 pixels, further right: column 0 is
  // mixed into the history's column 3, and columns 3 on were off the edge.
  const Picture across = mixer.mix(fresh, numbered(), still, far_away(), Moves::all({0.5F, 0.0F}));
  // A quarter down is a pixel: the last row has no history.
  const Picture down = mixer.mix(fresh, numbered(), still, far_away(), Moves::all({0.0F, 0.25F}));
  for (std::uint32_t row_at = 0; row_at < Picture::extent.height; ++row_at) {
    for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
      CAPTURE(column, row_at);
      CHECK(close(across.at(column, row_at), column + 3 < Picture::extent.width
                                                 ? grey(numbered_at(column + 3, row_at))
                                                 : fresh.at(column, row_at)));
      CHECK(close(down.at(column, row_at), row_at + 1 < Picture::extent.height
                                               ? grey(numbered_at(column, row_at + 1))
                                               : fresh.at(column, row_at)));
    }
  }
  // The thing's own moving is added to the camera's: a camera that says one
  // pixel right and a thing that went half the picture back, 3 to the left,
  // come to 2 to the left. Column 2 is mixed into column 0.
  const Picture both = mixer.mix(fresh, numbered(),
                                 {.back = moved_by(1.0F, 0.0F),
                                  .fresh_share = nearly_all_history,
                                  .spread = nothing_pulled_in},
                                 far_away(), Moves::all({-0.5F, 0.0F}));
  for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(both.at(column, row),
                column >= 2 ? grey(numbered_at(column - 2, row)) : fresh.at(column, row)));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("How far a thing moved is read where the nearest depth is", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  // A near thing in the right three columns, which moved by itself a pixel
  // down; the far left three did not. As in the test of depths above, a
  // pixel goes by the nearest of five depths, and columns 1 and 2 find the
  // near thing two pixels off: its edge goes with it, and is read a row
  // down. Column 0 is not.
  Picture depths = far_away();
  Moves moves;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 3; across < Picture::extent.width; ++across) {
      depths.set(across, down, {51, 0, 0, 255});
      moves.set(across, down, {0.0F, 0.25F});
    }
  }
  const Picture edge =
      mixer.mix(fresh, numbered(), {.fresh_share = nearly_all_history, .spread = nothing_pulled_in},
                depths, moves);
  CHECK(close(edge.at(0, row), grey(numbered_at(0, row))));
  for (std::uint32_t column = 1; column < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(edge.at(column, row), grey(numbered_at(column, row + 1))));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A thing that was behind the camera has no history", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  const Mixer mixer{*device};
  const Picture fresh = varied();
  // What the pass that draws how far things moved writes for such a place,
  // in one column and then everywhere.
  Moves one_column;
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    one_column.set(0, down, glm::vec2{not_in_view});
  }
  const HistoryConstants still{.fresh_share = nearly_all_history, .spread = nothing_pulled_in};
  const Picture some = mixer.mix(fresh, numbered(), still, far_away(), one_column);
  const Picture all =
      mixer.mix(fresh, numbered(), still, far_away(), Moves::all(glm::vec2{not_in_view}));
  for (std::uint32_t down = 0; down < Picture::extent.height; ++down) {
    for (std::uint32_t across = 0; across < Picture::extent.width; ++across) {
      CAPTURE(across, down);
      CHECK(all.at(across, down) == fresh.at(across, down));
      if (across == 0) {
        CHECK(some.at(across, down) == fresh.at(across, down));
      } else {
        CHECK(close(some.at(across, down), grey(numbered_at(across, down))));
      }
    }
  }
  // It is further than a picture the size of the largest screens is wide.
  CHECK(not_in_view > 16384.0F);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A history reads how far things moved from the picture it was given", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  Frames frames{*device, Moves::all({0.0F, 0.25F})};
  CHECK(frames.show(numbered()).at(2, row) == grey(numbered_at(2, row)));
  // Everything moved a pixel down by itself: the second frame is mixed into
  // the first's next row.
  const Picture second = frames.show(varied(), nearly_all_history, nothing_pulled_in);
  for (std::uint32_t column = 0; column < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(second.at(column, row), grey(numbered_at(column, row + 1))));
  }
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A history is told where the camera was with each frame", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  Frames frames{*device};
  // The first frame is shown alone and becomes the history. The second says
  // that every place was one pixel further right: it is mixed into the first
  // frame's next column.
  CHECK(frames.show(numbered()).at(2, row) == grey(numbered_at(2, row)));
  const Picture second =
      frames.show(varied(), nearly_all_history, nothing_pulled_in, moved_by(1.0F, 0.0F));
  for (std::uint32_t column = 0; column + 1 < Picture::extent.width; ++column) {
    CAPTURE(column);
    CHECK(close(second.at(column, row), grey(numbered_at(column + 1, row))));
  }
  // Said nothing, it takes nothing to have moved.
  const Picture third = frames.show(varied(), nearly_all_history, nothing_pulled_in);
  CHECK(close(third.at(1, row), second.at(1, row)));
  // It reads the depths it was given, which here are all infinitely far
  // away: a matrix that moves a place across by 5 pixels for a depth of 1
  // moves nothing. (Read from the new frame's picture by mistake, the depths
  // would be a half or so, and the places two pixels off.)
  glm::mat4 by_depth{1.0F};
  by_depth[2][0] = 5.0F * 2.0F / static_cast<float>(Picture::extent.width);
  const Picture fourth = frames.show(varied(), nearly_all_history, nothing_pulled_in, by_depth);
  CHECK(close(fourth.at(1, row), third.at(1, row)));
  CHECK(close(fourth.at(3, row), third.at(3, row)));
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("The matrix back to the last frame takes each place to where it was", "[gfx][history]") {
  // A camera's view and projection, written out: it looks down -z from
  // `across` metres along x, sees 45 degrees either side, and gives depth as
  // a tenth of a metre over the distance. (glm's matrices are [column][row].)
  const auto camera_at = [](float across) {
    glm::mat4 view{0.0F};
    view[0][0] = 1.0F; // clip.x = x - across
    view[3][0] = -across;
    view[1][1] = -1.0F; // clip.y = -y: up in the world is up the screen
    view[3][2] = 0.1F;  // clip.z = 0.1
    view[2][3] = -1.0F; // clip.w = -z, the distance in front
    return view;
  };
  const glm::mat4 before = camera_at(0.0F);
  const glm::mat4 now = camera_at(1.0F);
  const glm::mat4 back = back_to(before, now);

  // A place 4 metres in front of where the camera started and 1 to the
  // right, 2 up. Then it was drawn at 1/4 across, with a depth of 0.1/4. Now
  // the camera has stepped 1 metre right and it is dead ahead: 0 across, the
  // same height on the screen and the same depth. The matrix takes the one
  // to the other.
  const glm::vec4 was = back * glm::vec4{0.0F, -0.5F, 0.025F, 1.0F};
  CHECK(std::abs(was.x / was.w - 0.25F) < 1e-6F);
  CHECK(std::abs(was.y / was.w + 0.5F) < 1e-6F);
  CHECK(std::abs(was.z / was.w - 0.025F) < 1e-6F);
  CHECK(was.w > 0.0F);
  // A place at the same spot on the screen but 40 metres away has moved a
  // tenth as far: it was at 1/40 across.
  const glm::vec4 far_was = back * glm::vec4{0.0F, -0.5F, 0.0025F, 1.0F};
  CHECK(std::abs(far_was.x / far_was.w - 0.025F) < 1e-6F);
  // And one infinitely far away, at a depth of nothing, has not moved.
  const glm::vec4 sky_was = back * glm::vec4{0.3F, 0.1F, 0.0F, 1.0F};
  CHECK(std::abs(sky_was.x / sky_was.w - 0.3F) < 1e-6F);
  CHECK(std::abs(sky_was.y / sky_was.w - 0.1F) < 1e-6F);

  // The same view twice is exactly the matrix that changes nothing, whatever
  // the view: here one of awkward numbers, whose inverse times itself comes
  // out, in arithmetic, a few parts in a hundred million billion from it.
  CHECK(back_to(now, now) == glm::mat4{1.0F});
  const glm::mat4 awkward{0.83F, 0.31F,  -0.17F, 0.07F,  -0.29F, 1.13F, 0.41F,  -0.23F,
                          0.19F, -0.37F, 0.97F,  -1.01F, 2.71F,  -1.9F, 0.123F, 3.3F};
  CHECK(back_to(awkward, awkward) == glm::mat4{1.0F});
  // A view that cannot be turned back gives nothing the pass would use: it
  // asks for numbers ("A place that was behind the camera...").
  const glm::mat4 no_view = back_to(before, glm::mat4{0.0F});
  for (int column = 0; column < 4; ++column) {
    for (int part = 0; part < 4; ++part) {
      CAPTURE(column, part);
      CHECK_FALSE(std::isfinite(no_view[column][part]));
    }
  }
}

TEST_CASE("A history told to forget starts again from the next frame", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  Frames frames{*device};
  CHECK(close(frames.show(Picture::of({0, 0, 0, 255})).at(2, row), {0, 0, 0, 255}));
  frames.history.forget();
  CHECK_FALSE(frames.history.remembers());
  // Mixed into the black frame, the white pixel by the edge would be 41.
  const Picture shown = frames.show(Picture::edge());
  CHECK(close(shown.at(white_by_the_edge, row), {255, 255, 255, 255}));
  CHECK(close(shown.at(black_by_the_edge, row), {0, 0, 0, 255}));
  CHECK(frames.history.remembers());
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A history refuses a share or a spread that means nothing", "[gfx][history]") {
  const auto device = open_device({.validation = Validation::Required});
  Frames frames{*device};
  const auto mixing = [&](float fresh_share, float spread) {
    run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
      static_cast<void>(frames.history.mix(commands, fresh_share, spread));
    });
  };
  const float not_a_number = std::numeric_limits<float>::quiet_NaN();
  CHECK_THROWS_WITH(mixing(0.0F, 1.0F), ContainsSubstring("more than 0 and at most 1"));
  CHECK_THROWS_WITH(mixing(1.5F, 1.0F), ContainsSubstring("more than 0 and at most 1"));
  CHECK_THROWS_WITH(mixing(not_a_number, 1.0F), ContainsSubstring("more than 0 and at most 1"));
  CHECK_THROWS_WITH(mixing(0.1F, -1.0F), ContainsSubstring("not below 0"));
  CHECK_THROWS_WITH(mixing(0.1F, not_a_number), ContainsSubstring("not below 0"));
  CHECK_THROWS_WITH(mixing(0.1F, std::numeric_limits<float>::infinity()),
                    ContainsSubstring("not below 0"));
  // The same check by itself, as the renderer makes it before a frame begins.
  CHECK_THROWS_WITH(check_mix(0.0F, 1.0F), ContainsSubstring("more than 0 and at most 1"));
  CHECK_THROWS_WITH(check_mix(0.1F, -1.0F), ContainsSubstring("not below 0"));
  CHECK_NOTHROW(check_mix(1.0F, 0.0F));
  CHECK_NOTHROW(check_mix(0.1F, 1.0F));
  // Refused before anything was recorded or remembered.
  CHECK_FALSE(frames.history.remembers());
  CHECK(device->validation_message_count() == 0);
}
