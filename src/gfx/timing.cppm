export module airship.gfx:timing;

import std;
import vulkan;
import :device;

export namespace airship::gfx {

// The passes a frame is drawn in, in the order they run. Each frame's time on
// the GPU is split among them (PassTimer).
enum class Pass : std::uint8_t {
  // The sun's maps (SunMap).
  Shadows,
  // The scene, to the picture of its own the renderer keeps.
  Scene,
  // How far each moving thing moved, for smooth edges (Movement).
  Movement,
  // Each frame mixed into the ones before it, for smooth edges (History).
  History,
  // The picture brought to the window, with the debug panel on top.
  Window,
};
inline constexpr std::size_t pass_count = 5;

// Each pass's name, for showing: in Pass's order.
inline constexpr std::array<std::string_view, pass_count> pass_names{"Shadows", "Scene", "Movement",
                                                                     "History", "To the window"};

// How long one frame took on the GPU, in milliseconds: each pass, in Pass's
// order, and the whole. A pass the frame did without (no shadows, or smooth
// edges off) took nothing.
struct PassTimes {
  std::array<double, pass_count> passes{};
  double total = 0.0;
};

// Times each pass of a frame on the GPU, without making the CPU wait for it.
//
// The GPU can write the time it has reached into a "query pool", a small
// table the CPU reads back later. A timestamp is written before the frame's
// first pass and after each pass; each pass's time is the difference between
// two. The numbers are only ready once the GPU has done the frame, so they
// are read when its slot comes round again, after its fence has been waited
// for (Renderer::draw_frame does that anyway): the times shown are a couple
// of frames old, and nothing waits for them. docs/notes/vulkan.md ("Timing
// the GPU") has more.
//
// Each frame in flight has its own row of the table, so that one frame's
// times are not written over by the next while they are still to be read.
// The device must outlive this.
class PassTimer {
public:
  // `slots` is how many frames can be in flight at once.
  PassTimer(const Device &device, std::uint32_t slots);

  // Whether this GPU can time its work at all. Vulkan lets a GPU say no, and
  // then nothing is written or read and `read` never has anything.
  [[nodiscard]] bool available() const { return m_period > 0.0; }

  // Records, at the start of a frame's commands and outside any pass, that
  // the frame in `slot` begins: its row of the table is cleared and the first
  // time written.
  void begin(const vk::raii::CommandBuffer &commands, std::uint32_t slot);
  // Records that `pass` has ended, after its commands and outside any pass.
  // Every pass is ended once per frame, in Pass's order, including those the
  // frame did without: those take no time.
  void end(const vk::raii::CommandBuffer &commands, std::uint32_t slot, Pass pass);

  // The times of the frame last recorded in `slot`, if the GPU has done it:
  // to be called once the slot's fence has been waited for. Nothing if the
  // slot has not been used, the GPU cannot time its work, or a time is not
  // there (a frame that failed before it was handed to the GPU).
  [[nodiscard]] std::optional<PassTimes> read(std::uint32_t slot) const;

private:
  static constexpr std::uint32_t stamps = pass_count + 1;

  const Device *m_device;
  vk::raii::QueryPool m_pool{nullptr};
  // Nanoseconds a tick of the GPU's clock lasts, or 0 if it has no clock.
  double m_period = 0.0;
  // Which bits of a time the GPU fills in; the rest are to be ignored.
  std::uint64_t m_valid_mask = 0;
  // Whether each slot's row has been cleared once: a row never cleared must
  // not be read.
  std::vector<bool> m_cleared;
};

} // namespace airship::gfx
