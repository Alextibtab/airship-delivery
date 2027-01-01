module;

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

module airship.ui;

import std;
import vulkan;
import airship.gfx;
import airship.platform;
import airship.sim;

namespace airship::ui {

// A Theme as ImGui takes it. ImGui's own settings (ImGuiStyle) hold what its
// ready-made controls are drawn with; this holds the theme's colours by name
// as well, for what the panel draws itself and for text in a colour that
// means something.
struct Look {
  ImVec4 panel;
  ImVec4 well;
  ImVec4 raised;
  ImVec4 rule;
  ImVec4 legend;
  ImVec4 faint;
  ImVec4 settable;
  ImVec4 normal;
  ImVec4 caution;
  ImVec4 warning;
  // The heavier typeface. The ordinary one is ImGui's default font, and needs
  // no name.
  ImFont *heading = nullptr;
  float note_size{};
  float figure_size{};
};

namespace {

// ImGui's colours are sRGB values, but it writes them to the window unconverted,
// and the window's image expects linear ones (see docs/notes/vulkan.md, Colour).
// Converting each colour once makes panels look as designed. Blending of
// see-through parts is still slightly off, which is fine for a debug UI.
float srgb_to_linear(float encoded) {
  return encoded <= 0.04045F ? encoded / 12.92F : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

// A theme's colour as ImGui is to be given it, covering what is under it by
// `cover`: 1 hides it, 0 leaves it showing.
ImVec4 paint(Colour colour, float cover = 1.0F) {
  return {srgb_to_linear(colour.red), srgb_to_linear(colour.green), srgb_to_linear(colour.blue),
          cover};
}

// The colour `share` of the way from one to another.
ImVec4 between(const ImVec4 &from, const ImVec4 &to, float share) {
  return {std::lerp(from.x, to.x, share), std::lerp(from.y, to.y, share),
          std::lerp(from.z, to.z, share), std::lerp(from.w, to.w, share)};
}

// The same colour, covering what is under it by `cover`.
ImVec4 thinned(ImVec4 colour, float cover) {
  colour.w = cover;
  return colour;
}

// Reads a typeface for ImGui from a file under the assets folder. ImGui keeps
// a typeface as outlines and draws its letters at whatever size is asked for
// when they are first needed, so no size is given here.
ImFont *load_face(const std::filesystem::path &assets, std::string_view name) {
  const std::filesystem::path file = assets / name;
  // Looked for first, so that a file that is not there is told from one that
  // cannot be read.
  if (!std::filesystem::is_regular_file(file)) {
    throw Error{std::format("The debug UI's typeface is missing: {}", file.string())};
  }
  // ImGui wants the path as UTF-8, whatever the system's own encoding is.
  const std::u8string encoded = file.u8string();
  const std::string utf8{encoded.begin(), encoded.end()};
  // Left to itself ImGui answers a file it cannot read with an assertion,
  // which in a debug build ends the game without saying which file. With
  // this flag it hands back nothing instead, and the game says which.
  ImFontConfig settings;
  settings.Flags = ImFontFlags_NoLoadError;
  ImFont *face = ImGui::GetIO().Fonts->AddFontFromFileTTF(utf8.c_str(), 0.0F, &settings);
  if (face == nullptr) {
    throw Error{std::format("The debug UI's typeface could not be read: {}", file.string())};
  }
  return face;
}

// Turns a theme into ImGui's settings and a Look. ImGui's settings are one
// table of colours, a slot for each part of each ready-made control, and a
// list of sizes; a theme has far fewer colours than the table has slots, so
// most slots are one of the theme's colours or something between two.
Look apply(const Theme &theme, const std::filesystem::path &assets) {
  // The first typeface loaded is the one ImGui uses unless told otherwise.
  load_face(assets, theme.text_face);
  Look look{
      .panel = paint(theme.panel),
      .well = paint(theme.well),
      .raised = paint(theme.raised),
      .rule = paint(theme.rule),
      .legend = paint(theme.legend),
      .faint = paint(theme.faint),
      .settable = paint(theme.settable),
      .normal = paint(theme.normal),
      .caution = paint(theme.caution),
      .warning = paint(theme.warning),
      .heading = load_face(assets, theme.heading_face),
      .note_size = theme.note_size,
      .figure_size = theme.figure_size,
  };

  // ImGui's dark theme first, converted like ours, for the slots not set
  // below: parts of ImGui the panels do not use yet.
  ImGui::StyleColorsDark();
  ImGuiStyle &style = ImGui::GetStyle();
  const std::span<ImVec4> slots{style.Colors};
  for (ImVec4 &colour : slots) {
    colour = {srgb_to_linear(colour.x), srgb_to_linear(colour.y), srgb_to_linear(colour.z),
              colour.w};
  }
  const ImVec4 nothing{0.0F, 0.0F, 0.0F, 0.0F};
  const ImVec4 lifted = between(look.raised, look.legend, 0.12F);
  const ImVec4 pressed = between(look.raised, look.legend, 0.24F);
  slots[ImGuiCol_Text] = look.legend;
  slots[ImGuiCol_TextDisabled] = look.faint;
  slots[ImGuiCol_WindowBg] = look.panel;
  slots[ImGuiCol_ChildBg] = nothing;
  slots[ImGuiCol_PopupBg] = look.raised;
  slots[ImGuiCol_Border] = look.rule;
  slots[ImGuiCol_BorderShadow] = nothing;
  slots[ImGuiCol_FrameBg] = look.well;
  slots[ImGuiCol_FrameBgHovered] = between(look.well, look.raised, 0.6F);
  slots[ImGuiCol_FrameBgActive] = look.raised;
  slots[ImGuiCol_TitleBg] = look.well;
  slots[ImGuiCol_TitleBgActive] = look.well;
  slots[ImGuiCol_TitleBgCollapsed] = look.well;
  slots[ImGuiCol_MenuBarBg] = look.well;
  slots[ImGuiCol_ScrollbarBg] = nothing;
  slots[ImGuiCol_ScrollbarGrab] = look.rule;
  slots[ImGuiCol_ScrollbarGrabHovered] = between(look.rule, look.legend, 0.25F);
  slots[ImGuiCol_ScrollbarGrabActive] = between(look.rule, look.legend, 0.45F);
  slots[ImGuiCol_CheckMark] = look.settable;
  slots[ImGuiCol_SliderGrab] = look.settable;
  slots[ImGuiCol_SliderGrabActive] = between(look.settable, look.legend, 0.5F);
  slots[ImGuiCol_Button] = look.raised;
  slots[ImGuiCol_ButtonHovered] = lifted;
  slots[ImGuiCol_ButtonActive] = pressed;
  slots[ImGuiCol_Header] = look.raised;
  slots[ImGuiCol_HeaderHovered] = lifted;
  slots[ImGuiCol_HeaderActive] = pressed;
  slots[ImGuiCol_Separator] = look.rule;
  slots[ImGuiCol_SeparatorHovered] = thinned(look.settable, 0.6F);
  slots[ImGuiCol_SeparatorActive] = look.settable;
  slots[ImGuiCol_ResizeGrip] = look.rule;
  slots[ImGuiCol_ResizeGripHovered] = thinned(look.settable, 0.6F);
  slots[ImGuiCol_ResizeGripActive] = look.settable;
  slots[ImGuiCol_InputTextCursor] = look.legend;
  slots[ImGuiCol_Tab] = look.well;
  slots[ImGuiCol_TabHovered] = lifted;
  slots[ImGuiCol_TabSelected] = look.raised;
  slots[ImGuiCol_TabSelectedOverline] = look.settable;
  slots[ImGuiCol_TabDimmed] = look.well;
  slots[ImGuiCol_TabDimmedSelected] = look.raised;
  slots[ImGuiCol_PlotLines] = look.normal;
  slots[ImGuiCol_PlotLinesHovered] = look.legend;
  slots[ImGuiCol_PlotHistogram] = look.normal;
  slots[ImGuiCol_PlotHistogramHovered] = look.legend;
  slots[ImGuiCol_TextSelectedBg] = thinned(look.settable, 0.35F);
  slots[ImGuiCol_NavCursor] = look.settable;
  slots[ImGuiCol_DragDropTarget] = look.caution;

  // The spaces inside a control are a little less than the theme's space
  // between controls, and never less than none: a theme with no spacing
  // would otherwise ask ImGui for boxes shorter than their words.
  const auto less = [&theme](float by) { return std::max(0.0F, theme.spacing - by); };
  style.WindowPadding = {theme.padding, theme.padding};
  style.FramePadding = {theme.spacing + 1.0F, less(2.0F)};
  style.ItemSpacing = {theme.spacing + 1.0F, theme.spacing};
  style.ItemInnerSpacing = {less(1.0F), less(3.0F)};
  style.WindowRounding = theme.window_rounding;
  style.ChildRounding = theme.rounding;
  style.PopupRounding = theme.rounding;
  style.FrameRounding = theme.rounding;
  style.ScrollbarRounding = theme.rounding;
  style.TabRounding = theme.rounding;
  // The part of a slider that is dragged: a narrow bar, like the pointer of
  // a tape gauge.
  style.GrabRounding = 1.0F;
  style.GrabMinSize = 5.0F;
  style.ScrollbarSize = 11.0F;
  style.WindowBorderSize = 1.0F;
  style.PopupBorderSize = 1.0F;
  style.ChildBorderSize = 0.0F;
  style.FrameBorderSize = 0.0F;
  // A window's title at the left, a heading's line running on from its words.
  style.WindowTitleAlign = {0.0F, 0.5F};
  style.SeparatorTextAlign = {0.0F, 0.5F};
  style.SeparatorTextBorderSize = 1.0F;
  style.SeparatorTextPadding = {0.0F, theme.spacing};
  // The size text is drawn at unless a part of a panel asks for another.
  style.FontSizeBase = theme.text_size;
  return look;
}

// ImGui's Vulkan code calls this with the result of every Vulkan call it makes.
// That is the only way it reports a failure: its own functions return nothing
// and carry on. The overlay leaves the address of a vk::Result in ImGui's slot
// for application data, and a failure is recorded there, for
// Overlay::throw_if_backend_failed to turn into an exception once ImGui returns.
// (Throwing from here would unwind through ImGui's own code.)
void report_vulkan_result(VkResult result) {
  // Negative codes are errors. Positive ones, such as "incomplete", are not.
  if (result >= 0) {
    return;
  }
  if (auto *failure = static_cast<vk::Result *>(ImGui::GetIO().UserData)) {
    *failure = static_cast<vk::Result>(result);
  }
}

void text(std::string_view line) {
  ImGui::TextUnformatted(line.data(), line.data() + line.size());
}

// Words in one of the look's colours.
void text(const ImVec4 &colour, std::string_view line) {
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  text(line);
  ImGui::PopStyleColor();
}

// The height of a line of ordinary text. Every width and height the panel
// lays out is a multiple of it, so the panel keeps its proportions if the
// theme's text is made larger.
float em() {
  return ImGui::GetStyle().FontSizeBase;
}

// A colour as the lists of shapes take it: four bytes in one number.
ImU32 ink(const ImVec4 &colour) {
  return ImGui::ColorConvertFloat4ToU32(colour);
}

// What is said under a control about it: smaller, fainter, and wrapped at
// the page's width. PushFont with no typeface keeps the one in use and
// changes only its size.
void note(const Look &look, std::string_view words) {
  ImGui::PushFont(nullptr, look.note_size);
  ImGui::PushStyleColor(ImGuiCol_Text, look.faint);
  ImGui::PushTextWrapPos(0.0F);
  text(words);
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

// The name of a group of controls on a page, in the heavier typeface, with a
// line running on from it to the page's edge.
void heading(const Look &look, const char *words) {
  ImGui::PushFont(look.heading, 0.0F);
  ImGui::SeparatorText(words);
  ImGui::PopFont();
}

// The debug panel's sizes, in ems: how wide and tall it opens, how wide the
// list of its pages is, and how far from a page's left edge its controls
// start, the column before them holding their names. The panel opens narrow
// enough to leave the middle of a small window clear: tools/render-smoke.sh
// looks at the scene from 519 pixels across in a window of 1280.
constexpr float panel_width = 33.0F;
constexpr float panel_height = 43.0F;
constexpr float page_list_width = 7.5F;
constexpr float name_column = 9.0F;

// Begins a row of a page: the name at the left, and the control that comes
// next put in the column beside it and made to fill the rest of the row.
//
// Left to itself ImGui writes a control's name to the right of it and gives
// every control the same width, so the names start level and the page's right
// edge is ragged with them. Names in a column of their own read as a list,
// and the controls can be as wide as the page allows. The control is then
// given a name ImGui does not draw: one that starts with "##", which it uses
// only to tell the control from the others.
void row(const char *name) {
  // Lowers the words to where a control's own words sit, a little below the
  // control's top.
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(name);
  ImGui::SameLine(name_column * em());
  // A width below zero is measured back from the right edge: this is "all of
  // the rest".
  ImGui::SetNextItemWidth(-std::numeric_limits<float>::min());
}

// A row that only reports. The words are in a colour that says what they are
// (Theme): green for a measurement, amber for one over its limit.
void readout(const char *name, std::string_view value, const ImVec4 &colour) {
  ImGui::TextUnformatted(name);
  ImGui::SameLine(name_column * em());
  ImGui::PushTextWrapPos(0.0F);
  text(colour, value);
  ImGui::PopTextWrapPos();
}

// A button in the controls' column, for what a row of its own would have no
// name for: "put these back as they were".
bool action(const char *words) {
  ImGui::SetCursorPosX(name_column * em());
  return ImGui::Button(words);
}

// Draws a slider's track, tinted from its left end as far as its value, with
// a brighter line at the tint's end: how much of its range a value takes can
// then be seen without reading it. ImGui's own slider is a plain box with a
// block in it, the "grab", and its number is written across both, where the
// block makes it hard to read. So the slider that follows is drawn over this
// track with a box and a grab that are see-through (slider_box), and only
// its number is seen, on top of the tint.
//
// `share` is how far along the value is, from 0 to 1, and `grab` the unseen
// grab's width: ImGui keeps the grab two pixels inside the track and places
// it by its middle, which is where the pointer holds it and the tint ends.
void track(const Look &look, float share, float grab) {
  constexpr float inset = 2.0F;
  const ImVec2 from = ImGui::GetCursorScreenPos();
  // The width the next control will have, as row() has just set it, and the
  // height every control with a box has.
  const ImVec2 to{from.x + ImGui::CalcItemWidth(), from.y + ImGui::GetFrameHeight()};
  const float along = std::clamp(share, 0.0F, 1.0F) * (to.x - from.x - (2.0F * inset) - grab);
  const float rounding = ImGui::GetStyle().FrameRounding;
  // Every window has a list of shapes that are drawn with it, in the order
  // they are added, and anything may add to it.
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(from, to, ink(look.well), rounding);
  const float end = from.x + inset + (0.5F * grab) + along;
  draw->AddRectFilled(from, ImVec2{end, to.y}, ink(between(look.well, look.settable, 0.22F)),
                      rounding, ImDrawFlags_RoundLeft);
  draw->AddRectFilled(ImVec2{end - 2.0F, from.y}, ImVec2{end, to.y},
                      ink(between(look.well, look.settable, 0.7F)));
}

// The colours for a slider drawn over a track: a box that shows the track
// through it, a little lighter under the pointer, no grab to be seen, and the
// number in the colour of what can be set (Theme::settable). Each is "pushed"
// for what is drawn until slider_box_done "pops" them: ImGui's way of
// changing a setting for a while.
void slider_box(const Look &look) {
  const ImVec4 nothing{0.0F, 0.0F, 0.0F, 0.0F};
  ImGui::PushStyleColor(ImGuiCol_FrameBg, nothing);
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, thinned(look.legend, 0.03F));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, thinned(look.legend, 0.06F));
  ImGui::PushStyleColor(ImGuiCol_SliderGrab, nothing);
  ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, nothing);
  ImGui::PushStyleColor(ImGuiCol_Text, look.settable);
}

void slider_box_done() {
  ImGui::PopStyleColor(6);
}

// A slider for a number that must stay a number in its range. It returns
// true on the frame its value was changed, as ImGui's own does.
//
// Ctrl and click turns a slider into a box to type in, and ImGui takes any
// text there that C's own reading of numbers takes, which includes "nan".
// Its "always clamp" flag does not help: it compares the value with the two
// ends, and something that is not a number is neither below the one nor
// above the other. What comes of it depends on where the value goes: a sun
// with no direction and a bump strength that is not a number are refused by
// the renderer with an exception (gfx::FrameConstants::from), which would
// end the game over a typing slip.
//
// So the slider is given a copy, and the copy is kept only if it passes the
// test that the clamp should have been. The slider shows the kept value
// again on the next frame.
//
//
// `scale` is how the numbers are laid along the slider: evenly, or by their
// size (Scale::BySize, a "logarithmic" slider), where each step along it
// multiplies the number instead of adding to it. That is for a number worth
// setting anywhere from one to thousands, which an even slider would give
// all its length to the thousands. Its least must be more than nothing.
enum class Scale : std::uint8_t { Even, BySize };

bool number_slider(const Look &look, const char *name, float &value, float least, float most,
                   const char *format, Scale scale = Scale::Even) {
  float edited = value;
  row(name);
  const bool by_size = scale == Scale::BySize;
  // How far along the slider the number is, for the bar behind it.
  const float along = by_size ? std::log(std::max(value, least) / least) / std::log(most / least)
                              : (value - least) / (most - least);
  track(look, along, ImGui::GetStyle().GrabMinSize);
  // The name goes into what ImGui tells this control apart by, since the
  // name it is given is the same for every slider.
  ImGui::PushID(name);
  slider_box(look);
  const ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp |
                                 (by_size ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None);
  const bool moved = ImGui::SliderFloat("##value", &edited, least, most, format, flags);
  slider_box_done();
  ImGui::PopID();
  if (!moved || !(edited >= least && edited <= most)) {
    return false;
  }
  value = edited;
  return true;
}

// The same for a whole number. Typed in with Ctrl and click, any number
// arrives, and one past the ends is not kept.
bool count_slider(const Look &look, const char *name, std::uint32_t &value, int least, int most,
                  const char *format) {
  int edited = static_cast<int>(value);
  row(name);
  // A slider of whole numbers has a grab as wide as one step, if that is
  // wider than the least a grab may be.
  const auto steps = static_cast<float>(most - least);
  const float grab =
      std::max((ImGui::CalcItemWidth() - 4.0F) / (steps + 1.0F), ImGui::GetStyle().GrabMinSize);
  track(look, (static_cast<float>(value) - static_cast<float>(least)) / steps, grab);
  ImGui::PushID(name);
  slider_box(look);
  const bool moved =
      ImGui::SliderInt("##value", &edited, least, most, format, ImGuiSliderFlags_AlwaysClamp);
  slider_box_done();
  ImGui::PopID();
  if (!moved || edited < least || edited > most) {
    return false;
  }
  value = static_cast<std::uint32_t>(edited);
  return true;
}

// A tick box in the controls' column. It returns true on the frame it is
// clicked, having already changed the bool it was given.
bool tick(const char *name, bool &on) {
  row(name);
  ImGui::PushID(name);
  // An edge round the box, which no other control has: an empty box this
  // small is otherwise hard to find on the panel.
  ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0F);
  const bool changed = ImGui::Checkbox("##value", &on);
  ImGui::PopStyleVar();
  ImGui::PopID();
  return changed;
}

