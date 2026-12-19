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

// How long the destructor gives the display to finish with the frames it has.
constexpr std::uint64_t last_presents_timeout_nanoseconds = 1'000'000'000;

bool signalled(const vk::raii::Fence &fence) {
  return fence.getStatus() == vk::Result::eSuccess;
}

} // namespace

Swapchain::Swapchain(const Device &device, core::Extent size) : m_device{&device} {
  if (*device.surface() == nullptr) {
    throw Error{"A swapchain needs a device that was created with a window surface."};
  }
  recreate(size);
}

Swapchain::~Swapchain() {
  try {
    // Every present fence still out, of this swapchain and of the replaced
    // ones. Making the list can itself fail, for want of memory, which is why
    // it is inside the try.
    std::vector<vk::Fence> waiting;
    waiting.reserve(m_presents.size());
    for (const vk::raii::Fence &fence : m_presents) {
      waiting.push_back(*fence);
    }
    for (const Replaced &replaced : m_replaced) {
      for (const vk::raii::Fence &fence : replaced.presents) {
        waiting.push_back(*fence);
      }
    }
    if (!waiting.empty()) {
      // Not for ever: a driver that never signals one must not stop the game
      // from closing. After the time limit everything is destroyed regardless,
      // which is what happens without present fences too.
      static_cast<void>(
          m_device->handle().waitForFences(waiting, vk::True, last_presents_timeout_nanoseconds));
    }
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // A destructor must not throw. Everything is destroyed without the wait.
  }
}

void Swapchain::collect() {
  for (auto fence = m_presents.begin(); fence != m_presents.end();) {
    if (signalled(*fence)) {
      m_device->handle().resetFences(**fence);
      m_spare_fences.push_back(std::move(*fence));
      fence = m_presents.erase(fence);
    } else {
      ++fence;
    }
  }
  for (auto replaced = m_replaced.begin(); replaced != m_replaced.end();) {
    if (replaced->superseded && std::ranges::all_of(replaced->presents, signalled)) {
      // The display has finished with it. A frame the GPU is still drawing may
      // not have, if it never got as far as being shown, and the device's
      // queue covers that.
      m_device->retired().retire(std::move(*replaced));
      replaced = m_replaced.erase(replaced);
    } else {
      ++replaced;
    }
  }
}

void Swapchain::recreate(core::Extent size) {
  try {
    const vk::raii::Device &device = m_device->handle();
    const vk::raii::PhysicalDevice &gpu = m_device->physical_device();
    const vk::SurfaceKHR surface = *m_device->surface();
    const bool present_fences = m_device->present_fences();

    // The old images may still be in use: by a frame the GPU has not finished
    // drawing, and by the display, which was handed the last frames and shows
    // them in its own time. They are given up before anything else, so that a
    // failure further down leaves the swapchain with no images (not drawable)
    // and never half built.
    if (present_fences) {
      // Set aside, with the fences that will say when the display has
      // finished. collect() destroys them then, and nothing waits here.
      collect();
      if (*m_swapchain != nullptr) {
        // Room in the list first. If there is no memory for it, this throws
        // while the swapchain still owns everything, and nothing in use is
        // destroyed by a half-made entry going out of scope.
        m_replaced.reserve(m_replaced.size() + 1);
        m_replaced.push_back(Replaced{
            .swapchain = std::move(m_swapchain),
            .images = std::move(m_images),
            .presents = std::move(m_presents),
        });
        m_swapchain = nullptr;
        m_images.clear();
        m_presents.clear();
      }
    } else {
      // Without present fences there is no telling when the display has
      // finished. Waiting for the GPU covers the drawing, and is the usual
      // practice for the rest.
      device.waitIdle();
      m_images.clear();
    }

    const auto limits = gpu.getSurfaceCapabilitiesKHR(surface);
    const vk::Extent2D extent = choose_extent(limits, size);
    if (extent.width == 0 || extent.height == 0) {
      // No area, so no images. With present fences the old swapchain stays set
      // aside, not superseded, until the window has an area again.
      if (!present_fences) {
        m_swapchain.clear();
      }
      return;
    }

    // The swapchain this one replaces: the current one, or with present fences
    // the one just set aside, or one set aside earlier that nothing has
    // replaced yet because the window had no area.
    vk::SwapchainKHR previous = *m_swapchain;
    if (present_fences && !m_replaced.empty() && !m_replaced.back().superseded) {
      previous = *m_replaced.back().swapchain;
    }

    // One more image than the minimum, so the renderer is not left waiting for
    // the display to release one. A maximum of zero means there is no maximum.
    std::uint32_t image_count = limits.minImageCount + 1;
    if (limits.maxImageCount != 0) {
      image_count = std::min(image_count, limits.maxImageCount);
    }
    const auto format = choose_format(gpu.getSurfaceFormatsKHR(surface));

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
                    .compositeAlpha = choose_composite_alpha(limits.supportedCompositeAlpha),
                    // FIFO is vertical sync: frames are shown in order, one per display
                    // refresh. It is the one mode every driver must support.
                    .presentMode = vk::PresentModeKHR::eFifo,
                    .clipped = vk::True,
                    // Handing over the old swapchain lets the driver reuse its
                    // resources. It also takes the window from it: the old one
                    // can show the frames it already has and no new ones.
                    .oldSwapchain = previous,
                }};
    if (!m_replaced.empty()) {
      m_replaced.back().superseded = true;
    }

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
    vk::PresentInfoKHR info{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &*m_images[index].drawn,
        .swapchainCount = 1,
        .pSwapchains = &*m_swapchain,
        .pImageIndices = &index,
    };
    // With present fences, each frame shown takes a fence along, which the
    // driver signals when the work this call queues is done, its wait on the
    // `drawn` semaphore included. The fence is attached through pNext,
    // Vulkan's way of adding to a structure what an extension brings.
    vk::Fence fence;
    vk::SwapchainPresentFenceInfoEXT fences;
    if (m_device->present_fences()) {
      collect();
      if (m_spare_fences.empty()) {
        m_spare_fences.emplace_back(m_device->handle(), vk::FenceCreateInfo{});
      }
      // Counted as out before the call: after a failure there is no telling
      // whether the driver took it.
      m_presents.push_back(std::move(m_spare_fences.back()));
      m_spare_fences.pop_back();
      fence = *m_presents.back();
      fences = vk::SwapchainPresentFenceInfoEXT{.swapchainCount = 1, .pFences = &fence};
      info.pNext = &fences;
    }
    return m_device->queue().presentKHR(info) == vk::Result::eSuccess;
  } catch (const vk::OutOfDateKHRError &) {
    return false;
  } catch (...) {
    rethrow_as_gfx_error("presenting a frame");
  }
}

} // namespace airship::gfx
