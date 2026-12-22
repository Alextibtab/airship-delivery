// airship.ui:theme: what the debug panels look like, as numbers in one place.
// Nothing here knows about Dear ImGui; ui.cpp turns a Theme into ImGui's own
// settings once, when the overlay is made (docs/notes/ui.md, "The look").
export module airship.ui:theme;

import std;

export namespace airship::ui {

// A colour as a design gives it: red, green and blue from 0 to 1, encoded as
// sRGB, which is what a colour picker and a hex code mean.
struct Colour {
  float red{};
  float green{};
  float blue{};
};

// A colour from its hex code, written 0xRRGGBB.
[[nodiscard]] constexpr Colour hex(std::uint32_t code) {
  constexpr auto part = [](std::uint32_t byte) {
    return static_cast<float>(byte & 0xFFU) / 255.0F;
  };
  return {.red = part(code >> 16U), .green = part(code >> 8U), .blue = part(code)};
}

// The look of the debug panels. The defaults are the look the game ships
// with; change a number here, or hand ui::Overlay another Theme, to try one.
//
// The colours follow the rule aircraft cockpit displays keep, so that a
// colour says what kind of thing a number is and is not decoration:
//   - white for words: the names of things,
//   - cyan for what the person at the controls can set,
//   - green for what is measured, while it is within its limits,
//   - amber for what is over a limit and wants looking at,
//   - red for what has failed.
// The grounds are dark and nearly grey on purpose: the panel sits over a
// scene whose colours are being judged, and a strongly coloured panel beside
// a picture changes how the picture's colours look.
struct Theme {
  // The panel itself.
  Colour panel = hex(0x1C2128);
  // What is set into the panel: the track of a slider, a box to type in, the
  // list of pages, a graph's ground.
  Colour well = hex(0x12161B);
  // What stands out of it: a button, the row the pointer is over.
  Colour raised = hex(0x2B323C);
  // Hairlines: a window's edge, the line of a heading.
  Colour rule = hex(0x3A434F);

  // Names and other words.
  Colour legend = hex(0xE6E3DA);
  // Words that matter less: notes under a control, a page with nothing in
  // this scene.
  Colour faint = hex(0x98A1AD);

  // A value that can be set, and the mark on what is chosen.
  Colour settable = hex(0x5CC9E6);
  // A measurement within its limits.
  Colour normal = hex(0x86D993);
  // A measurement over a limit, and the limit's own line on a graph.
  Colour caution = hex(0xF2B340);
  // Something that has failed.
  Colour warning = hex(0xEF5B4B);

  // The typefaces, as files under the game's assets folder: one for
  // everything, and a heavier one for headings and large figures. B612 was
  // drawn for aircraft cockpit screens, to be read at a glance at small sizes
  // (assets/CREDITS.md).
  std::string_view text_face = "fonts/B612-Regular.ttf";
  std::string_view heading_face = "fonts/B612-Bold.ttf";

  // Sizes of text, in pixels: ordinary text, notes, and the frame time at the
  // top of the debug panel.
  float text_size = 15.0F;
  float note_size = 13.0F;
  float figure_size = 26.0F;

  // How round corners are, in pixels: of a window, and of what is inside it.
  float window_rounding = 5.0F;
  float rounding = 3.0F;
  // The space between a window's edge and what is in it, and between one
  // control and the next, in pixels.
  float padding = 12.0F;
  float spacing = 7.0F;
};

} // namespace airship::ui