// A control for a colour of light. The three numbers are linear, as the
// renderer uses them, not the sRGB numbers of a colour picker, and 1 is a
// screen's white. Light may be brighter than that, which the "HDR" flag
// allows: without it ImGui stops each number at 1. The little square beside
// them shows the colour as far as a screen can, because ImGui's colours reach
// the window unconverted (see above).
void light_colour(const Look &look, const char *name, glm::vec3 &colour) {
  std::array<float, 3> values{colour.r, colour.g, colour.b};
  row(name);
  ImGui::PushID(name);
  ImGui::PushStyleColor(ImGuiCol_Text, look.settable);
  const bool changed = ImGui::ColorEdit3("##value", values.data(),
                                         ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
  ImGui::PopStyleColor();
  ImGui::PopID();
  if (changed) {
    // A number typed in may be "nan" or "inf" (see number_slider). Neither is
    // an amount of light, and the colour is left as it was.
    if (!std::ranges::all_of(values, [](float value) { return std::isfinite(value); })) {
      return;
    }
    // The flag takes away the lower limit along with the upper one, so a drag
    // to the left would go below zero. There is no such thing as negative
    // light, and a tone-mapping curve given some may return anything.
    colour = glm::max(glm::vec3{values[0], values[1], values[2]}, glm::vec3{0.0F});
  }
}

// A slider for a number shown as a multiple of `unit`, for coefficients that
// are a few thousandths: the air's scattering per kilometre is shown in
// thousandths. The limits are in the shown units.
bool scaled_slider(const Look &look, const char *name, float &value, float unit, float least,
                   float most, const char *format) {
  float shown = value / unit;
  if (!number_slider(look, name, shown, least, most, format)) {
    return false;
  }
  value = shown * unit;
  return true;
}

// The same for each of red, green and blue, with one slider each.
bool scaled_colour(const Look &look, const char *name, glm::vec3 &value, float unit, float most) {
  bool moved = false;
  const std::array<const char *, 3> parts{"red", "green", "blue"};
  for (int part = 0; part < 3; ++part) {
    const std::string part_name =
        std::format("{}, {}", name, parts.at(static_cast<std::size_t>(part)));
    moved |= scaled_slider(look, part_name.c_str(), value[part], unit, 0.0F, most, "%.2f");
  }
  return moved;
}

// Where a light in the sky is, as a bearing and a height in degrees, the
// height from `lowest` to 89: short of straight overhead, where the bearing
// means nothing and would be lost. A widget returns true on the frame its
// value was changed, and only then is the direction written to: turning
// angles into a direction and back every frame would let rounding creep in.
void sky_direction(const Look &look, glm::vec3 &towards, float lowest) {
  const gfx::SkyAngles angles = gfx::sky_angles(towards);
  float bearing = glm::degrees(angles.bearing);
  float height = glm::degrees(angles.elevation);
  bool moved = number_slider(look, "Bearing", bearing, 0.0F, 360.0F, "%.0f degrees");
  moved |= number_slider(look, "Height", height, lowest, 89.0F, "%.0f degrees");
  if (moved) {
    towards = gfx::direction_towards(
        {.bearing = glm::radians(bearing), .elevation = glm::radians(height)});
  }
}

// Whether a time is over the budget by more than a tenth, which is what
// turns it amber: a frame that was a hair late is not worth an alarm.
bool over_budget(double milliseconds, double budget) {
  return budget > 0.0 && milliseconds > 1.1 * budget;
}

// The last few seconds of frame times as two lines on one ground, the CPU's
// in white and the GPU's in green, with the budget as an amber line across.
// The top is twice the budget, or more if a frame took longer, so the budget
// is half way up until something goes over.
//
// ImGui has a graph of its own (PlotLines), which draws one line and no
// limit. This one is drawn by hand on the window's list of shapes: Dummy
// takes the room in the layout and draws nothing, and the lines are added
// over where it is.
void frame_trace(const Look &look, const DebugStats &stats, ImVec2 size) {
  const ImVec2 corner = ImGui::GetCursorScreenPos();
  ImGui::Dummy(size);
  ImDrawList *draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(corner, ImVec2{corner.x + size.x, corner.y + size.y}, ink(look.well),
                      ImGui::GetStyle().FrameRounding);
  const auto largest = [](std::span<const float> times) {
    return times.empty() ? 0.0F : std::ranges::max(times);
  };
  const auto budget = static_cast<float>(stats.budget_milliseconds);
  const float longest = std::max(largest(stats.cpu_history), largest(stats.gpu_history));
  // Past twice the budget, a tenth more than the longest, so that it is not
  // drawn against the very top.
  const float top = longest > 2.0F * budget ? 1.1F * longest : 2.0F * budget;
  if (top <= 0.0F) {
    return;
  }
  constexpr float inset = 4.0F;
  const float left = corner.x + inset;
  const float right = corner.x + size.x - inset;
  const float bottom = corner.y + size.y - inset;
  const float height = size.y - (2.0F * inset);
  if (budget > 0.0F) {
    const float y = bottom - (height * budget / top);
    draw->AddLine(ImVec2{left, y}, ImVec2{right, y}, ink(thinned(look.caution, 0.7F)));
  }
  const auto line = [&](std::span<const float> times, const ImVec4 &colour) {
    if (times.size() < 2) {
      return;
    }
    std::vector<ImVec2> points;
    points.reserve(times.size());
    const float step = (right - left) / static_cast<float>(times.size() - 1);
    for (std::size_t frame = 0; frame < times.size(); ++frame) {
      points.emplace_back(left + (step * static_cast<float>(frame)),
                          bottom - (height * times[frame] / top));
    }
    draw->AddPolyline(points.data(), static_cast<int>(points.size()), ink(colour), 1.5F);
  };
  line(stats.gpu_history, look.normal);
  line(stats.cpu_history, look.legend);
  // Which line is which, in the lines' own colours, in the corner the lines
  // are least often in.
  ImGui::PushFont(nullptr, look.note_size);
  const ImVec2 words{left + 2.0F, corner.y + inset - 1.0F};
  draw->AddText(words, ink(look.legend), "CPU");
  draw->AddText(ImVec2{words.x + ImGui::CalcTextSize("CPU ").x + 4.0F, words.y}, ink(look.normal),
                "GPU");
  ImGui::PopFont();
}

// The top of the debug panel, there whichever page is open: how long the
// last frame took, large, in green or amber by whether it kept to the
// budget, and the trace of the last few seconds beside it.
void frame_header(const Look &look, const DebugStats &stats) {
  const double frames_per_second =
      stats.frame_milliseconds > 0.0 ? 1000.0 / stats.frame_milliseconds : 0.0;
  const bool late = over_budget(stats.frame_milliseconds, stats.budget_milliseconds);
  // A group is laid out as one thing: the trace is put beside all of it, and
  // made as tall.
  ImGui::BeginGroup();
  ImGui::PushFont(look.heading, look.figure_size);
  text(late ? look.caution : look.normal, std::format("{:.2f} ms", stats.frame_milliseconds));
  ImGui::PopFont();
  note(look, std::format("{:.0f} frames a second", frames_per_second));
  ImGui::EndGroup();
  const float tall = ImGui::GetItemRectSize().y;
  // A fixed place for the trace, so that it does not shift as the figure's
  // digits change width.
  ImGui::SameLine(ImGui::GetStyle().WindowPadding.x + (8.5F * em()));
  frame_trace(look, stats, ImVec2{ImGui::GetContentRegionAvail().x, tall});
}

// A list that drops down to pick the scene from, with what the scene shown is
// for under it. A "combo" in ImGui is a box showing the present choice that
// opens into a list: BeginCombo returns true while the list is open, and only
// then are its rows described. As with a slider, there is no "choice made"
// event: Selectable returns true on the frame its row is clicked.
void scene_chooser(const Look &look, SceneMenu &menu) {
  if (menu.current >= menu.titles.size()) {
    return;
  }
  // ImGui wants text that ends with a zero, which a string_view may not.
  const std::string shown{menu.titles[menu.current]};
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Scene");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-std::numeric_limits<float>::min());
  // The scene shown is in the colour of what can be set; the rows of the
  // list, drawn after the colour is put back, are not.
  ImGui::PushStyleColor(ImGuiCol_Text, look.settable);
  const bool open = ImGui::BeginCombo("##scene", shown.c_str());
  ImGui::PopStyleColor();
  if (open) {
    for (std::size_t i = 0; i < menu.titles.size(); ++i) {
      const std::string title{menu.titles[i]};
      const bool is_shown = i == menu.current;
      // ImGui tells its widgets apart by their labels. The row's number is
      // added to that, so two scenes with one title would still be two rows.
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(title.c_str(), is_shown)) {
        menu.current = i;
      }
      ImGui::PopID();
      // Opens the list scrolled to the scene being shown.
      if (is_shown) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }
  note(look, menu.about);
}

// The pages of the debug panel, in the order the list down its left side
// shows them. A page is a handful of controls that belong together; a new
// group of dials is a new page or a heading on one, and the panel does not
// grow longer.
enum class Page : std::uint8_t {
  Frame,
  Camera,
  Display,
  Day,
  Sun,
  Sky,
  Moon,
  Stars,
  Clouds,
  Sea,
  Lights,
  Surfaces,
  Shadows,
  Note,
};

struct PageEntry {
  Page page;
  const char *title;
  // Whether a little room is left above it in the list: pages that belong
  // together are kept together. How fast the game runs; how the picture is
  // taken; the sky; what is in the scene; looking inside the renderer; and
  // keeping what is on screen for later.
  bool starts_group;
};

constexpr std::array page_list{
    PageEntry{.page = Page::Frame, .title = "Frame", .starts_group = false},
    PageEntry{.page = Page::Camera, .title = "Camera", .starts_group = true},
    PageEntry{.page = Page::Display, .title = "Display", .starts_group = false},
    PageEntry{.page = Page::Day, .title = "Time of day", .starts_group = true},
    PageEntry{.page = Page::Sun, .title = "Sun", .starts_group = false},
    PageEntry{.page = Page::Sky, .title = "Sky", .starts_group = false},
    PageEntry{.page = Page::Moon, .title = "Moon", .starts_group = false},
    PageEntry{.page = Page::Stars, .title = "Stars", .starts_group = false},
    PageEntry{.page = Page::Clouds, .title = "Clouds", .starts_group = false},
    PageEntry{.page = Page::Sea, .title = "Sea", .starts_group = false},
    PageEntry{.page = Page::Lights, .title = "Lights", .starts_group = true},
    PageEntry{.page = Page::Surfaces, .title = "Surfaces", .starts_group = false},
    PageEntry{.page = Page::Shadows, .title = "Shadows", .starts_group = true},
    PageEntry{.page = Page::Note, .title = "Note", .starts_group = true},
};

// One page's name in the list of pages. It returns true on the frame it is
// clicked. The page that is open has a lighter ground and a bar in the
// colour of what is chosen; a page with nothing in this scene is fainter,
// and can still be opened, to be told so.
//
// Drawn by hand, as the trace is: InvisibleButton takes the room and the
// clicks and draws nothing.
bool page_name(const Look &look, const char *title, bool open, bool has_something) {
  const ImVec2 corner = ImGui::GetCursorScreenPos();
  const ImVec2 size{ImGui::GetContentRegionAvail().x, 1.75F * em()};
  const bool clicked = ImGui::InvisibleButton(title, size);
  const ImVec2 far{corner.x + size.x, corner.y + size.y};
  const float rounding = ImGui::GetStyle().FrameRounding;
  ImDrawList *draw = ImGui::GetWindowDrawList();
  if (open) {
    draw->AddRectFilled(corner, far, ink(look.raised), rounding);
    draw->AddRectFilled(corner, ImVec2{corner.x + 3.0F, far.y}, ink(look.settable), rounding,
                        ImDrawFlags_RoundLeft);
  } else if (ImGui::IsItemHovered()) {
    draw->AddRectFilled(corner, far, ink(between(look.well, look.raised, 0.6F)), rounding);
  }
  const ImVec2 words{corner.x + (0.75F * em()),
                     corner.y + (0.5F * (size.y - ImGui::GetFontSize()))};
  draw->AddText(words, ink(has_something ? look.legend : look.faint), title);
  return clicked;
}

// How fast the game runs: what the header's two lines are made of, each
// pass's share of the GPU's time, and the machine.
void frame_page(const Look &look, const DebugStats &stats) {
  const auto summed = [](std::span<const float> times) {
    return times.empty()
               ? std::string{"nothing yet"}
               : std::format("{:.2f} ms, at most {:.2f}", times.back(), std::ranges::max(times));
  };
  const auto colour_of = [&](std::span<const float> times) -> const ImVec4 & {
    const bool late =
        !times.empty() && over_budget(static_cast<double>(times.back()), stats.budget_milliseconds);
    return late ? look.caution : look.normal;
  };
  readout("On the CPU", summed(stats.cpu_history), colour_of(stats.cpu_history));
  readout("On the GPU", summed(stats.gpu_history), colour_of(stats.gpu_history));
  readout("Budget", std::format("{:.1f} ms", stats.budget_milliseconds), look.caution);
  readout("Frames", std::format("{}", stats.frames), look.normal);
  readout("Simulation steps", std::format("{}", stats.simulation_steps), look.normal);
  note(look, "On the CPU: from one frame's start to the next. The budget is the amber line.");

  heading(look, "On the GPU, pass by pass");
  if (stats.gpu_times) {
    // Each pass as a bar of its share of the GPU's whole time, and the time.
    const double whole = std::max(stats.gpu_times->total, 1e-9);
    const float number = 5.5F * em();
    for (std::size_t pass = 0; pass < gfx::pass_count; ++pass) {
      const double time = stats.gpu_times->passes.at(pass);
      const std::string name{gfx::pass_names.at(pass)};
      ImGui::TextUnformatted(name.c_str());
      ImGui::SameLine(name_column * em());
      const ImVec2 corner = ImGui::GetCursorScreenPos();
      // At least a pixel wide, however narrow the panel has been dragged.
      const ImVec2 size{std::max(1.0F, ImGui::GetContentRegionAvail().x - number),
                        ImGui::GetFontSize()};
      ImGui::Dummy(size);
      const float middle = corner.y + (0.5F * size.y);
      const float thick = 0.2F * em();
      ImDrawList *draw = ImGui::GetWindowDrawList();
      draw->AddRectFilled(ImVec2{corner.x, middle - thick},
                          ImVec2{corner.x + size.x, middle + thick}, ink(look.well), thick);
      const auto share = static_cast<float>(std::clamp(time / whole, 0.0, 1.0));
      draw->AddRectFilled(ImVec2{corner.x, middle - thick},
                          ImVec2{corner.x + (size.x * share), middle + thick}, ink(look.normal),
                          thick);
      // The time, set against the page's right edge so the figures line up.
      const std::string words = std::format("{:.3f} ms", time);
      ImGui::SameLine();
      ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x -
                           ImGui::CalcTextSize(words.c_str()).x);
      text(look.normal, words);
    }
  } else {
    note(look, "No times from the GPU yet.");
  }

  heading(look, "This machine");
  readout("GPU", stats.gpu_name, look.legend);
  // Our own buffers only; ImGui's are not counted. "Reserved" is what the
  // allocator has taken from the driver to cut them from.
  constexpr double megabyte = 1024.0 * 1024.0;
  readout("Memory in use",
          std::format("{:.2f} MB in {} allocations",
                      static_cast<double>(stats.gpu_memory.bytes_used) / megabyte,
                      stats.gpu_memory.allocations),
          look.normal);
  readout("Memory reserved",
          std::format("{:.0f} MB", static_cast<double>(stats.gpu_memory.bytes_reserved) / megabyte),
          look.normal);
  // "Validation messages" is wider than the names' column and its count would
  // be drawn over its end, so the value says what is counted.
  readout("Validation",
          stats.validation_messages == 0   ? std::string{"no messages"}
          : stats.validation_messages == 1 ? std::string{"1 message"}
                                           : std::format("{} messages", stats.validation_messages),
          stats.validation_messages == 0 ? look.normal : look.caution);
}

