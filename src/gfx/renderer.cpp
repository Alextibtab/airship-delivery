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

// A square one metre across, standing upright at the world's origin and facing
// +Z: four corners, and two triangles that share the corners on one diagonal.
// Positions are in metres with +Y up. tools/render-smoke.sh checks the picture
// this produces.
constexpr std::array coloured_square_vertices{
    Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}},  // top left, red
    Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},   // top right, green
    Vertex{.position = {0.5F, -0.5F, 0.0F}, .colour = {0.0F, 0.0F, 1.0F}},  // bottom right, blue
    Vertex{.position = {-0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 0.0F}}, // bottom left, yellow
};
constexpr std::array white_square_vertices{
    // The whole texture, the right way up: its top left corner on the
    // square's top left, and so on round.
    Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 0.0F}},
    Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 0.0F}},
    Vertex{.position = {0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 1.0F}},
    Vertex{.position = {-0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 1.0F}},
};
// One opaque white pixel: the texture of anything that has none.
constexpr std::array white_pixel{std::byte{255}, std::byte{255}, std::byte{255}, std::byte{255}};
// Each triangle's corners are listed anticlockwise as seen from +Z, the side
// the squares' normals point to. That is how the GPU tells a triangle's front
// from its back, and the shader lights the two sides differently.
constexpr std::array<std::uint32_t, 6> square_indices{0, 3, 2, 2, 1, 0};

// Where the white square is placed in the world (its "model matrix"): enlarged
// to a metre and a half and turned a quarter turn about the vertical axis, so
// that it stands across the coloured one and passes through it. From any
// viewpoint half of each square is then in front of half of the other, which
// only a depth test per pixel can draw correctly.
glm::mat4 white_square_placement() {
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});
  return glm::scale(turned, glm::vec3{1.5F});
}

// Where the airship is placed: 44 metres beyond the squares and 20 below
// them, which from the starting camera is to the right of the squares and
// about a third of the window wide. It is turned so that it is seen from the
// front left, with its nose towards the squares. tools/render-smoke.sh checks
// points on it, so the two must be changed together.
glm::mat4 airship_placement() {
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, -20.0F, -44.0F});
  return glm::rotate(moved, glm::radians(140.0F), glm::vec3{0.0F, 1.0F, 0.0F});
}

} // namespace

Colour Colour::from_srgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  return {.red = srgb_to_linear(red), .green = srgb_to_linear(green), .blue = srgb_to_linear(blue)};
}

Renderer::Renderer(const Device &device, core::Extent size,
                   const std::filesystem::path &shader_directory, const TextureSource &test_texture,
                   const ModelSource &airship)
    : m_device{&device}, m_swapchain{device, size}, m_size{size},
      m_shader_code{load_spirv(shader_directory / "mesh.spv")},
      m_frame_layout{create_frame_layout(device)}, m_frame{device, *m_frame_layout},
      m_coloured_square{device, coloured_square_vertices, square_indices},
      m_white_square{device, white_square_vertices, square_indices},
      m_sampler{create_sampler(device)}, m_material_layout{create_material_layout(device)},
      m_white_texture{device, white_pixel, {.extent = {.width = 1, .height = 1}, .mipmaps = false}},
      m_test_texture{device, test_texture.pixels, {.extent = test_texture.extent}},
      m_plain{device, *m_material_layout, m_white_texture, *m_sampler},
      m_textured{device, *m_material_layout, m_test_texture, *m_sampler},
      m_airship{device,
                airship,
                {.material_layout = *m_material_layout, .sampler = *m_sampler, .plain = &m_plain}} {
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

bool Renderer::draw_frame(Colour clear, const glm::mat4 &view_projection, const Sun &sun,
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
      m_pipeline.emplace(*m_device, PipelineOptions{.code = m_shader_code,
                                                    .target_format = m_swapchain.format(),
                                                    .frame_layout = *m_frame_layout,
                                                    .material_layout = *m_material_layout});
    }
    // There is one buffer for the frame's values, and the previous frame read
    // it. That frame has finished, so it is safe to overwrite.
    m_frame.write(FrameConstants::from(view_projection, sun));

    // The depth image has to be the size of the images being drawn to. As with
    // the pipeline, the previous frame has finished, so nothing still uses the
    // old one.
    if (!m_depth || m_depth->extent() != m_swapchain.extent()) {
      m_depth.emplace(*m_device, ImageOptions{
                                     .extent = m_swapchain.extent(),
                                     .format = depth_format,
                                     .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment,
                                     .aspect = vk::ImageAspectFlagBits::eDepth,
                                 });
    }

    const auto index = m_swapchain.acquire(*m_image_available);
    if (!index) {
      m_rebuild = index.error() == AcquireFailure::OutOfDate;
      return false;
    }
    device.resetFences(*m_frame_done);

    const Swapchain::Image &target = m_swapchain.image(*index);
    record(target, *m_pipeline, *m_depth, clear, overlay);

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

void Renderer::record(const Swapchain::Image &target, const Pipeline &pipeline, const Image &depth,
                      Colour clear, const DrawOverlay &overlay) {
  m_commands.reset();
  m_commands.begin(
      vk::CommandBufferBeginInfo{.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit});

  // "Undefined" as the old layout says the previous contents may be thrown away.
  change_layout(m_commands, target.image,
                {.from = vk::ImageLayout::eUndefined,
                 .to = vk::ImageLayout::eColorAttachmentOptimal,
                 .access_before = {},
                 .access_after = vk::AccessFlagBits2::eColorAttachmentWrite});

  // The depth image is started afresh every frame, so its old contents may be
  // thrown away too.
  const auto depth_stages = vk::PipelineStageFlagBits2::eEarlyFragmentTests |
                            vk::PipelineStageFlagBits2::eLateFragmentTests;
  change_layout(m_commands, depth.handle(),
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
  m_commands.beginRendering(vk::RenderingInfo{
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
  m_commands.setViewport(0, vk::Viewport{
                                .width = static_cast<float>(extent.width),
                                .height = static_cast<float>(extent.height),
                                .minDepth = 0.0F,
                                .maxDepth = 1.0F,
                            });
  m_commands.setScissor(0, vk::Rect2D{.extent = extent});
  pipeline.bind(m_commands);
  // Bound once: it stays in place while the materials change after it.
  m_frame.bind(m_commands, pipeline.layout());
  // The coloured square sits at the world's origin, so its matrix is the one
  // that changes nothing.
  pipeline.push(m_commands, {});
  m_plain.bind(m_commands, pipeline.layout());
  m_coloured_square.draw(m_commands);
  // Drawn second on purpose: without the depth test it would cover the half of
  // the coloured square that is in front of it.
  pipeline.push(m_commands, {.model = white_square_placement()});
  m_textured.bind(m_commands, pipeline.layout());
  m_white_square.draw(m_commands);
  // The model pushes a matrix and a colour for each of its parts, and binds
  // each part's material.
  m_airship.draw(m_commands, pipeline, airship_placement());
  m_commands.endRendering();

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
    change_layout(m_commands, target.image,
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
    m_commands.beginRendering(vk::RenderingInfo{
        .renderArea = {.extent = m_swapchain.extent()},
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &overlay_attachment,
    });
    overlay(*m_commands, m_swapchain.format());
    m_commands.endRendering();
  }

  change_layout(m_commands, target.image,
                {.from = vk::ImageLayout::eColorAttachmentOptimal,
                 .to = vk::ImageLayout::ePresentSrcKHR,
                 .access_before = vk::AccessFlagBits2::eColorAttachmentWrite,
                 .access_after = {}});
  m_commands.end();
}

} // namespace airship::gfx
