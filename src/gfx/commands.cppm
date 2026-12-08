export module airship.gfx:commands;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// Records commands with `record`, sends them to the GPU and waits until it has
// finished them. This is for work done once while loading, such as copying a
// texture's pixels into place. It stops the program until the GPU is done, so
// it must not be used while drawing a frame. Throws Error if Vulkan fails.
//
// Vulkan lets only one thread use a queue at a time, and nothing here takes a
// lock: this, like drawing a frame, belongs to the one thread that owns the
// Device. Loading on other threads will need a rule for sharing the queue.
//
// When it returns, the CPU may read whatever the commands wrote into a buffer
// (Buffer::bytes()): the commands are followed by the barrier Vulkan needs for
// that, so `record` does not have to add one.
//
// `record` is given the vk::raii command buffer, as everywhere in this module:
// the plain vk::CommandBuffer does not know which GPU's functions to call.
void run_commands(const Device &device,
                  const std::function<void(const vk::raii::CommandBuffer &)> &record);

} // namespace airship::gfx