// How wide the camera sees. A narrow view is a long lens: things far apart
// in depth come out nearly the same size, which makes a scene look flat and
// is hard to judge distance by from close to. A wide one exaggerates depth,
// and stretches whatever is near the edge of the window. Neither is wrong,
// and what the game will use is not decided, so the scene says what it opens
// with and this changes it from there.
//
// Shown in degrees, since that is how a field of view is usually given, and
// written back only on a frame the slider moved, so that turning radians
// into degrees and back does not let rounding creep in.
void camera_page(const Look &look, CameraDials &camera, glm::vec3 position) {
  float degrees = glm::degrees(camera.vertical_fov);
  if (number_slider(look, "Field of view", degrees, 15.0F, 110.0F, "%.0f degrees")) {
    camera.vertical_fov = glm::radians(degrees);
  }
  note(look, "From the bottom of the view to the top.");
  readout("Position", std::format("{:.2f}, {:.2f}, {:.2f}", position.x, position.y, position.z),
          look.normal);
  heading(look, "Flying");
  // From a walk to faster than sound: a scene may be a table or an island
  // two kilometres off.
  number_slider(look, "Speed", camera.speed, 0.5F, 2000.0F, "%.1f m a second", Scale::BySize);
  number_slider(look, "With Shift", camera.fast_multiplier, 1.0F, 50.0F, "%.0f times as fast");
  readout("Shift held", std::format("{:.0f} m a second", camera.speed * camera.fast_multiplier),
          look.normal);
  // Shown in thousandths of a radian, which is what a pixel turns it by.
  float turning = camera.sensitivity * 1000.0F;
  if (number_slider(look, "Mouse", turning, 0.5F, 10.0F, "%.1f thousandths a pixel")) {
    camera.sensitivity = turning / 1000.0F;
  }
  note(look, "Hold the right mouse button to look around. W A S D move, Q and E go down and up, "
             "and Shift is faster. These three stay as they are set when another scene is "
             "picked; the field of view goes back to the scene's own.");
  if (!camera.airship) {
    return;
  }
  heading(look, "The airship");
  tick("Fly it", camera.flying_airship);
  float bearing = glm::degrees(camera.airship_heading);
  bearing = bearing < 0.0F ? bearing + 360.0F : bearing;
  readout("Speed",
          std::format("{:.0f} m a second, throttle {:.0f}%", camera.airship_speed,
                      camera.airship_throttle * 100.0F),
          look.normal);
  readout("Height", std::format("{:.0f} m", camera.airship_height), look.normal);
  readout("Heading", std::format("{:.0f} degrees", bearing), look.normal);
  camera.drop_crate = camera.crates && action("Drop a crate");
  note(look, "F does the same as the tick, and G as the button: a crate is let go under the "
             "airship and falls into the sea. W and S move the throttle, which stays where it is "
             "left; A and D turn; Q and E go down and up; Shift is four times the speed. The "
             "camera follows, and the right mouse button carries it round the airship. Left "
             "alone, the airship keeps going as it was.");
}

