export module airship.gfx:history;

import std;

export namespace airship::gfx {

// Temporal anti-aliasing shows a running mix of the last several frames
// (docs/notes/anti-aliasing.md). The mixing is a full-screen pass
// (shaders/history.slang) that reads two pictures: the frame just drawn and
// the mix so far, which is called the history.

// How many pictures that pass reads, for create_screen_source_layout: the new
// frame first and the history second.
inline constexpr std::uint32_t history_pictures = 2;

// The pass's settings as its shader reads them: push constants, which must
// match HistoryConstants in shaders/history.slang.
struct HistoryConstants {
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

} // namespace airship::gfx
