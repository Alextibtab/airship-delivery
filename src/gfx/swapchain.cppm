export module airship.gfx:swapchain;

import std;
import vulkan;
import airship.core;
import :device;

export namespace airship::gfx {

// The images a window shows. The GPU draws to one while the display shows
// another, and presenting swaps them. The images belong to the windowing system,
// which is why they are asked for (acquire) and handed back (present) every frame.
//
// A swapchain is built for one window size. After a resize it must be recreated.

// Why Swapchain::acquire could not hand out an image.
enum class AcquireFailure {
  // No image became free in time, which happens on some systems while the window
  // is hidden. Nothing is wrong; try again on a later frame.
  NotReady,
  // The swapchain no longer fits the window and has to be recreated first.
  OutOfDate,
};

class Swapchain {
public:
  struct Image {
    vk::Image image;
    // A view says how an image is to be used: here, all of it, as a colour target.
    vk::raii::ImageView view;
    // Signalled by the GPU when drawing to this image has finished, so that it
    // is not shown half drawn.
    vk::raii::Semaphore drawn;
  };

  // The device must have been created with a surface, and must outlive this.
  Swapchain(const Device &device, core::Extent size);
  // Gives the display a moment to finish with the last frames it was handed,
  // then destroys everything. The caller has already waited for the drawing.
  ~Swapchain();
  Swapchain(const Swapchain &) = delete;
  Swapchain &operator=(const Swapchain &) = delete;

  // Rebuilds the images for a new window size. The images being replaced may
  // still be in use, by a frame the GPU is drawing or by the display. Where
  // the driver has present fences (Device::present_fences) they are set aside
  // and destroyed once those say so, and nothing waits. Otherwise this waits
  // for the GPU to finish first. docs/notes/vulkan.md, "Replacing the
  // swapchain", has the reasoning.
  void recreate(core::Extent size);

  // False while the window has no area, as when it is minimised on Windows.
  // There are no images then and nothing can be drawn.
  [[nodiscard]] bool drawable() const { return !m_images.empty(); }
  [[nodiscard]] vk::Extent2D extent() const { return m_extent; }
  // The pixel format of the images. Only meaningful while drawable(), and a
  // rebuild may change it, so ask again after every recreate().
  [[nodiscard]] vk::Format format() const { return m_format; }
  [[nodiscard]] const Image &image(std::uint32_t index) const { return m_images[index]; }

  // Asks for the next image to draw to and returns its index. `available` is
  // signalled once the image can really be drawn to. Waits a tenth of a second
  // at most, so that the caller keeps control when no image is being handed out.
  [[nodiscard]] std::expected<std::uint32_t, AcquireFailure> acquire(vk::Semaphore available);

  // Queues the image to be shown once its `drawn` semaphore is signalled. Returns
  // false if the swapchain should be recreated before the next frame.
  [[nodiscard]] bool present(std::uint32_t index);

private:
  // A swapchain that has been replaced, kept until nothing uses it any more.
  // Members are destroyed last to first: the fences, the views and semaphores,
  // and then the swapchain whose images the views are of.
  struct Replaced {
    vk::raii::SwapchainKHR swapchain;
    std::vector<Image> images;
    // One for each frame shown through it that is not yet known to be finished.
    std::vector<vk::raii::Fence> presents;
    // Whether a new swapchain has been made from this one. Until then Vulkan
    // counts it as the window's current swapchain, a window can have only one,
    // and so it has to stay to be handed to the next (`oldSwapchain`).
    bool superseded = false;
  };

  // Looks at the present fences without waiting. Those of the current
  // swapchain that have been signalled are kept for reuse, and a replaced
  // swapchain whose fences have all been signalled is retired to the device's
  // queue (Device::retired), which destroys it once no frame in flight can
  // still be drawing to it.
  void collect();

  const Device *m_device;
  vk::raii::SwapchainKHR m_swapchain{nullptr};
  vk::Extent2D m_extent;
  vk::Format m_format = vk::Format::eUndefined;
  std::vector<Image> m_images;
  // The three below are only used with present fences. First, a fence for each
  // frame shown through the current swapchain and not yet known to be finished.
  std::vector<vk::raii::Fence> m_presents;
  // Fences that have done their work and can be used again.
  std::vector<vk::raii::Fence> m_spare_fences;
  // Oldest first. Only the last can be one that is not superseded, and only
  // while there is no current swapchain.
  std::vector<Replaced> m_replaced;
};

} // namespace airship::gfx
