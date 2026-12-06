module airship.gfx;

import std;
import vulkan;
import airship.core;

namespace airship::gfx {

namespace {

// Prefers an 8-bit sRGB format. With one of those the GPU converts the linear
// colour values the renderer works in to the encoding displays expect. Without
// one the first format offered is used, and colours will look darker than meant.
vk::SurfaceFormatKHR choose_format(const std::vector<vk::SurfaceFormatKHR> &formats) {
  for (const auto &candidate : formats) {
    const bool srgb = candidate.format == vk::Format::eB8G8R8A8Srgb ||
                      candidate.format == vk::Format::eR8G8B8A8Srgb;
    if (srgb && candidate.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
      return candidate;
    }
  }
  return formats.front();
}

// Most windowing systems dictate the size. Wayland instead reports "whatever you
// choose" as the largest possible number, and then the window's own size is used.
vk::Extent2D choose_extent(const vk::SurfaceCapabilitiesKHR &limits, core::Extent size) {
  if (limits.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
    return limits.currentExtent;
  }
  const auto width = static_cast<std::uint32_t>(std::max(size.width, 0));
  const auto height = static_cast<std::uint32_t>(std::max(size.height, 0));
  return {
      .width = std::clamp(width, limits.minImageExtent.width, limits.maxImageExtent.width),
      .height = std::clamp(height, limits.minImageExtent.height, limits.maxImageExtent.height),
  };
}

} // namespace

Swapchain::Swapchain(const Device &device, core::Extent size) : m_device{&device} {
  if (*device.surface() == nullptr) {
    throw Error{"A swapchain needs a device that was created with a window surface."};
  }
  recreate(size);
}

void Swapchain::recreate(core::Extent size) {
  try {
    const vk::raii::Device &device = m_device->handle();
    const vk::raii::PhysicalDevice &gpu = m_device->physical_device();
    const vk::SurfaceKHR surface = *m_device->surface();

    // The old images may still be in use by a frame the GPU has not finished.
    // They are dropped before anything else, so that a failure further down
    // leaves the swapchain with no images (not drawable) and never half built.
    device.waitIdle();
    m_images.clear();

    const auto limits = gpu.getSurfaceCapabilitiesKHR(surface);
    const vk::Extent2D extent = choose_extent(limits, size);
    if (extent.width == 0 || extent.height == 0) {
      m_swapchain.clear();
      return;
    }

    // One more image than the minimum, so the renderer is not left waiting for
    // the display to release one. A maximum of zero means there is no maximum.
    std::uint32_t image_count = limits.minImageCount + 1;
    if (limits.maxImageCount != 0) {
      image_count = std::min(image_count, limits.maxImageCount);
    }
    const auto format = choose_format(gpu.getSurfaceFormatsKHR(surface));
    const bool opaque{limits.supportedCompositeAlpha & vk::CompositeAlphaFlagBitsKHR::eOpaque};

    m_swapchain = vk::raii::SwapchainKHR{
        device, vk::SwapchainCreateInfoKHR{
                    .surface = surface,
                    .minImageCount = image_count,
                    .imageFormat = format.format,
                    .imageColorSpace = format.colorSpace,
                    .imageExtent = extent,
                    .imageArrayLayers = 1,
                    .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
                    .imageSharingMode = vk::SharingMode::eExclusive,
                    .preTransform = limits.currentTransform,
                    .compositeAlpha = opaque ? vk::CompositeAlphaFlagBitsKHR::eOpaque
                                             : vk::CompositeAlphaFlagBitsKHR::eInherit,
                    // FIFO is vertical sync: frames are shown in order, one per display
                    // refresh. It is the one mode every driver must support.
                    .presentMode = vk::PresentModeKHR::eFifo,
                    .clipped = vk::True,
                    // Handing over the old swapchain lets the driver reuse its resources.
                    .oldSwapchain = *m_swapchain,
                }};

    std::vector<Image> images;
    for (const vk::Image image : m_swapchain.getImages()) {
      images.push_back(Image{
          .image = image,
          .view = vk::raii::ImageView{device,
                                      vk::ImageViewCreateInfo{
                                          .image = image,
                                          .viewType = vk::ImageViewType::e2D,
                                          .format = format.format,
                                          .subresourceRange = {.aspectMask =
                                                                   vk::ImageAspectFlagBits::eColor,
                                                               .levelCount = 1,
                                                               .layerCount = 1},
                                      }},
          .drawn = vk::raii::Semaphore{device, vk::SemaphoreCreateInfo{}},
      });
    }
    m_images = std::move(images);
    m_extent = extent;
  } catch (...) {
    rethrow_as_gfx_error("creating the swapchain");
  }
}

std::optional<std::uint32_t> Swapchain::acquire(vk::Semaphore available) {
  try {
    // A "suboptimal" result also arrives here. The image can still be drawn to,
    // and present() will report that a rebuild is due.
    const auto acquired =
        m_swapchain.acquireNextImage(std::numeric_limits<std::uint64_t>::max(), available, nullptr);
    return acquired.value;
  } catch (const vk::OutOfDateKHRError &) {
    return std::nullopt;
  } catch (...) {
    rethrow_as_gfx_error("acquiring a swapchain image");
  }
}

bool Swapchain::present(std::uint32_t index) {
  try {
    const vk::PresentInfoKHR info{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &*m_images[index].drawn,
        .swapchainCount = 1,
        .pSwapchains = &*m_swapchain,
        .pImageIndices = &index,
    };
    return m_device->queue().presentKHR(info) == vk::Result::eSuccess;
  } catch (const vk::OutOfDateKHRError &) {
    return false;
  } catch (...) {
    rethrow_as_gfx_error("presenting a frame");
  }
}

} // namespace airship::gfx
