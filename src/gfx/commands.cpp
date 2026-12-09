module airship.gfx;

import std;
import vulkan;

namespace airship::gfx {

void run_commands(const Device &device,
                  const std::function<void(const vk::raii::CommandBuffer &)> &record) {
  try {
    const vk::raii::Device &handle = device.handle();
    // Command buffers are allocated from a pool. "Transient" tells the driver
    // this one is short-lived, which lets it use a cheaper allocator.
    const vk::raii::CommandPool pool{handle, vk::CommandPoolCreateInfo{
                                                 .flags = vk::CommandPoolCreateFlagBits::eTransient,
                                                 .queueFamilyIndex = device.queue_family(),
                                             }};
    const vk::raii::CommandBuffer commands = std::move(vk::raii::CommandBuffers{
        handle, vk::CommandBufferAllocateInfo{
                    .commandPool = *pool,
                    .level = vk::CommandBufferLevel::ePrimary,
                    .commandBufferCount = 1,
                }}.front());

    commands.begin(
        vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});
    record(commands);
    // The fence below says when the GPU has finished. It does not say that the
    // CPU may now read what the GPU wrote: Vulkan treats the two as separate
    // worlds, and a write only crosses from the GPU's to the CPU's when a
    // barrier says so. This one covers everything written by the commands
    // above ("all commands", "any write") and hands it to the CPU ("host").
    // It names no buffer or image, so it applies to all of them. Without it a
    // read through Buffer::bytes() works on the GPUs we have tried and is not
    // promised to work on any.
    const vk::MemoryBarrier2 to_cpu{
        .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
        .srcAccessMask = vk::AccessFlagBits2::eMemoryWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eHost,
        .dstAccessMask = vk::AccessFlagBits2::eHostRead,
    };
    commands.pipelineBarrier2(
        vk::DependencyInfo{.memoryBarrierCount = 1, .pMemoryBarriers = &to_cpu});
    commands.end();

    // A fence is a flag the GPU raises when the submitted work is finished.
    const vk::raii::Fence done{handle, vk::FenceCreateInfo{}};
    const vk::CommandBufferSubmitInfo submitted{.commandBuffer = *commands};
    device.queue().submit2(
        vk::SubmitInfo2{.commandBufferInfoCount = 1, .pCommandBufferInfos = &submitted}, *done);
    try {
      static_cast<void>(
          handle.waitForFences(*done, vk::True, std::numeric_limits<std::uint64_t>::max()));
    } catch (...) {
      // The work was sent but the wait for it failed, so the GPU may still be
      // using the command buffer and whatever `record` referred to, all of
      // which is about to be destroyed as the error travels up. Wait for the
      // device to fall idle first. If that fails as well, the device is lost
      // and nothing is running on it.
      try {
        handle.waitIdle();
      } catch (...) { // NOLINT(bugprone-empty-catch): the first error is the one to report.
      }
      throw;
    }
  } catch (...) {
    rethrow_as_gfx_error("running one-off commands");
  }
}

} // namespace airship::gfx