// The settings of smooth edges (gfx::Smoothing, docs/notes/anti-aliasing.md),
// for trying what each does while looking at it. Their ends are ones the
// renderer accepts: a share of nothing would show no new frame at all, and is
// refused (gfx::check_mix), so the share stops short of it.
void smoothing_controls(const Look &look, gfx::Smoothing &smoothing) {
  // Less of the new frame is smoother and slower to catch up with change.
  number_slider(look, "New frame", smoothing.fresh_share, 0.02F, 1.0F, "%.2f of the mix");
  // Less lets less of the frames before through where the picture changes:
  // fewer trails, and edges less smooth.
  number_slider(look, "Kept within", smoothing.spread, 0.0F, 8.0F, "%.2f deviations");
  // How many spots inside a pixel the frames are drawn from before they come
  // round again.
  count_slider(look, "Spots", smoothing.cycle, 1, 32, "%d in a pixel");
  if (action("As they were")) {
    smoothing = gfx::Smoothing{};
  }
}

// The exposure, and the curve that brings light brighter than a screen's
// white into range (docs/notes/tone-mapping.md).
void display_page(const Look &look, gfx::Display &display) {
  number_slider(look, "Exposure", display.exposure_stops, -6.0F, 6.0F, "%+.1f stops");
  note(look, "Each stop doubles or halves the light.");
  // In the order of gfx::ToneMap's numbers.
  constexpr std::array<const char *, 4> curves{"None (cut off at white)", "Reinhard",
                                               "ACES (filmic)", "Neutral"};
  int chosen = static_cast<int>(std::to_underlying(display.tone_map));
  // The plain kind of combo, for a fixed list of names: it returns true on
  // the frame another is picked.
  row("Curve");
  ImGui::PushStyleColor(ImGuiCol_Text, look.settable);
  if (ImGui::Combo("##curve", &chosen, curves.data(), static_cast<int>(curves.size()))) {
    display.tone_map = static_cast<gfx::ToneMap>(chosen);
  }
  ImGui::PopStyleColor();

  heading(look, "Smooth edges");
  bool smooth = display.smoothing.has_value();
  if (tick("On", smooth)) {
    display.smoothing = smooth ? std::optional{gfx::Smoothing{}} : std::nullopt;
  }
  if (display.smoothing.has_value()) {
    smoothing_controls(look, *display.smoothing);
  }
}

