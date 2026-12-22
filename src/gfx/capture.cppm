export module airship.gfx:capture;

import std;
import vulkan;
import airship.core;
import :device;
import :memory;

export namespace airship::gfx {

// A picture as plain numbers, for writing to a file: its rows from the top,
// and in each row four bytes a pixel, red, green, blue and alpha. The bytes
// are as a screen is sent them (sRGB), not linear light, which is what an
// image file holds too. Alpha is always 255: a picture of a frame has no
// see-through parts.
struct Pixels {
  core::Extent size;
  std::vector<std::uint8_t> rgba;
};

// Whether a frame drawn in this format can be kept as a picture: the four
// usual formats of a window's images, a byte for each of blue, green, red and
// alpha or the same with red first, sRGB or plain. A window with ten bits a
// colour, or an HDR one, is not kept yet.
[[nodiscard]] bool can_capture(vk::Format format);

// A frame kept as a picture ("a capture"): what goes to the window is drawn a
// second time, to an image of the capture's own, and that image is copied to
// memory the CPU can read.
//
// A second time, and not read from the window's own image, for two reasons.
// The window's image has the debug panel drawn over it, and a picture of a
// problem should not have a panel covering the problem. And a window's images
// need not allow being copied from at all.
//
// The image is also one a shader can read, so the picture can be shown: in
// the debug panel, say, to see what was caught.
class Capture {
public:
  // Throws Error if a frame of this format cannot be kept (can_capture), or
  // the extent has no area, or the memory cannot be had.
  Capture(const Device &device, vk::Extent2D extent, vk::Format format);

  [[nodiscard]] vk::Extent2D extent() const { return m_image.extent(); }
  [[nodiscard]] vk::Format format() const { return m_image.format(); }
  // The picture for a shader to read. Until the first `record` has run it
  // holds nothing worth showing.
  [[nodiscard]] vk::ImageView view() const { return m_image.view(); }

  // Records the keeping of one frame: begins a round of drawing to the image,
  // with the viewport covering all of it, calls `draw`, which is to draw the
  // picture, ends the round, and copies the image to the CPU's memory. The
  // image is left in the layout a shader reads from.
  //
  // `clear` is what the image holds before `draw`, as red, green, blue and
  // alpha from 0 to 1. A `draw` that covers every pixel hides it.
  void record(const vk::raii::CommandBuffer &commands, std::array<float, 4> clear,
              const std::function<void()> &draw);

  // The picture last kept. The GPU must have finished the commands `record`
  // wrote: the caller waits for them. Throws Error if nothing has been kept.
  [[nodiscard]] Pixels pixels() const;

private:
  Image m_image;
  // Where the image is copied to: four bytes a pixel, in the image's order.
  Buffer m_copy;
  bool m_recorded = false;
};

} // namespace airship::gfx
