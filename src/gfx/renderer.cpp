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
};

// An image's layout is how its memory is arranged for a particular use. It has to
// be changed explicitly before the image is used differently, with a "barrier".
void change_layout(const vk::raii::CommandBuffer &commands, vk::Image image,
                   const LayoutChange &change) {
  const vk::ImageMemoryBarrier2 barrier{
      .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      .srcAccessMask = change.access_before,
      .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
      .dstAccessMask = change.access_after,
      .oldLayout = change.from,
      .newLayout = change.to,
      .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
      .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
      .image = image,
      .subresourceRange = {.aspectMask = vk::ImageAspectFlagBits::eColor,
                           .levelCount = 1,
                           .layerCount = 1},
  };
  commands.pipelineBarrier2(
      vk::DependencyInfo{.imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &barrier});
}

// A square one metre across, standing upright at the world's origin and facing
// +Z: four corners, and two triangles that share the corners on one diagonal.
// Positions are in metres with +Y up. tools/render-smoke.sh checks the picture
// this produces.
constexpr std::array square_vertices{
    Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}},  // top left, red
    Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},   // top right, green
    Vertex{.position = {0.5F, -0.5F, 0.0F}, .colour = {0.0F, 0.0F, 1.0F}},  // bottom right, blue
    Vertex{.position = {-0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 0.0F}}, // bottom left, yellow
};
constexpr std::array<std::uint32_t, 6> square_indices{0, 1, 2, 2, 3, 0};

} // namespace

Colour Colour::from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  return {.red = srgb_to_linear(red), .green = srgb_to_linear(green), .blue = srgb_to_linear(blue)};
}

Renderer::Renderer(const Device &device, core::Extent size,
                   const std::filesystem::path &shader_directory)
    : m_device{&device}, m_swapchain{device, size}, m_size{size},
      m_shader_code{load_spirv(shader_directory / "mesh.spv")},
      m_mesh{device, square_vertices, square_indices} {
  try {
    const vk::raii::Device &handle = device.handle();
    m_pool = vk::raii::CommandPool{
        handle, vk::CommandPoolCreateInfo{
                    // Lets the one command buffer be reset and recorded again every frame.
                    .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
                    .queueFamilyIndex = device.queue_family(),
                }};
    m_commands = std::move(vk::raii::CommandBuffers{
        handle, vk::CommandBufferAllocateInfo{
                    .commandPool = *m_pool,
                    .level = vk::CommandBufferLevel::ePrimary,
                    .commandBufferCount = 1,
                }}.front());
    m_image_available = vk::raii::Semaphore{handle, vk::SemaphoreCreateInfo{}};
    // Created signalled, so the first frame's wait for "the previous frame" passes.
    m_frame_done =
        vk::raii::Fence{handle, vk::FenceCreateInfo{.flags = vk::FenceCreateFlagBits::eSignaled}};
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
}

void Renderer::resize(core::Extent size) {
  m_size = size;
  m_rebuild = true;
}

bool Renderer::draw_frame(Colour clear, const glm::mat4 &view_projection,
                          const DrawOverlay &overlay) {
  try {
    // Also retried every frame while there are no images: a window that was
    // minimised does not always report a size change when it comes back.
    if (m_rebuild || !m_swapchain.drawable()) {
      m_swapchain.recreate(m_size);
      m_rebuild = false;
    }
    if (!m_swapchain.drawable()) {
      return false;
    }

    // The command buffer is reused, so the previous frame must be finished.
    const vk::raii::Device &device = m_device->handle();
    static_cast<void>(
        device.waitForFences(*m_frame_done, vk::True, std::numeric_limits<std::uint64_t>::max()));

    // A pipeline only works with images of the format it was built for. This
    // builds it for the first frame, and again if a rebuilt swapchain came back
    // with another format. The previous frame has finished (the wait above), so
    // nothing is still drawing with the old one.
    if (!m_pipeline || m_pipeline->target_format() != m_swapchain.format()) {
      m_pipeline.emplace(
          *m_device, PipelineOptions{.code = m_shader_code, .target_format = m_swapchain.format()});
    }

    const auto index = m_swapchain.acquire(*m_image_available);
    if (!index) {
      m_rebuild = index.error() == AcquireFailure::OutOfDate;
      return false;
    }
    device.resetFences(*m_frame_done);

    const Swapchain::Image &target = m_swapchain.image(*index);
    record(target, clear, view_projection, overlay);

    // Submit: start once the image is available, signal `drawn` when the commands
    // have run, and signal the fence so the next frame knows this one is done.
    const vk::SemaphoreSubmitInfo wait{
        .semaphore = *m_image_available,
        .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
    };
    const vk::CommandBufferSubmitInfo commands{.commandBuffer = *m_commands};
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
        *m_frame_done);

    if (!m_swapchain.present(*index)) {
      m_rebuild = true;
    }
    return true;
  } catch (...) {
    rethrow_as_gfx_error("drawing a frame");
  }
}

void Renderer::record(const Swapchain::Image &target, Colour clear,
                      const glm::mat4 &view_projection, const DrawOverlay &overlay) {
  m_commands.reset();
  m_commands.begin(
      vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});

  // "Undefined" as the old layout says the previous contents may be thrown away.
  change_layout(m_commands, target.image,
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eColorAttachmentOptimal,
                 .access_before = {},
                 .access_after = vk::AccessFlagBits2::eColorAttachmentWrite});

  // Clearing is not a command of its own: it is what happens to the image when
  // rendering to it begins (the "load operation").
  const vk::RenderingAttachmentInfo attachment{
      .imageView = *target.view,
      .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
      .loadOp = vk::AttachmentLoadOp::eClear,
      .storeOp = vk::AttachmentStoreOp::eStore,
      .clearValue =
          vk::ClearValue{vk::ClearColorValue{clear.red, clear.green, clear.blue, clear.alpha}},
  };
  m_commands.beginRendering(vk::RenderingInfo{
      .renderArea = {.extent = m_swapchain.extent()},
      .layerCount = 1,
      .colorAttachmentCount = 1,
      .pColorAttachments = &attachment,
  });
  // The viewport maps the shader's -1 to 1 coordinates onto the image, and the
  // scissor cuts off anything outside it. Both are set here and not in the
  // pipeline, so they simply follow the window's size.
  const vk::Extent2D extent = m_swapchain.extent();
  m_commands.setViewport(0, vk::Viewport{
                                .width = static_cast<float>(extent.width),
                                .height = static_cast<float>(extent.height),
                                .minDepth = 0.0F,
                                .maxDepth = 1.0F,
                            });
  m_commands.setScissor(0, vk::Rect2D{.extent = extent});
  m_pipeline->bind(m_commands);
  // The square sits at the world's origin, so it has no matrix of its own to
  // multiply in.
  m_pipeline->push(m_commands, {.transform = view_projection});
  m_mesh.draw(m_commands);

  // The overlay is drawn last, on top of the scene.
  if (overlay) {
    overlay(*m_commands, m_swapchain.format());
  }
  m_commands.endRendering();

  change_layout(m_commands, target.image,
                {.from = vk::ImageLayout::eColorAttachmentOptimal,
                 .to = vk::ImageLayout::ePresentSrcKHR,
                 .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .access_after = {}});
  m_commands.end();
}

} // namespace airship::gfx