// The day and night's dials (gfx::DayCycle, docs/notes/night.md): the time and
// how fast it goes, where on the planet and when in the year, the moon's age,
// and the look by time of day. While it has a cycle the scene's sun and moon
// are placed by it, and their own bearing and height sliders are overruled.
void day_page(const Look &look, gfx::DayCycle &cycle) {
  number_slider(look, "Time", cycle.hours, 0.0F, 23.99F, "%.2f hours");
  tick("Running", cycle.running);
  number_slider(look, "Speed", cycle.hours_per_second, 0.0F, 4.0F, "%.2f hours a second");

  heading(look, "Where and when");
  float latitude = glm::degrees(cycle.latitude);
  if (number_slider(look, "Latitude", latitude, -89.0F, 89.0F, "%.0f degrees")) {
    cycle.latitude = glm::radians(latitude);
  }
  float season = glm::degrees(cycle.season);
  if (number_slider(look, "Season", season, -23.44F, 23.44F, "%.1f degrees")) {
    cycle.season = glm::radians(season);
  }
  note(look, "Season: how far north of the equator the sun is overhead. +23 is midsummer, -23 "
             "midwinter.");
  number_slider(look, "Moon's age", cycle.moon_age, 0.0F, gfx::lunar_month, "%.1f days");
  note(look, "0 is new, 7 half, 15 full, 22 half.");

  heading(look, "Exposure");
  number_slider(look, "By day", cycle.day_exposure, -4.0F, 12.0F, "%.1f stops");
  number_slider(look, "At twilight", cycle.twilight_exposure, -4.0F, 12.0F, "%.1f stops");
  number_slider(look, "At night", cycle.night_exposure, -4.0F, 12.0F, "%.1f stops");
}

// Where the sun is and what its light is like. With air the sun may set:
// below the horizon its light no longer reaches the scene, and the sky goes
// dark.
void sun_page(const Look &look, gfx::Sun &sun, bool placed_by_day) {
  sky_direction(look, sun.towards, sun.air ? -30.0F : 0.0F);
  note(look, placed_by_day
                 ? "The time of day places the sun in this scene, and overrules these two."
                 : "Bearing 0 is north (-Z), 90 east (+X).");

  heading(look, "Light");
  light_colour(look, "Sunlight", sun.colour);
  // The light from everything else round the scene: three colours, blended by
  // height. The renderer works out its lighting again when one changes.
  light_colour(look, "Sky overhead", sun.surroundings.overhead);
  light_colour(look, "Sky at horizon", sun.surroundings.horizon);
  light_colour(look, "From below", sun.surroundings.below);
  if (sun.air) {
    note(look, "This sun has a sky, which lights the scene: the three above do nothing here.");
  }
  note(look, "1 is a screen's white. Light may be brighter.");
}

// The dials for how the sky looks (gfx::SkyStyle), and the air's own numbers
// (gfx::Atmosphere), for a scene whose sun has air (docs/notes/sky.md,
// "Dials"). Every slider stops at numbers gfx::check accepts, and the tables
// are remade when the air changes, which takes well under a millisecond.
void sky_page(const Look &look, gfx::SkyStyle &style, gfx::Atmosphere &air) {
  number_slider(look, "Air on sunlight", style.air_on_sunlight, 0.0F, 1.0F, "%.2f");
  float lowest = glm::degrees(style.lowest_light);
  if (number_slider(look, "Lowest light", lowest, 0.0F, 30.0F, "%.0f degrees")) {
    style.lowest_light = glm::radians(lowest);
  }
  number_slider(look, "Sun's size", style.disc_size, 0.25F, 20.0F, "%.2f times");
  number_slider(look, "Sun's brightness", style.disc_brightness, 0.0F, 4.0F, "%.2f times");
  number_slider(look, "Sky's brightness", style.sky_brightness, 0.0F, 4.0F, "%.2f times");
  light_colour(look, "Sky's tint", style.sky_tint);
  number_slider(look, "Air in front, as if", style.air_distance, 0.0F, 20.0F, "%.2f times as far");
  if (action("Style as the air has it")) {
    style = gfx::SkyStyle{};
  }

  heading(look, "The air");
  scaled_colour(look, "Molecules", air.rayleigh_scattering, 1e-3F, 100.0F);
  number_slider(look, "Molecules' height", air.rayleigh_height, 0.5F, 30.0F, "%.1f km");
  scaled_slider(look, "Haze", air.mie_scattering, 1e-3F, 0.0F, 100.0F, "%.2f");
  scaled_slider(look, "Haze's absorption", air.mie_absorption, 1e-3F, 0.0F, 20.0F, "%.2f");
  number_slider(look, "Haze's height", air.mie_height, 0.1F, 10.0F, "%.2f km");
  number_slider(look, "Haze's glow", air.mie_asymmetry, 0.0F, 0.99F, "%.2f");
  scaled_colour(look, "Ozone", air.ozone_absorption, 1e-3F, 10.0F);
  number_slider(look, "Ground's albedo", air.ground_albedo, 0.0F, 1.0F, "%.2f");
  note(look, "Scattering and absorption are per kilometre, in thousandths.");
  if (action("The Earth's air")) {
    air = gfx::Atmosphere{};
  }
}

// The moon's dials (gfx::Moon, docs/notes/night.md).
void moon_page(const Look &look, gfx::Moon &moon, bool placed_by_day) {
  sky_direction(look, moon.towards, -30.0F);
  if (placed_by_day) {
    note(look, "The time of day places the moon in this scene, and overrules these two.");
  }

  heading(look, "Light");
  light_colour(look, "Moonlight", moon.colour);
  note(look, "Above the air, on a white surface facing it.");
  number_slider(look, "Air on moonlight", moon.air_on_moonlight, 0.0F, 1.0F, "%.2f");
  number_slider(look, "Air's colour", moon.air_colour, 0.0F, 1.0F, "%.2f");
  note(look, "0 as the eye sees a moonlit sky, 1 as a camera does.");
  number_slider(look, "Sky glow", moon.sky_glow, 0.0F, 8.0F, "%.2f times");

  heading(look, "The disc");
  number_slider(look, "Size", moon.disc_size, 0.25F, 20.0F, "%.2f times");
  number_slider(look, "Brightness", moon.disc_brightness, 0.0F, 20.0F, "%.2f times");
  light_colour(look, "Tint", moon.disc_tint);
  number_slider(look, "Phase shown", moon.phase, 0.0F, 1.0F, "%.2f");
}

// How big the clouds are drawn (gfx::CloudDetail), for a scene with any.
void cloud_detail_row(const Look &look, gfx::Display &display) {
  // In the order of gfx::CloudDetail's numbers.
  constexpr std::array<const char *, 2> sizes{"Full size", "Half size (a quarter of the work)"};
  int chosen = static_cast<int>(std::to_underlying(display.cloud_detail));
  row("Drawn at");
  ImGui::PushStyleColor(ImGuiCol_Text, look.settable);
  if (ImGui::Combo("##cloud-detail", &chosen, sizes.data(), static_cast<int>(sizes.size()))) {
    display.cloud_detail = static_cast<gfx::CloudDetail>(chosen);
  }
  ImGui::PopStyleColor();
}

