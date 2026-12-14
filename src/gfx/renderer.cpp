module airship.gfx;

import std;
import glm;
import vulkan;
import airship.core;

namespace airship::gfx {

namespace {

float srgb_to_linear(std::uint8_t value) {
  const float encoded = static_cast<float>(value) / 255.0F;
  // The standard sRGB decoding curve: a short straight section near black, then
  // a power curve.
  return encoded <= 0.04045F ? encoded / 12.92F : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

struct LayoutChange {
  vk::ImageLayout from;
  vk::ImageLayout to;
  // What the image was last used for, and what it is used for next. The GPU
  // waits for the first to finish before changing the layout.
  vk::AccessFlags2 access_before;
  vk::AccessFlags2 access_after;
  // The step of drawing that uses the image, and which part of each pixel is
  // meant. The defaults are for a colour image; a depth image is tested and
  // written around the fragment shader instead.
  vk::PipelineStageFlags2 stage = vk::PipelineStageFlagBits2::eColorAttachmentOutput;
  vk::ImageAspectFlags aspect = vk::ImageAspectFlagBits::eColor;
};

// An image's layout is how its memory is arranged for a particular use. It has to
// be changed explicitly before the image is used differently, with a "barrier".
// A barrier also makes the next use wait for the last one, and can be used for
// that alone by giving the same layout twice.
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const LayoutChange &change) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = change.stage,
      .srcAccessMask = change.access_before,
      .dstStageMask = change.stage,
      .dstAccessMask = change.access_after,
      .oldLayout = change.from,
      .newLayout = change.to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = change.aspect, .levelCount = 1, .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// One opaque white pixel: the texture of anything that has none.
constexpr std::array white_pixel{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};

} // namespace

Colour Colour::from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  return {.red = srgb_to_linear(red), .green = srgb_to_linear(green), .blue = srgb_to_linear(blue)};
}

Renderer::Renderer(const Device &device, core::Extent size,
                   const std::filesystem::path &shader_directory)
    : m_device{&device}, m_swapchain{device, size}, m_size{size},
      m_shader_code{load_spirv(shader_directory / "mesh.spv")},
      m_frame_layout{create_frame_layout(device)}, m_sampler{create_sampler(device)},
      m_material_layout{create_material_layout(device)},
      m_white_texture{device, white_pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
      m_plain{device, *m_material_layout, m_white_texture, *m_sampler} {
  try {
    const vk::raii::Device &handle = device.handle();
    m_pool = vk::raii::CommandPool{
        handle, vk::CommandPoolCreateInfo{
                    // Lets each command buffer be reset and recorded again, every
                    // time its slot's turn comes round.
                    .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                    .queueFamilyIndex = device.queue_family(),
                }};
    vk::raii::CommandBuffers buffers{
        handle, vk::CommandBufferAllocateInfo{
                    .commandPool = *m_pool,
                    .level = vk::CommandBufferLevel::ePrimary,
                    .commandBufferCount = static_cast<std::uint32_t>(frames_in_flight),
                }};
    m_slots.reserve(frames_in_flight);
    for (vk::raii::CommandBuffer &buffer : buffers) {
      m_slots.push_back(FrameSlot{
          .commands = std::move(buffer),
          .image_available = vk::raii::Semaphore{handle, vk::SemaphoreCreateInfo{}},
          // Created signalled, so the wait for "the frame that used this slot
          // last" passes the first time, when there was none.
          .done = vk::raii::Fence{handle,
                                  vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled}},
          .uniforms = FrameUniforms{device, *m_frame_layout},
      });
    }
  } catch (...) {
    rethrow_as_gfx_error("creating the renderer");
  }
}

