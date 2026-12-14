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
// A window with no area gives a zero extent, which means "do not draw".
vk::Extent2D choose_extent(const vk::SurfaceCapabilitiesKHR &limits, core::Extent size) {
  if (limits.currentExtent.width != std::numeric_limits<std::uint32_t>::max()) {
    return limits.currentExtent;
  }
  if (size.width <= 0 || size.height <= 0) {
    // Checked before clamping, which would otherwise raise it to the minimum.
    return {};
  }
  const auto width = static_cast<std::uint32_t>(size.width);
  const auto height = static_cast<std::uint32_t>(size.height);
  return {
      .width = std::clamp(width, limits.minImageExtent.width, limits.maxImageExtent.width),
      .height = std::clamp(height, limits.minImageExtent.height, limits.maxImageExtent.height),
  };
}

// How the window is blended with what is behind it on screen. Opaque (not at
// all) is what a game wants. A surface must offer at least one mode but need not
// offer that one, so the rest are fallbacks, in order of preference.
vk::CompositeAlphaFlagBitsKHR choose_composite_alpha(vk::CompositeAlphaFlagsKHR supported) {
  for (const auto mode : {
           vk::CompositeAlphaFlagBitsKHR::eOpaque,
           vk::CompositeAlphaFlagBitsKHR::eInherit,
           vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
           vk::CompositeAlphaFlagBitsKHR::ePostMultiplied,
       }) {
    if (supported & mode) {
      return mode;
    }
  }
  return vk::CompositeAlphaFlagBitsKHR::eOpaque;
}

// How long acquire() waits for an image before giving control back.
constexpr std::uint64_t acquire_timeout_nanoseconds = 100'000'000;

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

    // The old images may still be in use by a frame the GPU has not finished,
    // so their views and semaphores are retired and not destroyed here: the
    // device's queue destroys them once those frames have been drawn, and
    // nothing waits (see "Destroying things later" in docs/notes/vulkan.md).
    // They are given up before anything else, so that a failure further down
    // leaves the swapchain with no images (not drawable) and never half built.
    //
    // They are used in showing a frame as well as in drawing it, so they wait
    // until the frame after the last one has finished too
    // (DeletionQueue::retire_after_present). Strictly even that does not cover
    // the display system's own use of a frame it has been handed, for which
    // Vulkan gives no signal without an extension. Issue #20 tracks doing it
    // properly with present fences (VK_KHR_swapchain_maintenance1).
    DeletionQueue &retired = m_device->retired();
    if (!m_images.empty()) {
      retired.retire_after_present(std::move(m_images));
      m_images.clear();
    }

    const auto limits = gpu.getSurfaceCapabilitiesKHR(surface);
    const vk::Extent2D extent = choose_extent(limits, size);
    if (extent.width == 0 || extent.height == 0) {
      // No area, so no swapchain. The old one goes the same way as its images,
      // and after them.
      if (*m_swapchain != nullptr) {
        retired.retire_after_present(std::move(m_swapchain));
        m_swapchain = nullptr;
      }
      return;
    }

    // One more image than the minimum, so the renderer is not left waiting for
    // the display to release one. A maximum of zero means there is no maximum.
    std::uint32_t image_count = limits.minImageCount + 1;
    if (limits.maxImageCount != 0) {
      image_count = std::min(image_count, limits.maxImageCount);
    }
    const auto format = choose_format(gpu.getSurfaceFormatsKHR(surface));

    vk::raii::SwapchainKHR replacement{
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
                    .compositeAlpha = choose_composite_alpha(limits.supportedCompositeAlpha),
                    // FIFO is vertical sync: frames are shown in order, one per display
                    // refresh. It is the one mode every driver must support.
                    .presentMode = vk::PresentModeKHR::eFifo,
                    .clipped = vk::True,
                    // Handing over the old swapchain lets the driver reuse its resources.
                    .oldSwapchain = *m_swapchain,
                }};
    // The old swapchain is retired too, after its images: a frame in flight
    // may still be waiting to be shown through it.
    if (*m_swapchain != nullptr) {
      retired.retire_after_present(std::move(m_swapchain));
    }
    m_swapchain = std::move(replacement);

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
    m_format = format.format;
  } catch (...) {
    rethrow_as_gfx_error("creating the swapchain");
  }
}

std::expected<std::uint32_t, AcquireFailure> Swapchain::acquire(vk::Semaphore available) {
  try {
    const auto acquired =
        m_swapchain.acquireNextImage(acquire_timeout_nanoseconds, available, nullptr);
    // On a timeout no image was acquired, and the index must not be used.
    if (acquired.result == vk::Result::eTimeout || acquired.result == vk::Result::eNotReady) {
      return std::unexpected(AcquireFailure::NotReady);
    }
    // A "suboptimal" result also arrives here. The image can still be drawn to,
    // and present() will report that a rebuild is due.
    return acquired.value;
  } catch (const vk::OutOfDateKHRError &) {
    return std::unexpected(AcquireFailure::OutOfDate);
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
