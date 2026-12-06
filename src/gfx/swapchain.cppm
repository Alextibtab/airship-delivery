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

  // Waits for the GPU to finish, then rebuilds the images for a new window size.
  void recreate(core::Extent size);

  // False while the window has no area, as when it is minimised on Windows.
  // There are no images then and nothing can be drawn.
  [[nodiscard]] bool drawable() const { return !m_images.empty(); }
  [[nodiscard]] vk::Extent2D extent() const { return m_extent; }
  [[nodiscard]] const Image &image(std::uint32_t index) const { return m_images[index]; }

  // Asks for the next image to draw to and returns its index. `available` is
  // signalled once the image can really be drawn to. Returns nothing if the
  // swapchain no longer fits the window and has to be recreated first.
  [[nodiscard]] std::optional<std::uint32_t> acquire(vk::Semaphore available);

  // Queues the image to be shown once its `drawn` semaphore is signalled. Returns
  // false if the swapchain should be recreated before the next frame.
  [[nodiscard]] bool present(std::uint32_t index);

private:
  const Device *m_device;
  vk::raii::SwapchainKHR m_swapchain{nullptr};
  vk::Extent2D m_extent;
  std::vector<Image> m_images;
};

} // namespace airship::gfx
