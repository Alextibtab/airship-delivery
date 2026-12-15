#include <catch2/catch_test_macros.hpp>

import std;
import vulkan;
import airship.gfx;
import airship.tests.gpu;

using namespace airship::gfx;
using airship::tests::open_device;

TEST_CASE("A full-screen pass builds from the compiled display shader", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "display.spv");

  // No window is involved: the pass only needs to know the format of the image
  // it will draw to. The validation layers compare what the shader reads (one
  // picture with a sampler, at binding 0 of set 0) with the layout.
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device);
  const ScreenPass pass{
      *device,
      {.code = code, .target_format = vk::Format::eB8G8R8A8Srgb, .source_layout = *layout}};

  CHECK(pass.target_format() == vk::Format::eB8G8R8A8Srgb);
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
       .format = vk::Format::eR8G8B8A8Srgb,
       .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eSampled}};

  const ScreenSource source{*device, *layout, picture.view(), *sampler};

  CHECK(source.set() != vk::DescriptorSet{});
  CHECK(device->validation_message_count() == 0);
}

TEST_CASE("A full-screen pass copies a picture pixel for pixel", "[gfx][screen]") {
  const auto device = open_device({.validation = Validation::Required});
  const auto code = load_spirv(std::filesystem::path{AIRSHIP_SHADER_DIRECTORY} / "display.spv");
  const vk::raii::DescriptorSetLayout layout = create_screen_source_layout(*device);
  const vk::raii::Sampler sampler = create_screen_sampler(*device);

  // Every byte different, so that a copy that turns the picture over, mirrors
  // it or misses a corner cannot pass. The numbers are stored and read as they
  // are ("linear"), so that no conversion comes into it.
  const vk::Extent2D extent{.width = 5, .height = 3};
  std::vector<std::byte> pixels(static_cast<std::size_t>(extent.width) * extent.height * 4);
  for (std::size_t index = 0; index < pixels.size(); ++index) {
    pixels[index] = static_cast<std::byte>(index * 7 % 251);
  }
  const Texture picture{
      *device, pixels, {.extent = extent, .colour_space = ColourSpace::Linear, .mipmaps = false}};
  const ScreenSource source{*device, *layout, picture.view(), *sampler};

  const vk::Format format = vk::Format::eR8G8B8A8Unorm;
  const ScreenPass pass{*device, {.code = code, .target_format = format, .source_layout = *layout}};
  // Drawn to by the pass, then copied to a buffer the test can read.
  const Image target{
      *device,
      {.extent = extent,
       .format = format,
       .usage = vk::ImageUsageFlagBits::eColorAttachment | vk::ImageUsageFlagBits::eTransferSrc}};
  const Buffer copy{*device, pixels.size(), vk::BufferUsageFlagBits::eTransferDst};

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
    pass.draw(commands, source);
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

  CHECK(std::ranges::equal(copy.bytes(), pixels));
  CHECK(device->validation_message_count() == 0);
}
