export module airship.gfx:jitter;

import std;
import glm;

export namespace airship::gfx {

// Smooth edges are to come from "temporal anti-aliasing": each frame the whole
// picture is drawn a fraction of a pixel to one side, a different fraction
// every time, and the last several frames are averaged. A pixel that an edge
// cuts through then lands sometimes one side of it and sometimes the other,
// and the average is the share of the pixel the edge covers.
// docs/notes/anti-aliasing.md has the whole of it. This file is the part that
// needs no GPU: which fractions, and how a view is moved by one.

// The `index`th number of the Halton sequence in `base`: the digits of
// `index`, written in that base, turned round about the point. In base 2 it
// runs 1/2, 1/4, 3/4, 1/8, 5/8, 3/8, 7/8: every number lands in the widest gap
// the ones before it left, so that any run of them is spread evenly from 0 to
// 1 without ever lining up. Index 0 gives 0. A float keeps 24 digits in base
// 2, so an index past 16 million can round up to 1 itself. Throws Error if
// the base is less than 2.
[[nodiscard]] float halton(std::uint32_t index, std::uint32_t base);

// The longest cycle of spots there may be (jitter_offset). Far more than is
// of use: the average only remembers the last ten or twenty frames. The
// limit is there because a float cannot tell very many Halton numbers apart,
// and up to this many it can, with room to spare: the closest two are a
// 2048th of a pixel apart across and a 2187th down.
inline constexpr std::uint32_t longest_jitter_cycle = 1024;

// How far to move the picture in a frame, in pixels: from -0.5 up to, and
// not, 0.5 each way, so that it is always the same pixel that is drawn, only
// from a different spot inside it. The spots are the Halton sequence in base 2
// across and base 3 down, which is what Bevy and Godot use; in two different
// bases no two spots of a cycle share a row or a column. They come round
// again after `cycle` frames. Throws Error if the cycle is nothing or longer
// than longest_jitter_cycle.
[[nodiscard]] glm::vec2 jitter_offset(std::uint64_t frame, std::uint32_t cycle);

// A view's matrix (View::view_projection) changed so that everything it draws
// lands `pixels` further right and down in a picture `size` pixels across and
// down, however far away it is. Depths are unchanged. Throws Error if the
// picture has no width or no height.
[[nodiscard]] glm::mat4 jittered(const glm::mat4 &view_projection, glm::vec2 pixels,
                                 glm::uvec2 size);

} // namespace airship::gfx