Renderer::~Renderer() {
  try {
    m_device->handle().waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
  // Nothing is in flight any more, so what was waiting can go. It goes now and
  // not with the device, because scenes that were drawn by this renderer were
  // made with its sampler and its plain material, which are about to go too.
  m_device->retired().flush();
}

ModelSurroundings Renderer::surroundings() const {
  return {.material_layout = *m_material_layout, .sampler = *m_sampler, .plain = &m_plain};
}

void Renderer::resize(core::Extent size) {
  m_size = size;
  m_rebuild = true;
}

bool Renderer::draw_frame(Colour clear, const glm::mat4 &view_projection, const Sun &sun,
                          const Scene &scene, const DrawOverlay &overlay) {
  try {
    // Also retried every frame while there are no images: a window that was
    // minimised does not always report a size change when it comes back.
    if (m_rebuild || !m_swapchain.drawable()) {
      m_swapchain.recreate(m_size);
      m_rebuild = false;
    }
    if (!m_swapchain.drawable()) {
      // Nothing can be drawn, and that can last: a minimised window. The game
      // goes on meanwhile and may replace its scene many times, and with no
      // frame being submitted the queue would never be told that anything had
      // finished. So it is told here. No new frame is in flight, and the last
      // ones are waited for, which takes no time once they have been drawn.
      std::array<vk::Fence, frames_in_flight> done;
      std::ranges::transform(m_slots, done.begin(),
                             [](const FrameSlot &slot) { return *slot.done; });
      static_cast<void>(m_device->handle().waitForFences(
          done, vk::True, std::numeric_limits<std::uint64_t>::max()));
      m_device->retired().frames_finished(0);
      return false;
    }

    // The slot's command buffer and values are about to be written again, so
    // the frame that used them last must have been drawn. That is not the
    // frame before this one, which used the other slot and may still be in
    // flight, but the one before that. Frames are drawn in the order they were
    // submitted, so every earlier frame has finished as well.
    FrameSlot &slot = m_slots[m_next_slot];
    const vk::raii::Device &device = m_device->handle();
    static_cast<void>(
        device.waitForFences(*slot.done, vk::True, std::numeric_limits<std::uint64_t>::max()));
    // So every frame has finished except the one submitted last, which used
    // the other slot. Whatever was retired before that one was submitted can
    // be destroyed now.
    m_device->retired().frames_finished(frames_in_flight - 1);

    // A pipeline only works with images of the format it was built for. This
    // builds it for the first frame, and again if a rebuilt swapchain came back
    // with another format. A frame in flight may still be drawing with the old
    // one, so it is retired and not destroyed here.
    if (!m_pipeline || m_pipeline->target_format() != m_swapchain.format()) {
      if (m_pipeline) {
        m_device->retired().retire(std::move(*m_pipeline));
      }
      m_pipeline.emplace(*m_device, PipelineOptions{.code = m_shader_code,
                                                    .target_format = m_swapchain.format(),
                                                    .frame_layout = *m_frame_layout,
                                                    .material_layout = *m_material_layout});
    }
    // The slot's own buffer of frame values. The frame that read it last has
    // finished (the wait above), so it is safe to overwrite, whatever the
    // frame still in flight is doing with the other slot's.
    slot.uniforms.write(FrameConstants::from(view_projection, sun));

    // The depth image has to be the size of the images being drawn to. As with
    // the pipeline, the old one is retired. Both frames in flight share the
    // depth image, which is safe because the GPU draws them one after the
    // other and each clears it first.
    if (!m_depth || m_depth->extent() != m_swapchain.extent()) {
      if (m_depth) {
        m_device->retired().retire(std::move(*m_depth));
      }
      m_depth.emplace(*m_device, ImageOptions{
                                     .extent = m_swapchain.extent(),
                                     .format = depth_format,
                                     .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
                                     .aspect = vk::ImageAspectFlagBits::eDepth,
                                 });
    }

    const auto index = m_swapchain.acquire(*slot.image_available);
    if (!index) {
      m_rebuild = index.error() == AcquireFailure::OutOfDate;
      return false;
    }
    device.resetFences(*slot.done);

    const Swapchain::Image &target = m_swapchain.image(*index);
    record(slot, target, *m_pipeline, *m_depth, clear, scene, overlay);

    // Submit: start once the image is available, signal `drawn` when the commands
    // have run, and signal the fence so the next frame to use this slot knows
    // this one is done.
    const vk::SemaphoreSubmitInfo wait{
        .semaphore = *slot.image_available,
        .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
    };
    const vk::CommandBufferSubmitInfo commands{.commandBuffer = *slot.commands};
    // The stage mask says which work the signal waits for. Left out, it would
    // be "none", and the image could be shown before the commands had finished.
    const vk::SemaphoreSubmitInfo signal{
        .semaphore = *target.drawn,
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands,
    };
    m_device->queue().submit2(
        vk::SubmitInfo2{
            .waitSemaphoreInfoCount = 1,
            .pWaitSemaphoreInfos = &wait,
            .commandBufferInfoCount = 1,
            .pCommandBufferInfos = &commands,
            .signalSemaphoreInfoCount = 1,
            .pSignalSemaphoreInfos = &signal,
        },
        *slot.done);
    // The frame is in flight from here on, whatever happens to its
    // presentation, so the next one takes the other slot, and anything retired
    // from now on has to outlast this frame.
    m_next_slot = (m_next_slot + 1) % m_slots.size();
    m_device->retired().frame_submitted();

    if (!m_swapchain.present(*index)) {
      m_rebuild = true;
    }
    return true;
  } catch (...) {
    rethrow_as_gfx_error("drawing a frame");
  }
}

void Renderer::record(const FrameSlot &slot, const Swapchain::Image &target,
                      const Pipeline &pipeline, const Image &depth, Colour clear,
                      const Scene &scene, const DrawOverlay &overlay) {
  const vk::raii::CommandBuffer &commands = slot.commands;
  commands.reset();
  commands.begin(
      vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});

  // "Undefined" as the old layout says the previous contents may be thrown away.
  change_layout(commands, target.image,
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eColorAttachmentOptimal,
                 .access_before = {},
                 .access_after = vk::AccessFlagBits2::eColorAttachmentWrite});

  // The depth image is started afresh every frame, so its old contents may be
  // thrown away too.
  const auto depth_stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                            vk::PipelineStageFlagBits2::eLateFragmentTests;
  change_layout(commands, depth.handle(),
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eDepthAttachmentOptimal,
                 .access_before = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                 .access_after = vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                 .stage = depth_stages,
                 .aspect = vk::ImageAspectFlagBits::eDepth});

  // Clearing is not a command of its own: it is what happens to the image when
  // rendering to it begins (the "load operation").
  const vk::RenderingAttachmentInfo colour_attachment{
      .imageView = *target.view,
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue =
          vk::ClearValue{vk::ClearColorValue{clear.red, clear.green, clear.blue, clear.alpha}},
  };
  // Depth starts at 0, which with reversed depth means "infinitely far away":
  // anything drawn is nearer. The depths are only needed while the scene is
  // being drawn, so they are not kept afterwards.
  const vk::RenderingAttachmentInfo depth_attachment{
      .imageView = depth.view(),
      .imageLayout = vk::ImageLayout::eDepthAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eDontCare,
      .clearValue = vk::ClearValue{vk::ClearDepthStencilValue{.depth = 0.0F}},
  };
  commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = m_swapchain.extent()},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &colour_attachment,
      .pDepthAttachment = &depth_attachment,
  });
  // The viewport maps the shader's -1 to 1 coordinates onto the image, and the
  // scissor cuts off anything outside it. Both are set here and not in the
  // pipeline, so they simply follow the window's size.
  const vk::Extent2D extent = m_swapchain.extent();
  commands.setViewport(0, vk::Viewport{
                              .width = static_cast<float>(extent.width),
                              .height = static_cast<float>(extent.height),
                              .minDepth = 0.0F,
                              .maxDepth = 1.0F,
                          });
  commands.setScissor(0, vk::Rect2D{.extent = extent});
  pipeline.bind(commands);
  // Bound once: it stays in place while the materials change after it.
  slot.uniforms.bind(commands, pipeline.layout());
  // Each model in the scene pushes a matrix and a colour for each of its
  // parts, and binds each part's material.
  scene.draw(commands, pipeline);
  commands.endRendering();

  // The overlay is drawn last, on top of the finished scene, in a second round
  // of rendering that keeps the colours ("load") and has no depth image: a
  // pipeline has to match the images it draws to, and the overlay's pipeline
  // knows nothing about depth.
  if (overlay) {
    // Recording one round of rendering after another does not put them in
    // order: Vulkan promises nothing between two rounds, even in one command
    // buffer. This barrier asks for the order. The scene's colours must be
    // completely written before the overlay's round reads them back (its
    // "load") and draws over them. The layout does not change; a barrier is
    // also how one use of an image is made to wait for another.
    change_layout(commands, target.image,
                  {.from = vk::ImageLayout::eColorAttachmentOptimal,
                   .to = vk::ImageLayout::eColorAttachmentOptimal,
                   .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                   .access_after = vk::AccessFlagBits2::eColorAttachmentRead |
                                   vk::AccessFlagBits2::eColorAttachmentWrite});
    const vk::RenderingAttachmentInfo overlay_attachment{
        .imageView = *target.view,
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eLoad,
        .storeOp = vk::AttachmentStoreOp::eStore,
    };
    commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = m_swapchain.extent()},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &overlay_attachment,
    });
    overlay(*commands, m_swapchain.format());
    commands.endRendering();
  }

  change_layout(commands, target.image,
                {.from = vk::ImageLayout::eColorAttachmentOptimal,
                 .to = vk::ImageLayout::ePresentSrcKHR,
                 .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .access_after = {}});
  commands.end();
}

} // namespace airship::gfx
