export module airship.gfx:history;

import std;
import glm;
import vulkan;
import :device;
import :memory;
import :screen;

export namespace airship::gfx {

// Temporal anti-aliasing shows a running mix of the last several frames
// (docs/notes/anti-aliasing.md). The mixing is a full-screen pass
// (shaders/history.slang) that reads four pictures: the frame just drawn,
// the mix so far, which is called the history, and the frame's depths and how
// far each moving thing moved (gfx::Movement), which together say where in the
// last frame each of its pixels was.

// How many pictures that pass reads, for create_screen_source_layout: the new
// frame first, the history second, the depths third and how far things moved
// fourth.
inline constexpr std::uint32_t history_pictures = 4;

// The pass's settings as its shader reads them: push constants, which must
// match HistoryConstants in shaders/history.slang.
struct HistoryConstants {
  // Takes a place in the new frame to the same place in the frame before:
  // that frame's view and projection times the inverse of this one's, which
  // works on a pixel's place across and down, each from -1 to 1, and its
  // depth. As it is here, nothing has moved. The camera's matrices are meant
  // as they were before any moving for smooth edges (gfx::jittered).
  glm::mat4 back{1.0F};
  // How much of the result is the new frame, from 0 to 1. A tenth is usual
  // (Bevy's figure; Godot uses a sixteenth). At 1 the history is not read,
  // which is how the first frame is drawn, when there is none.
  float fresh_share = 1.0F;
  // How far the history may be from the new frame's nine pixels round the
  // same place before it is pulled in: this many standard deviations either
  // side of their mean. 1 is Bevy's figure. Less refuses more of the history,
  // which leaves fewer ghosts and smooths less.
  float spread = 1.0F;
};

// The matrix for HistoryConstants::back: takes a place in a frame drawn with
// the view and projection `now` to the same place in the frame before, drawn
// with `before`. It is `before` times the inverse of `now`: back from the
// screen to the world, and forward to the screen as it was.
//
// Two matrices that are the same give exactly the matrix that changes
// nothing, and not one a rounding away from it. A `now` that cannot be
// turned back (a view with no size cannot) gives a matrix that is not made
// of numbers, which the pass takes to mean there is no history.
[[nodiscard]] glm::mat4 back_to(const glm::mat4 &before, const glm::mat4 &now);

// Throws Error unless a share and a spread are ones the pass can use: the
// share more than 0 and at most 1, the spread a number not below 0. For
// refusing settings before a frame is begun; History::mix checks too.
void check_mix(float fresh_share, float spread);

// What a History is built from.
struct HistoryOptions {
  // Compiled shaders/history.slang (see load_spirv).
  std::span<const std::uint32_t> code;
  // The picture each new frame is drawn to, its size and its pixel format.
  // The history is kept at the same size and in the same format.
  vk::ImageView fresh;
  // The depths the new frame was drawn with, the same size: 1 at the camera
  // and 0 infinitely far away, as the renderer keeps them. Only the first
  // part of each pixel is read, so a test may hand over a plain picture.
  vk::ImageView depth;
  // How far each thing that moved by itself went, the same size
  // (Movement::picture): across and down, in pictures, in the first two parts
  // of each pixel.
  vk::ImageView moved;
  vk::Extent2D extent;
  vk::Format format = vk::Format::eUndefined;
  // From create_screen_sampler. Must outlive the history.
  vk::Sampler sampler;
};

// The mix of the frames so far, and the pass that mixes each new one in.
//
// It keeps two pictures and draws to them in turn: each frame reads the one
// drawn last time as the history and draws the new mix to the other, because
// a picture cannot be read and drawn to at once. The one just drawn is what
// goes to the screen, and is the next frame's history.
//
// The device, the picture behind `fresh` and the sampler must outlive it, and
// the GPU must have finished any work that uses it before it is destroyed.
class History {
public:
  // Throws Error if the pictures or the pass cannot be made.
  History(const Device &device, const HistoryOptions &options);

  // Records the pass: mixes the new frame into the history, `fresh_share` of
  // the one to the rest of the other, with the history first held to within
  // `spread` standard deviations of the new frame's neighbourhood
  // (HistoryConstants). The history is read from where each place was a frame
  // ago, which `back` says; left out, nothing has moved. A place that was not
  // in the last frame is shown as the new frame has it. The first time, and
  // the first time after `forget`, there is no history and the whole new
  // frame is shown alone.
  //
  // The new frame's picture and its depths must be in the layout for being
  // read by a shader, and no rendering may be going on. Returns which of the two pictures now
  // holds the mix, 0 or 1; it is left in the layout for being read by a
  // shader. Sets the viewport and the scissor to the whole picture.
  //
  // Which picture is the history is settled here, when the pass is recorded,
  // not when the GPU runs it. So the commands must be run, in the order they
  // were recorded. If a recording is thrown away instead, call `forget`: the
  // picture this said would hold the mix was never drawn.
  //
  // Throws Error unless the share is more than 0 and at most 1 and the spread
  // is a number not below 0.
  std::size_t mix(const vk::raii::CommandBuffer &commands, float fresh_share, float spread,
                  const glm::mat4 &back = glm::mat4{1.0F});

  // Drops what has been mixed so far, so that the next frame starts again.
  // For when what is drawn has nothing to do with what was drawn before: a
  // different scene, or a camera that has jumped.
  void forget() { m_remembers = false; }
  // Whether the next frame has a history to be mixed into.
  [[nodiscard]] bool remembers() const { return m_remembers; }

  // The two pictures. Both can be read by a shader and copied out of.
  [[nodiscard]] const Image &picture(std::size_t which) const { return m_pictures.at(which); }

private:
  vk::raii::DescriptorSetLayout m_layout;
  ScreenPass m_pass;
  std::array<Image, 2> m_pictures;
  // What the pass reads when picture 0, or picture 1, is the history: the new
  // frame, that picture and the depths.
  std::array<ScreenSource, 2> m_sources;
  vk::Extent2D m_extent;
  // Which picture was drawn last, and whether anything has been yet.
  std::size_t m_latest = 0;
  bool m_remembers = false;
};

} // namespace airship::gfx