// The cloud's dials (gfx::Cloud, docs/notes/clouds.md).
void clouds_page(const Look &look, gfx::Cloud &cloud) {
  number_slider(look, "Thickness", cloud.thickness, 0.0F, 0.1F, "%.4f lost a metre");
  number_slider(look, "Wisps", cloud.wisps, 0.0F, 1.0F, "%.2f");
  number_slider(look, "Glow", cloud.glow, 0.0F, 3.0F, "%.2f times");
  number_slider(look, "Which cloud", cloud.seed, 0.0F, 60.0F, "%.0f");
  note(look, "Thickness is the share of light lost in each metre of the thickest cloud. Glow is "
             "the light that has been turned many times inside it.");

  heading(look, "Where it is");
  number_slider(look, "East", cloud.centre.x, -20'000.0F, 20'000.0F, "%.0f m");
  number_slider(look, "Up", cloud.centre.y, 0.0F, 8'000.0F, "%.0f m");
  number_slider(look, "South", cloud.centre.z, -20'000.0F, 20'000.0F, "%.0f m");

  heading(look, "The box it sits in");
  number_slider(look, "East to west", cloud.size.x, 100.0F, 12'000.0F, "%.0f m");
  number_slider(look, "Height", cloud.size.y, 100.0F, 5'000.0F, "%.0f m");
  number_slider(look, "North to south", cloud.size.z, 100.0F, 12'000.0F, "%.0f m");
  // Its look only: where the scene put it and the box the scene gave it are
  // the scene's, not gfx::Cloud's own, and stay.
  if (action("Look as it began")) {
    cloud = gfx::Cloud{.centre = cloud.centre, .size = cloud.size};
  }
  note(look, "The cloud's place and size are kept.");
}

// The dials of a sky of clouds (gfx::CloudLayer, docs/notes/clouds.md).
void cloud_layer_page(const Look &look, gfx::CloudLayer &clouds) {
  number_slider(look, "Cover", clouds.cover, 0.0F, 1.0F, "%.2f of the sky");
  number_slider(look, "Cloud size", clouds.size, 500.0F, 8'000.0F, "%.0f m");
  number_slider(look, "Base", clouds.base, 0.0F, 6'000.0F, "%.0f m up");
  number_slider(look, "Height", clouds.height, 100.0F, 5'000.0F, "%.0f m");
  number_slider(look, "Which sky", clouds.seed, 0.0F, 60.0F, "%.0f");
  note(look, "Cover is the share of the sky that is cloud; more of it also makes the clouds "
             "taller. Cloud size is how far across a small one is.");

  heading(look, "Wind");
  // A bearing, in degrees as the Sun page gives one.
  float towards = glm::degrees(clouds.towards);
  if (number_slider(look, "Towards", towards, 0.0F, 360.0F, "%.0f degrees")) {
    clouds.towards = glm::radians(towards);
  }
  number_slider(look, "Speed", clouds.speed, 0.0F, 60.0F, "%.0f m/s");

  heading(look, "The cloud itself");
  number_slider(look, "Thickness", clouds.thickness, 0.0F, 0.1F, "%.4f lost a metre");
  number_slider(look, "Wisps", clouds.wisps, 0.0F, 1.0F, "%.2f");
  number_slider(look, "Glow", clouds.glow, 0.0F, 3.0F, "%.2f times");

  heading(look, "The walk");
  number_slider(look, "Step rate", clouds.step_rate, 1.0F, gfx::CloudLayer::most_step_rate,
                "%.1f times");
  // In kilometres, as it is spoken of.
  float reach = clouds.reach / 1000.0F;
  if (number_slider(look, "Drawn out to", reach, gfx::CloudLayer::least_reach / 1000.0F,
                    gfx::CloudLayer::most_reach / 1000.0F, "%.0f km")) {
    clouds.reach = reach * 1000.0F;
  }
  note(look, "Step rate is how many times the usual steps the walk through the clouds may take, "
             "each as many times shorter far away. At 1 far clouds are striped; 4 cures it "
             "from below and inside the layer, and halves it from above. "
             "The Frame page's Clouds row shows what it costs.");
  if (action("Sky as it began")) {
    clouds = gfx::CloudLayer{};
  }
}

// The dials the sea's waves are made from (sim::WaveSettings,
// docs/notes/waves.md).
void waves_dials(const Look &look, sim::WaveSettings &waves, bool &move_the_surface) {
  heading(look, "Waves");
  // A name of their own for these rows to be told apart by. A slider is
  // known to ImGui by its row's name, and the ripples on the same page have
  // a "How steep" too: without this, dragging either would drag both.
  ImGui::PushID("waves");
  tick("Move the surface", move_the_surface);
  number_slider(look, "How steep", waves.steepness, 0.0F, sim::steepest, "%.2f");
  number_slider(look, "Longest", waves.longest, 5.0F, 400.0F, "%.0f m");
  float shorter = 100.0F * waves.shorter;
  if (number_slider(look, "Each next one", shorter, 50.0F, 90.0F, "%.0f%% as long")) {
    waves.shorter = shorter / 100.0F;
  }
  auto count = static_cast<std::uint32_t>(std::max(waves.count, 1));
  if (count_slider(look, "Trains", count, 1, static_cast<int>(gfx::most_sea_waves), "%d")) {
    waves.count = static_cast<int>(count);
  }
  float towards = glm::degrees(waves.towards);
  if (number_slider(look, "Driven towards", towards, 0.0F, 360.0F, "%.0f degrees")) {
    waves.towards = glm::radians(towards);
  }
  float spread = glm::degrees(waves.spread);
  if (number_slider(look, "Spread", spread, 0.0F, 90.0F, "%.0f degrees either side")) {
    waves.spread = glm::radians(spread);
  }
  count_slider(look, "Which sea", waves.seed, 0, 60, "%d");
  note(look, "Waves are a few plain trains added up, the same ones the game asks about when "
             "something falls into the sea. Steepness is all of them together: 0.1 is a calm "
             "day, 0.35 a breezy one, 0.7 rough. Each train is a share as long as the one "
             "before, and the longest keep nearest the wind. Without the tick the sea is a flat "
             "sheet lit as if it had these waves.");
  ImGui::PopID();
}

// The sea's dials (gfx::Sea, docs/notes/sea.md).
void sea_page(const Look &look, gfx::Sea &sea) {
  light_colour(look, "Water", sea.colour);
  number_slider(look, "Roughness", sea.roughness, 0.0F, 1.0F, "%.2f");
  number_slider(look, "Level", sea.level, gfx::Sea::lowest_level, 200.0F, "%.1f m");
  number_slider(look, "Foam at the shore", sea.foam, 0.0F, 1.0F, "%.2f");
  note(look, "Water is the colour of the sea seen from straight above: the share of the light "
             "going into it that comes back out. Roughness is of the water between its "
             "ripples: more spreads each glint of the sun and blurs the sky seen in the sea.");

  heading(look, "Ripples");
  number_slider(look, "How steep", sea.ripples, 0.0F, gfx::SeaSurface::most_ripples, "%.2f");
  number_slider(look, "Largest", sea.ripple_size, 1.0F, 100.0F, "%.1f m");
  float towards = glm::degrees(sea.ripple_towards);
  if (number_slider(look, "Drifting towards", towards, 0.0F, 360.0F, "%.0f degrees")) {
    sea.ripple_towards = glm::radians(towards);
  }
  number_slider(look, "Drift", sea.ripple_speed, 0.0F, 10.0F, "%.1f m a second");
  note(look, "Ripples tilt the surface and do not move it. Steepness is a slope: 0 is glass, "
             "0.1 a light breeze, 0.2 a fresh one. Far off, where they are smaller than a "
             "pixel, they are drawn as roughness. The bearing is clockwise from north.");
  if (action("Sea as it began")) {
    const float level = sea.level;
    sea = gfx::Sea{};
    sea.level = level;
  }
}

// The stars' dials (gfx::Stars, docs/notes/night.md).
void stars_page(const Look &look, gfx::Stars &stars) {
  number_slider(look, "Brightness", stars.brightness, 0.0F, 20.0F, "%.2f times");
  number_slider(look, "How many", stars.density, 0.0F, 8.0F, "%.2f times");
  light_colour(look, "Tint", stars.tint);

  heading(look, "Twinkling");
  number_slider(look, "How much", stars.twinkle, 0.0F, 1.0F, "%.2f");
  number_slider(look, "Speed", stars.twinkle_speed, 0.0F, 10.0F, "%.2f a second");

  heading(look, "Coming out");
  float gone = glm::degrees(stars.gone_above);
  float full = glm::degrees(stars.full_below);
  if (number_slider(look, "Gone above", gone, -30.0F, 10.0F, "%.0f degrees")) {
    stars.gone_above = glm::radians(gone);
  }
  if (number_slider(look, "All below", full, -40.0F, 10.0F, "%.0f degrees")) {
    stars.full_below = glm::radians(full);
  }
  note(look, "The stars fade in between these two heights of the sun.");
}

// The scene's point lights (gfx::PointLight): for each, its colour, how far
// it reaches and how big it is, and one dial for all of their brightness.
void lights_page(const Look &look, std::vector<gfx::PointLight> &lights) {
  // All at once: each click makes every light a quarter brighter, or takes
  // that away. Buttons rather than a slider, because a slider held still
  // reports its value every frame, and would multiply the lights every
  // frame.
  constexpr float step = 1.25F;
  float times = 1.0F;
  row("All of them");
  if (ImGui::Button("Brighter")) {
    times = step;
  }
  ImGui::SameLine();
  if (ImGui::Button("Dimmer")) {
    times = 1.0F / step;
  }
  if (times != 1.0F) {
    for (gfx::PointLight &light : lights) {
      light.colour *= times;
    }
  }
  note(look, "A light's colour is its light on a white surface a metre away.");
  for (std::size_t index = 0; index < lights.size(); ++index) {
    gfx::PointLight &light = lights[index];
    ImGui::PushID(static_cast<int>(index));
    const std::string name = std::format("Light {}", index + 1);
    heading(look, name.c_str());
    light_colour(look, "Colour", light.colour);
    number_slider(look, "Reach", light.reach, 0.5F, 50.0F, "%.1f m");
    number_slider(look, "Size", light.size, 0.01F, 2.0F, "%.2f m");
    ImGui::PopID();
  }
}

// What every material's picture of bumps is applied by, for seeing what the
// pictures do (docs/notes/materials.md, "Bumps"). It changes nothing in a
// scene with no such pictures.
//
// The slider stops at four times, which is well past where bumps look like
// anything real: far enough to find a faint picture by.
constexpr float bump_strength_limit = 4.0F;
void surfaces_page(const Look &look, float &bump_strength) {
  number_slider(look, "Bumps", bump_strength, 0.0F, bump_strength_limit, "%.2f times");
  note(look, "0 is flat, 1 as each material was made.");
}

// The form for a note of a view (docs/notes/view-notes.md): a few words on
// what looks wrong, kept with everything needed to see it again.
void note_page(const Look &look, NoteForm &form) {
  if (form.playing_frames > 0) {
    // Said first: it is why the camera and the dials do not answer.
    readout("Playing", std::format("frame {} of {}", form.playing_frame, form.playing_frames),
            look.normal);
    note(look, "A recording is being played, round and round. It sets the camera and every "
               "setting each frame, so they cannot be changed until another scene is picked.");
    ImGui::Spacing();
  }
  note(look, "Keeps this view for later: the scene, where the camera is and every setting on "
             "these pages, with your words on what looks wrong.");
  row("Title");
  ImGui::InputText("##title", form.title.data(), form.title.size());
  row("Description");
  // A width of nought is "as wide as the row has set"; the height is in
  // lines. Long lines are wrapped at the box's edge and not at a new line
  // of the text's own.
  ImGui::InputTextMultiline("##description", form.description.data(), form.description.size(),
                            ImVec2{0.0F, 6.0F * em()}, ImGuiInputTextFlags_WordWrap);
  const bool held = form.recorded_frames > 0;
  if (action(held ? "Save recording" : "Save note")) {
    form.save_pressed = true;
  }

  heading(look, "In motion");
  const std::string length =
      std::format("{} frames, {:.1f} s", form.recorded_frames, form.recorded_seconds);
  if (form.recording) {
    readout("Recording", length, look.caution);
    if (action("Stop")) {
      form.stop_pressed = true;
    }
    note(look, "Every frame is being kept. Stop, or save, when what goes wrong has been seen.");
  } else if (held) {
    readout("Recorded", length, look.normal);
    if (action("Discard")) {
      form.discard_pressed = true;
    }
    note(look, form.recording_full
                   ? "It stopped by itself: that is as long as a recording gets. Save it with "
                     "the button above, or discard it."
                   : "Save it with the button above, or discard it.");
  } else {
    if (action("Record")) {
      form.record_pressed = true;
    }
    note(look, "For what only shows while things move. Keeps every frame from now until Stop: "
               "the camera, the clock and every setting, to be played back frame for frame.");
  }

  if (!form.outcome.empty()) {
    ImGui::Spacing();
    readout(form.failed ? "Not saved" : "Saved as", form.outcome,
            form.failed ? look.caution : look.normal);
    // The file's whole path, put where Ctrl+V finds it: for pasting to
    // whoever is to open the note.
    if (!form.saved_path.empty() && action("Copy path")) {
      ImGui::SetClipboardText(form.saved_path.c_str());
    }
  }
}

// Whether the sun's shadows are being found by following rays, in which case
// its maps are not drawn: asked for here, and possible on this GPU.
bool found_by_rays(const gfx::Device &device, const ShadowViews &shadows) {
  return shadows.by_rays && device.traces_rays();
}

// How the sun's shadows are found, and ways of looking at its maps
// (docs/notes/shadows.md).
void shadows_page(const Look &look, const gfx::Device &device, ShadowViews &shadows) {
  tick("Follow rays to the sun", shadows.by_rays);
  note(look, "Finds each shadow by following a line from the place to the sun and asking the "
             "GPU what is in the way. With this off, or on a GPU that cannot do it, shadows are "
             "read from the sun's maps.");
  // The rest are for looking at the maps, and there are none to look at while
  // rays are followed, so they are greyed out then and keep their settings.
  const bool no_maps = found_by_rays(device, shadows);
  heading(look, "The sun's maps");
  if (no_maps) {
    note(look, "Not drawn while rays are followed. Turn that off to look at them.");
  }
  ImGui::BeginDisabled(no_maps);
  tick("Colour by map", shadows.colour_stretches);
  note(look, "Colours what is lit by the map its shadow was read from: red is the nearest map, "
             "then green, blue and yellow. Where two mix, so do their colours.");
  tick("Show the maps", shadows.show_maps);
  note(look, "In a window of their own.");
  ImGui::EndDisabled();
}

// How many sets of vertex buffers ImGui keeps and takes turns with, so that it
// never writes to one the GPU is still drawing from. It needs one for each
// frame that can be in flight at once: the set a frame writes is then the one
// used that many frames ago, which the renderer has waited for. ImGui will not
// take fewer than two.
constexpr std::uint32_t buffer_sets =
    std::max(std::uint32_t{2}, static_cast<std::uint32_t>(gfx::frames_in_flight));

} // namespace

Overlay::Overlay(platform::Context &context, const platform::Window &window,
                 const gfx::Device &device, const std::filesystem::path &assets, const Theme &theme)
    : m_context{&context}, m_device{&device} {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  // Keyboard navigation of the panels is left off on purpose. With it on, ImGui
  // claims the whole keyboard whenever one of its panels has focus, which the
  // debug panel does from the start, and the game would never see a key.
  // NOLINTNEXTLINE(bugprone-signed-bitwise): ImGui keeps its flags in plain ints.
  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  // ImGui would otherwise save panel positions to imgui.ini in whatever folder
  // the game was started from. That waits until the game has a settings folder.
  io.IniFilename = nullptr;
  // Where report_vulkan_result records a failure.
  io.UserData = &m_backend_failure;
  try {
    m_look = std::make_unique<Look>(apply(theme, assets));
  } catch (...) {
    ImGui::DestroyContext();
    throw;
  }

  // ImGui comes in two halves here: one reads input from SDL, the other draws
  // with Vulkan. The SDL half is given the window and, below, every SDL event.
  if (!ImGui_ImplSDL3_InitForVulkan(static_cast<SDL_Window *>(window.native_handle()))) {
    ImGui::DestroyContext();
    throw Error{"Could not connect the debug UI to the window."};
  }

  // The Vulkan half is built without Vulkan's function declarations, like the
  // rest of the game, so it is told how to look each function up by name.
  const vk::raii::Instance &instance = device.instance();
  ImGui_ImplVulkan_LoadFunctions(
      device.api_version(),
      [](const char *name, void *user) -> PFN_vkVoidFunction {
        return static_cast<const vk::raii::Instance *>(user)->getProcAddr(name);
      },
      const_cast<vk::raii::Instance *>(&instance));

  ImGui_ImplVulkan_InitInfo info{};
  info.ApiVersion = device.api_version();
  info.Instance = static_cast<VkInstance>(*instance);
  info.PhysicalDevice = static_cast<VkPhysicalDevice>(*device.physical_device());
  info.Device = static_cast<VkDevice>(*device.handle());
  info.QueueFamily = device.queue_family();
  info.Queue = static_cast<VkQueue>(*device.queue());
  // Lets ImGui create its own small pool for the font texture.
  // And room for one more picture for each of the sun's maps (sun_map_window).
  info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE + gfx::most_cascades;
  info.MinImageCount = buffer_sets;
  info.ImageCount = buffer_sets;
  // We draw with dynamic rendering (no render pass objects). ImGui's pipeline
  // then has to be built for the format of the image it draws to, which is not
  // known yet: the window may have no area, and so no images, at this point.
  // Leaving PipelineInfoMain empty tells ImGui not to build one now; see
  // build_pipeline.
  info.UseDynamicRendering = true;
  info.CheckVkResultFn = &report_vulkan_result;
  const bool initialised = ImGui_ImplVulkan_Init(&info);
  if (!initialised || m_backend_failure != vk::Result::eSuccess) {
    if (initialised) {
      ImGui_ImplVulkan_Shutdown();
    }
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    throw Error{"Could not set up the debug UI's Vulkan renderer."};
  }

  context.set_raw_event_observer([](const void *event) {
    ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event *>(event));
  });
}

Overlay::~Overlay() {
  m_context->set_raw_event_observer({});
  try {
    // The last frame may still be using ImGui's buffers and textures.
    m_device->handle().waitIdle();
  } catch (...) { // NOLINT(bugprone-empty-catch)
    // Only fails if the GPU itself has failed, and a destructor must not throw.
  }
  ImGui_ImplVulkan_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
}

void Overlay::note_picture(const NoteForm &form) {
  if (!form.picture) {
    return;
  }
  // ImGui's handle for a picture is made for one view of one image, and each
  // note's picture is in an image of its own, so the handle is made again for
  // each picture.
  if (!m_note_texture || form.picture_number != m_note_picture) {
    if (m_note_texture) {
      // A frame still being drawn may use the handle, and one in use may not
      // be given back. This happens once for each note saved, so the simple
      // cure will do: wait for the GPU to finish.
      m_device->handle().waitIdle();
      ImGui_ImplVulkan_RemoveTexture(static_cast<VkDescriptorSet>(m_note_texture));
      m_note_texture = nullptr;
    }
    // As for the sun's maps: a handle that could not be made is tried again
    // next frame, and the failure ImGui reported is put aside.
    const vk::Result failed_before = m_backend_failure;
    m_note_texture = ImGui_ImplVulkan_AddTexture(static_cast<VkImageView>(*form.picture),
                                                 VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if (!m_note_texture) {
      m_backend_failure = failed_before;
      return;
    }
    m_note_picture = form.picture_number;
  }
  ImGui::Spacing();
  const float width = ImGui::GetContentRegionAvail().x;
  ImGui::Image(static_cast<ImTextureID>(
                   reinterpret_cast<std::uintptr_t>(static_cast<VkDescriptorSet>(m_note_texture))),
               ImVec2{width, width / std::max(form.picture_shape, 0.01F)});
  note(*m_look, "The picture saved beside the note: the frame without this panel.");
}

void Overlay::sun_map_window(std::span<const vk::ImageView> maps, bool &open) {
  // Beside the debug panel, where that opens.
  ImGui::SetNextWindowPos(ImVec2{24.0F + (panel_width * em()), 12.0F}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("The sun's maps", &open, ImGuiWindowFlags_AlwaysAutoResize)) {
    if (maps.empty()) {
      text("This GPU cannot show them: it cannot blend depths.");
    } else {
      // ImGui's handle for a picture is a descriptor set that points at it,
      // made by its Vulkan backend.
      if (m_map_textures.size() != maps.size()) {
        m_map_textures.clear();
        // What went wrong in ImGui before this, if anything, to tell it from
        // what goes wrong here.
        const vk::Result failed_before = m_backend_failure;
        for (const vk::ImageView map : maps) {
          m_map_textures.emplace_back(ImGui_ImplVulkan_AddTexture(
              static_cast<VkImageView>(map), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL));
        }
        // ImGui hands back an empty handle when it could not make one (and
        // reports why through report_vulkan_result). Nothing is kept then,
        // so the next frame tries again rather than drawing with it.
        if (std::ranges::contains(m_map_textures, vk::DescriptorSet{})) {
          // The ones that were made are given back to ImGui's small pool.
          for (const vk::DescriptorSet made : m_map_textures) {
            if (made) {
              ImGui_ImplVulkan_RemoveTexture(static_cast<VkDescriptorSet>(made));
            }
          }
          m_map_textures.clear();
          // And the failure ImGui reported is put aside: the pictures are for
          // looking at, and the frame is drawn without them.
          m_backend_failure = failed_before;
        }
      }
      if (m_map_textures.empty()) {
        text("The maps could not be shown this time.");
      }
      constexpr std::array<const char *, 4> colours{"red", "green", "blue", "yellow"};
      for (std::size_t map = 0; map < m_map_textures.size(); ++map) {
        ImGui::BeginGroup();
        text(std::format("Map {} ({})", map + 1, colours.at(map % colours.size())));
        ImGui::Image(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(
                         static_cast<VkDescriptorSet>(m_map_textures[map]))),
                     ImVec2{256.0F, 256.0F});
        ImGui::EndGroup();
        if (map % 2 == 0 && map + 1 < m_map_textures.size()) {
          ImGui::SameLine();
        }
      }
      text("White is nearest the sun, black furthest. A map this");
      text("frame does not use holds nothing to go by.");
    }
  }
  ImGui::End();
}

void Overlay::begin_frame() {
  ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
}

void Overlay::debug_panel(const DebugStats &stats, CameraDials &camera, gfx::Sun &sun,
                          std::vector<gfx::PointLight> &lights, std::optional<gfx::DayCycle> &cycle,
                          std::optional<sim::WaveSettings> &waves, float &bump_strength,
                          gfx::Display &display, ShadowViews &shadows, SceneMenu &scenes,
                          NoteForm &note_form) {
  const Look &look = *m_look;
  const float line = em();
  // The panel opens at a size that shows a whole page of most kinds, and can
  // be dragged to another by its corner, within the window. It no longer
  // grows and shrinks to fit what is in it: a page longer than the panel
  // scrolls inside it.
  const ImVec2 least{27.0F * line, 16.0F * line};
  const ImVec2 window = ImGui::GetMainViewport()->Size;
  ImGui::SetNextWindowPos(ImVec2{12.0F, 12.0F}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ImVec2{panel_width * line, panel_height * line}, ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSizeConstraints(
      least, ImVec2{std::max(least.x, window.x - 24.0F), std::max(least.y, window.y - 24.0F)});
  // NOLINTNEXTLINE(bugprone-signed-bitwise): ImGui keeps its flags in plain ints.
  if (ImGui::Begin("Debug", nullptr,
                   ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
    frame_header(look, stats);
    scene_chooser(look, scenes);
    ImGui::Spacing();

    // Whether the scene has anything for a page to change.
    const auto has_something = [&](Page page) {
      switch (page) {
      case Page::Day:
        return cycle.has_value();
      case Page::Sky:
        return sun.air.has_value();
      case Page::Moon:
        return sun.moon.has_value();
      case Page::Stars:
        return sun.stars.has_value();
      case Page::Clouds:
        return sun.cloud.has_value() || sun.clouds.has_value();
      case Page::Sea:
        return sun.sea.has_value();
      case Page::Lights:
        return !lights.empty();
      default:
        return true;
      }
    };

    // The list of pages, down the left: a "child", which is a window inside
    // the window with a ground and a scroll of its own. Given no height, it
    // takes what is left of the panel's.
    ImGui::PushStyleColor(ImGuiCol_ChildBg, look.well);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{6.0F, 6.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{0.0F, 2.0F});
    if (ImGui::BeginChild("pages", ImVec2{page_list_width * line, 0.0F},
                          ImGuiChildFlags_AlwaysUseWindowPadding)) {
      for (std::size_t index = 0; index < page_list.size(); ++index) {
        const PageEntry &entry = page_list.at(index);
        if (entry.starts_group) {
          ImGui::Dummy(ImVec2{0.0F, 0.3F * line});
        }
        if (page_name(look, entry.title, index == m_page, has_something(entry.page))) {
          m_page = index;
        }
      }
    }
    // A child is ended whether or not it began, unlike a window's other parts.
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    // The page that is open, beside the list, in a child of its own so that
    // a long page scrolls and the header and the list stay where they are.
    ImGui::SameLine(0.0F, ImGui::GetStyle().WindowPadding.x);
    const Page page = page_list.at(std::min(m_page, page_list.size() - 1)).page;
    // The page's number goes into what ImGui tells things apart by, before the
    // child is begun and not inside it, for two reasons. "Bearing" on the
    // sun's page is not "Bearing" on the moon's. And a child remembers how far
    // it has been scrolled, so each page needs a child of its own: with one
    // shared, a page opened after a long one had been scrolled would open part
    // of the way down.
    ImGui::PushID(static_cast<int>(page));
    if (ImGui::BeginChild("page")) {
      switch (page) {
      case Page::Frame:
        frame_page(look, stats);
        break;
      case Page::Camera:
        camera_page(look, camera, stats.camera_position);
        break;
      case Page::Display:
        display_page(look, display);
        break;
      case Page::Day:
        if (cycle) {
          day_page(look, *cycle);
        } else {
          note(look, "This scene has no day and night: its sun stays where it is put.");
        }
        break;
      case Page::Sun:
        sun_page(look, sun, cycle.has_value());
        break;
      case Page::Sky:
        if (sun.air) {
          sky_page(look, sun.style, *sun.air);
        } else {
          note(look, "This scene's sun has no air, and so no sky.");
        }
        break;
      case Page::Moon:
        if (sun.moon) {
          moon_page(look, *sun.moon, cycle.has_value());
        } else {
          note(look, "This scene has no moon.");
        }
        break;
      case Page::Stars:
        if (sun.stars) {
          stars_page(look, *sun.stars);
        } else {
          note(look, "This scene has no stars.");
        }
        break;
      case Page::Clouds:
        if (sun.cloud || sun.clouds) {
          cloud_detail_row(look, display);
        }
        if (sun.clouds) {
          cloud_layer_page(look, *sun.clouds);
        }
        if (sun.cloud) {
          if (sun.clouds) {
            heading(look, "The one cloud");
          }
          clouds_page(look, *sun.cloud);
        }
        if (!sun.cloud && !sun.clouds) {
          note(look, "This scene has no cloud.");
        }
        break;
      case Page::Sea:
        if (sun.sea) {
          sea_page(look, *sun.sea);
          if (waves) {
            waves_dials(look, *waves, sun.sea->moved_by_waves);
          }
        } else {
          note(look, "This scene has no sea.");
        }
        break;
      case Page::Lights:
        if (lights.empty()) {
          note(look, "This scene has no lights but the sun.");
        } else {
          lights_page(look, lights);
        }
        break;
      case Page::Surfaces:
        surfaces_page(look, bump_strength);
        break;
      case Page::Shadows:
        shadows_page(look, *m_device, shadows);
        break;
      case Page::Note:
        note_page(look, note_form);
        note_picture(note_form);
        break;
      }
    }
    ImGui::EndChild();
    ImGui::PopID();
  }
  // End is called whether or not Begin returned true; that is ImGui's rule.
  ImGui::End();
  // The maps' window is a window of its own, after the panel's. While rays are
  // followed it is put away: its pictures would be of whenever a map was last
  // drawn.
  if (shadows.show_maps && !found_by_rays(*m_device, shadows)) {
    sun_map_window(stats.sun_maps, shadows.show_maps);
  }
}

void Overlay::end_frame() {
  ImGui::Render();
}

void Overlay::build_pipeline(vk::Format target_format) {
  // Building a pipeline makes ImGui destroy the one before it, which a frame in
  // flight may still be drawing with. ImGui does that itself, so the old one
  // cannot be put in the device's queue of things to destroy later, and the
  // GPU is waited for instead. That is affordable: it only happens when the
  // window's pixel format changes, as on a move to a display of another kind.
  // The first time there is no pipeline to destroy and nothing to wait for.
  if (m_pipeline_format != vk::Format::eUndefined) {
    m_device->handle().waitIdle();
  }

  const auto format = static_cast<VkFormat>(target_format);
  ImGui_ImplVulkan_PipelineInfo info{};
  info.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
  info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
  // ImGui copies the format, so pointing at a local variable is fine.
  info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
  ImGui_ImplVulkan_CreateMainPipeline(&info);
  // If that failed, ImGui now holds no pipeline at all. The format must not be
  // recorded as built, and nothing may be drawn: this throws before either.
  throw_if_backend_failed("building its pipeline");
  m_pipeline_format = target_format;
}

void Overlay::throw_if_backend_failed(std::string_view action) {
  if (m_backend_failure == vk::Result::eSuccess) {
    return;
  }
  const vk::Result failure = std::exchange(m_backend_failure, vk::Result::eSuccess);
  throw Error{std::format("The debug UI failed while {}: Vulkan reported {}.", action,
                          vk::to_string(failure))};
}

bool Overlay::wants_mouse() const {
  return ImGui::GetIO().WantCaptureMouse;
}

bool Overlay::wants_keyboard() const {
  return ImGui::GetIO().WantCaptureKeyboard;
}

gfx::DrawOverlay Overlay::drawer() {
  return [this](vk::CommandBuffer commands, vk::Format target_format) {
    // A pipeline only works with images of the format it was built for, and the
    // renderer's images can change format when the swapchain is rebuilt. The
    // first frame also arrives here, with no pipeline built yet.
    if (target_format != m_pipeline_format) {
      build_pipeline(target_format);
    }
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), static_cast<VkCommandBuffer>(commands));
    // Thrown while the frame is still being recorded, so a frame that ImGui
    // could not finish drawing is never sent to the GPU.
    throw_if_backend_failed("drawing");
  };
}

} // namespace airship::ui
