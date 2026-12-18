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
      bytes.at((down * extent.width + across) * 4 + part) = static_cast<std::byte>(pixel.at(part));
    }
  }
  [[nodiscard]] Pixel at(std::uint32_t across, std::uint32_t down) const {
    Pixel pixel{};
    for (std::size_t part = 0; part < 4; ++part) {
      pixel.at(part) = std::to_integer<int>(bytes.at((down * extent.width + across) * 4 + part));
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
  const int exponent = (half >> 10) & 0x1F;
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

// What a test needs to draw through the history pass: the pass, reading two
// pictures and built to draw to plain 8-bit numbers unless told otherwise.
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
                            HistoryConstants constants) const {
    Picture arrived;
    arrived.bytes = draw(fresh, history, constants);
    return arrived;
  }

  // The same for a pass that draws to floats: red, green and blue of one
  // pixel, which may be more than 1 or less than 0.
  [[nodiscard]] std::array<float, 3> mix_at(const Picture &fresh, const Picture &history,
                                            HistoryConstants constants, std::uint32_t across,
                                            std::uint32_t down) const {
    const std::vector<std::byte> bytes = draw(fresh, history, constants);
    std::array<float, 3> light{};
    for (std::size_t part = 0; part < 3; ++part) {
      std::uint16_t half = 0;
      std::memcpy(&half, &bytes.at((down * Picture::extent.width + across) * 8 + part * 2),
                  sizeof(half));
      light.at(part) = from_half(half);
    }
    return light;
  }

  // The bytes that arrived, four a pixel or eight. The pictures read are
  // stored and read as they are ("linear").
  [[nodiscard]] std::vector<std::byte> draw(const Picture &fresh, const Picture &history,
                                            HistoryConstants constants) const {
    const vk::Extent2D extent = Picture::extent;
    const TextureOptions plain{
        .extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false};
    const Texture new_frame{*device, fresh.bytes, plain};
    const Texture so_far{*device, history.bytes, plain};
    const std::array views{new_frame.view(), so_far.view()};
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
  History history;

  explicit Frames(const Device &gpu)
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
        history{
            gpu,
            {.code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "history.spv"),
             .fresh = fresh.view(),
             .extent = Picture::extent,
             .format = format,
             .sampler = *sampler}} {}

  // One frame: `drawn` is what the scene would have drawn. Returns what the
  // history then shows.
  [[nodiscard]] Picture show(const Picture &drawn, float fresh_share = 0.1F, float spread = 1.0F) {
    const vk::Extent2D extent = Picture::extent;
    const Texture picture{
        *device,
        drawn.bytes,
        {.extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false}};
    const ScreenSource source{*device, *one_picture, picture.view(), *sampler};
    const Buffer out{*device, drawn.bytes.size(), vk::BufferUsageFlagBits::eTransferDst};
    const DisplayConstants as_it_is = DisplayConstants::from(Display{});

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

      const Image &shown = history.picture(history.mix(commands, fresh_share, spread));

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
  STATIC_CHECK(sizeof(HistoryConstants) == 2 * sizeof(float));
  STATIC_CHECK(offsetof(HistoryConstants, fresh_share) == 0);
  STATIC_CHECK(offsetof(HistoryConstants, spread) == sizeof(float));
  STATIC_CHECK(history_pictures == 2);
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
