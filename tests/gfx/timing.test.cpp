#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

namespace {

constexpr std::array all_passes{Pass::Shadows,    Pass::CloudShade, Pass::Sky,   Pass::SkyLight,
                                Pass::AirInFront, Pass::Scene,      Pass::Sea,   Pass::Movement,
                                Pass::Clouds,     Pass::History,    Pass::Window};

// Some work for the GPU, so that a pass takes some time: an image cleared
// over and over.
void some_work(const vk::raii::CommandBuffer &commands, const Image &image, int rounds) {
  // Each clear waits for the last to have written, or the two would write
  // the same pixels at once.
  const vk::MemoryBarrier2 one_after_another{
      .srcStageMask = vk::PipelineStageFlagBits2::eClear,
      .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
      .dstStageMask = vk::PipelineStageFlagBits2::eClear,
      .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
  };
  for (int round = 0; round < rounds; ++round) {
    if (round > 0) {
      commands.pipelineBarrier2(
          vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &one_after_another});
    }
    commands.clearColorImage(
        image.handle(), vk::ImageLayout::eGeneral,
        vk::ClearColorValue{std::array{0.5F, 0.5F, 0.5F, 1.0F}},
        vk::ImageSubresourceRange{
            .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = 1, .layerCount = 1});
  }
}

} // namespace

TEST_CASE("Every pass has a name to show", "[gfx][timing]") {
  STATIC_CHECK(pass_names.size() == pass_count);
  STATIC_CHECK(all_passes.size() == pass_count);
  STATIC_CHECK(static_cast<std::size_t>(Pass::Window) == pass_count - 1);
  // A pass added to the list with no name would show as an empty row, and
  // one put in the wrong place here would have another's times read as its.
  for (std::size_t pass = 0; pass < pass_count; ++pass) {
    CAPTURE(pass);
    CHECK_FALSE(pass_names.at(pass).empty());
    CHECK(all_passes.at(pass) == static_cast<Pass>(pass));
  }
}

TEST_CASE("A frame's passes are timed on the GPU and add up to the whole", "[gfx][timing]") {
  const auto device = open_device({.validation = Validation::Required});
  PassTimer timer{*device, 2};
  if (!timer.available()) {
    SKIP("This GPU cannot time its work.");
  }
  // Nothing has been timed yet in either slot.
  CHECK_FALSE(timer.read(0).has_value());
  CHECK_FALSE(timer.read(1).has_value());

  const Image image{
      *device,
      {.extent = {.width = 256, .height = 256},
       .format = vk::Format::eR8G8B8A8Unorm,
       // Sampled as well, only because an Image always has a view,
       // and a view needs one of the uses a view is for.
       .usage = vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled}};
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    const vk::ImageMemoryBarrier2 barrier{
        .dstStageMask = vk::PipelineStageFlagBits2::eClear,
        .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eGeneral,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image.handle(),
        .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                             .levelCount = 1,
                             .layerCount = 1},
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
    timer.begin(commands, 1);
    // Work in the scene's pass only; the others are passes a frame did
    // without.
    for (const Pass pass : all_passes) {
      if (pass == Pass::Scene) {
        some_work(commands, image, 50);
      }
      timer.end(commands, 1, pass);
    }
  });
  // Recorded and run, but not yet said to have been handed over: nothing.
  CHECK_FALSE(timer.read(1).has_value());
  timer.submitted(1);

  const std::optional<PassTimes> times = timer.read(1);
  REQUIRE(times.has_value());
  // (Copied out, with a stand-in that REQUIRE has ruled out, because
  // clang-tidy cannot see that REQUIRE has.)
  const PassTimes got = times.value_or(PassTimes{});
  // The other slot's row is its own, and still has nothing.
  CHECK_FALSE(timer.read(0).has_value());
  double sum = 0.0;
  for (std::size_t pass = 0; pass < pass_count; ++pass) {
    CAPTURE(pass, got.passes.at(pass));
    CHECK(got.passes.at(pass) >= 0.0);
    sum += got.passes.at(pass);
  }
  // Each pass is the time between one mark and the next, so the passes are
  // the whole, and the whole is less than a second: the units are right.
  CHECK(std::abs(sum - got.total) < 1e-9);
  CHECK(got.total > 0.0);
  CHECK(got.total < 1000.0);
  // Read again, the same.
  CHECK(timer.read(1).value_or(PassTimes{}).total == got.total);
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A frame whose times are not all written has none", "[gfx][timing]") {
  const auto device = open_device({.validation = Validation::Required});
  PassTimer timer{*device, 1};
  if (!timer.available()) {
    SKIP("This GPU cannot time its work.");
  }
  // Begun, and two passes ended: as a frame that failed part way and was
  // never handed over would leave it, had its row been cleared on the GPU.
  run_commands(*device, [&](const vk::raii::CommandBuffer &commands) {
    timer.begin(commands, 0);
    timer.end(commands, 0, Pass::Shadows);
    timer.end(commands, 0, Pass::Scene);
  });
  timer.submitted(0);
  CHECK_FALSE(timer.read(0).has_value());
}

TEST_CASE("A frame begun and never handed over has no times, old or new", "[gfx][timing]") {
  const auto device = open_device({.validation = Validation::Required});
  PassTimer timer{*device, 1};
  if (!timer.available()) {
    SKIP("This GPU cannot time its work.");
  }
  const auto whole_frame = [&](const vk::raii::CommandBuffer &commands) {
    timer.begin(commands, 0);
    for (const Pass pass : all_passes) {
      timer.end(commands, 0, pass);
    }
  };
  // A frame handed over and done: its times are there.
  run_commands(*device, whole_frame);
  timer.submitted(0);
  REQUIRE(timer.read(0).has_value());
  // The next frame in the slot is begun and then thrown away, as one that
  // fails while being recorded is. The row still holds the frame before's
  // times, which are not this frame's: nothing.
  {
    const vk::raii::CommandPool pool{
        device->handle(), vk::CommandPoolCreateInfo{.queueFamilyIndex = device->queue_family()}};
    vk::raii::CommandBuffers buffers{
        device->handle(),
        vk::CommandBufferAllocateInfo{.commandPool = *pool, .commandBufferCount = 1}};
    buffers[0].begin(vk::CommandBufferBeginInfo{});
    timer.begin(buffers[0], 0);
    buffers[0].end();
  }
  CHECK_FALSE(timer.read(0).has_value());
  CHECK(device->validation_message_count() == 0);
}
