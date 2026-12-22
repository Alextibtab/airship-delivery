module;

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

module airship.ui;

import std;
import vulkan;
import airship.gfx;
import airship.platform;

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

// A graph of the last few seconds of frame times, with the budget drawn
// across it. Its top is twice the budget, or more if a frame took longer, so
// the budget line is half way up until something goes over.
void time_graph(const Look &look, const char *label, std::span<const float> milliseconds,
                double budget) {
  const float largest = milliseconds.empty() ? 0.0F : std::ranges::max(milliseconds);
  // Past twice the budget, a tenth more than the largest, so that it is not
  // drawn against the very top.
  const float twice = 2.0F * static_cast<float>(budget);
  const float top = largest > twice ? 1.1F * largest : twice;
  const std::string caption =
      milliseconds.empty() ? std::string{"nothing yet"}
                           : std::format("{:.2f} ms, at most {:.2f}", milliseconds.back(), largest);
  constexpr ImVec2 size{260.0F, 48.0F};
  ImGui::PlotLines(label, milliseconds.data(), static_cast<int>(milliseconds.size()), 0,
                   caption.c_str(), 0.0F, top, size);
  // The line is drawn on the graph just drawn. ImGui's own graphs have no
  // such line. The graph's frame is `size` from the top left of the item
  // (whose rectangle also takes in the label, to its right), and the values
  // are plotted inside it, the frame's padding in from each side: the line
  // is placed within that same inner rectangle.
  if (budget > 0.0 && top > 0.0F) {
    const ImVec2 padding = ImGui::GetStyle().FramePadding;
    const ImVec2 corner = ImGui::GetItemRectMin();
    const ImVec2 inner_min{corner.x + padding.x, corner.y + padding.y};
    const ImVec2 inner_max{corner.x + size.x - padding.x, corner.y + size.y - padding.y};
    const float y = inner_max.y - ((inner_max.y - inner_min.y) * static_cast<float>(budget) / top);
    ImGui::GetWindowDrawList()->AddLine(ImVec2{inner_min.x, y}, ImVec2{inner_max.x, y},
                                        ImGui::ColorConvertFloat4ToU32(look.caution));
  }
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
bool number_slider(const char *label, float &value, float least, float most, const char *format) {
  float edited = value;
  if (!ImGui::SliderFloat(label, &edited, least, most, format, ImGuiSliderFlags_AlwaysClamp)) {
    return false;
  }
  if (!(edited >= least && edited <= most)) {
    return false;
  }
  value = edited;
  return true;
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
void camera_controls(float &vertical_fov) {
  float degrees = glm::degrees(vertical_fov);
  if (number_slider("Field of view", degrees, 15.0F, 110.0F, "%.0f degrees")) {
    vertical_fov = glm::radians(degrees);
  }
  text("From the bottom of the view to the top.");
}

// A control for a colour of light. The three numbers are linear, as the
// renderer uses them, not the sRGB numbers of a colour picker, and 1 is a
// screen's white. Light may be brighter than that, which the "HDR" flag
// allows: without it ImGui stops each number at 1. The little square beside
// them shows the colour as far as a screen can, because ImGui's colours reach
// the window unconverted (see above).
void light_colour(const char *label, glm::vec3 &colour) {
  std::array<float, 3> values{colour.r, colour.g, colour.b};
  if (ImGui::ColorEdit3(label, values.data(),
                        ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)) {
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

// Sliders for where the sun is and what its light is like. A widget returns
// true on the frame its value was changed, and only then is the sun written
// to: turning angles into a direction and back every frame would let rounding
// creep in.
void sun_controls(gfx::Sun &sun) {
  const gfx::SkyAngles angles = gfx::sky_angles(sun.towards);
  float bearing = glm::degrees(angles.bearing);
  float height = glm::degrees(angles.elevation);
  bool moved = number_slider("Bearing", bearing, 0.0F, 360.0F, "%.0f degrees");
  // Stops short of straight overhead, where the bearing means nothing and
  // would be lost. With air the sun may set: below the horizon its light no
  // longer reaches the scene, and the sky goes dark.
  moved |= number_slider("Height", height, sun.air ? -30.0F : 0.0F, 89.0F, "%.0f degrees");
  if (moved) {
    sun.towards = gfx::direction_towards(
        {.bearing = glm::radians(bearing), .elevation = glm::radians(height)});
  }
  light_colour("Sunlight", sun.colour);
  // The light from everything else round the scene: three colours, blended by
  // height. The renderer works out its lighting again when one changes.
  light_colour("Sky overhead", sun.surroundings.overhead);
  light_colour("Sky at horizon", sun.surroundings.horizon);
  light_colour("From below", sun.surroundings.below);
  text("Bearing 0 is north (-Z), 90 east (+X).");
  text("1 is a screen's white. Light may be brighter.");
}

// A slider for a number shown as a multiple of `unit`, for coefficients that
// are a few thousandths: the air's scattering per kilometre is shown in
// thousandths. The limits are in the shown units.
bool scaled_slider(const char *label, float &value, float unit, float least, float most,
                   const char *format) {
  float shown = value / unit;
  if (!number_slider(label, shown, least, most, format)) {
    return false;
  }
  value = shown * unit;
  return true;
}

// The same for each of red, green and blue, with one slider each.
bool scaled_colour(const char *label, glm::vec3 &value, float unit, float most) {
  bool moved = false;
  ImGui::PushID(label);
  const std::array<const char *, 3> parts{"red", "green", "blue"};
  for (int part = 0; part < 3; ++part) {
    const std::string name =
        std::format("{} ({})", label, parts.at(static_cast<std::size_t>(part)));
    moved |= scaled_slider(name.c_str(), value[part], unit, 0.0F, most, "%.2f");
  }
  ImGui::PopID();
  return moved;
}

// The dials for how the sky looks (gfx::SkyStyle), and the air's own numbers
// (gfx::Atmosphere), for a scene whose sun has air (docs/notes/sky.md,
// "Dials"). Every slider stops at numbers gfx::check accepts, and the tables
// are remade when the air changes, which takes well under a millisecond.
void sky_controls(gfx::Sun &sun) {
  if (!sun.air) {
    text("This scene's sun has no air, and so no sky.");
    return;
  }
  gfx::SkyStyle &style = sun.style;
  text("How it looks:");
  number_slider("Air on sunlight", style.air_on_sunlight, 0.0F, 1.0F, "%.2f");
  float lowest = glm::degrees(style.lowest_light);
  if (number_slider("Lowest light", lowest, 0.0F, 30.0F, "%.0f degrees")) {
    style.lowest_light = glm::radians(lowest);
  }
  number_slider("Sun's size", style.disc_size, 0.25F, 20.0F, "%.2f times");
  number_slider("Sun's brightness", style.disc_brightness, 0.0F, 4.0F, "%.2f times");
  number_slider("Sky's brightness", style.sky_brightness, 0.0F, 4.0F, "%.2f times");
  light_colour("Sky's tint", style.sky_tint);
  if (ImGui::Button("Style as the air has it")) {
    style = gfx::SkyStyle{};
  }

  ImGui::Separator();
  text("The air (per km, in thousandths; heights in km):");
  gfx::Atmosphere &air = *sun.air;
  scaled_colour("Molecules", air.rayleigh_scattering, 1e-3F, 100.0F);
  number_slider("Molecules' height", air.rayleigh_height, 0.5F, 30.0F, "%.1f km");
  scaled_slider("Haze", air.mie_scattering, 1e-3F, 0.0F, 100.0F, "%.2f");
  scaled_slider("Haze's absorption", air.mie_absorption, 1e-3F, 0.0F, 20.0F, "%.2f");
  number_slider("Haze's height", air.mie_height, 0.1F, 10.0F, "%.2f km");
  number_slider("Haze's glow", air.mie_asymmetry, 0.0F, 0.99F, "%.2f");
  scaled_colour("Ozone", air.ozone_absorption, 1e-3F, 10.0F);
  number_slider("Ground's albedo", air.ground_albedo, 0.0F, 1.0F, "%.2f");
  if (ImGui::Button("The Earth's air")) {
    air = gfx::Atmosphere{};
  }
}

// Where a light in the sky is, as a bearing and a height, from -30 degrees
// to 89. Written to only when moved, as sun_controls does.
void sky_direction(glm::vec3 &towards) {
  const gfx::SkyAngles angles = gfx::sky_angles(towards);
  float bearing = glm::degrees(angles.bearing);
  float height = glm::degrees(angles.elevation);
  bool moved = number_slider("Bearing", bearing, 0.0F, 360.0F, "%.0f degrees");
  moved |= number_slider("Height", height, -30.0F, 89.0F, "%.0f degrees");
  if (moved) {
    towards = gfx::direction_towards(
        {.bearing = glm::radians(bearing), .elevation = glm::radians(height)});
  }
}

// The moon's dials (gfx::Moon, docs/notes/night.md).
void moon_controls(gfx::Moon &moon) {
  ImGui::PushID("moon");
  sky_direction(moon.towards);
  light_colour("Moonlight", moon.colour);
  number_slider("Air on moonlight", moon.air_on_moonlight, 0.0F, 1.0F, "%.2f");
  number_slider("Air's colour", moon.air_colour, 0.0F, 1.0F, "%.2f");
  number_slider("Sky glow", moon.sky_glow, 0.0F, 8.0F, "%.2f times");
  number_slider("Moon's size", moon.disc_size, 0.25F, 20.0F, "%.2f times");
  number_slider("Moon's brightness", moon.disc_brightness, 0.0F, 20.0F, "%.2f times");
  light_colour("Moon's tint", moon.disc_tint);
  number_slider("Phase shown", moon.phase, 0.0F, 1.0F, "%.2f");
  text("Moonlight: above the air, on a white surface facing it.");
  text("Air's colour: 0 as the eye sees a moonlit sky, 1 as a camera.");
  ImGui::PopID();
}

// The stars' dials (gfx::Stars, docs/notes/night.md).
void star_controls(gfx::Stars &stars) {
  ImGui::PushID("stars");
  number_slider("Brightness", stars.brightness, 0.0F, 20.0F, "%.2f times");
  number_slider("How many", stars.density, 0.0F, 8.0F, "%.2f times");
  number_slider("Twinkle", stars.twinkle, 0.0F, 1.0F, "%.2f");
  number_slider("Twinkle speed", stars.twinkle_speed, 0.0F, 10.0F, "%.2f a second");
  light_colour("Tint", stars.tint);
  float gone = glm::degrees(stars.gone_above);
  float full = glm::degrees(stars.full_below);
  if (number_slider("Gone above", gone, -30.0F, 10.0F, "%.0f degrees")) {
    stars.gone_above = glm::radians(gone);
  }
  if (number_slider("All below", full, -40.0F, 10.0F, "%.0f degrees")) {
    stars.full_below = glm::radians(full);
  }
  text("They fade in between the two heights of the sun.");
  ImGui::PopID();
}

// The day and night's dials (gfx::DayCycle, docs/notes/night.md): the time and
// how fast it goes, where on the planet and when in the year, the moon's age,
// and the look by time of day. While it has a cycle the scene's sun and moon
// are placed by it, and their own bearing and height sliders are overruled.
void day_controls(gfx::DayCycle &cycle) {
  ImGui::PushID("day");
  number_slider("Time", cycle.hours, 0.0F, 23.99F, "%.2f hours");
  ImGui::Checkbox("Running", &cycle.running);
  number_slider("Speed", cycle.hours_per_second, 0.0F, 4.0F, "%.2f hours a second");
  float latitude = glm::degrees(cycle.latitude);
  if (number_slider("Latitude", latitude, -89.0F, 89.0F, "%.0f degrees")) {
    cycle.latitude = glm::radians(latitude);
  }
  float season = glm::degrees(cycle.season);
  if (number_slider("Season", season, -23.44F, 23.44F, "%.1f degrees")) {
    cycle.season = glm::radians(season);
  }
  text("Season: the sun over the equator; +23 midsummer, -23 midwinter.");
  number_slider("Moon's age", cycle.moon_age, 0.0F, gfx::lunar_month, "%.1f days");
  text("0 new, 7 half, 15 full, 22 half.");
  light_colour("Surroundings by day", cycle.day_surroundings);
  light_colour("At twilight", cycle.twilight_surroundings);
  light_colour("At night", cycle.night_surroundings);
  number_slider("Exposure by day", cycle.day_exposure, -4.0F, 12.0F, "%.1f stops");
  number_slider("At twilight", cycle.twilight_exposure, -4.0F, 12.0F, "%.1f stops");
  number_slider("At night", cycle.night_exposure, -4.0F, 12.0F, "%.1f stops");
  ImGui::PopID();
}

// The scene's point lights (gfx::PointLight): for each, its colour, how far
// it reaches and how big it is, and one dial for all of their brightness.
void light_controls(std::vector<gfx::PointLight> &lights) {
  // All at once: each click makes every light a quarter brighter, or takes
  // that away. Buttons rather than a slider, because a slider held still
  // reports its value every frame, and would multiply the lights every
  // frame.
  constexpr float step = 1.25F;
  float times = 1.0F;
  if (ImGui::Button("All brighter")) {
    times = step;
  }
  ImGui::SameLine();
  if (ImGui::Button("All dimmer")) {
    times = 1.0F / step;
  }
  if (times != 1.0F) {
    for (gfx::PointLight &light : lights) {
      light.colour *= times;
    }
  }
  for (std::size_t index = 0; index < lights.size(); ++index) {
    gfx::PointLight &light = lights[index];
    ImGui::PushID(static_cast<int>(index));
    const std::string name = std::format("Light {}", index + 1);
    light_colour(name.c_str(), light.colour);
    number_slider("Reach", light.reach, 0.5F, 50.0F, "%.1f m");
    number_slider("Size", light.size, 0.01F, 2.0F, "%.2f m");
    ImGui::PopID();
  }
  text("Colour: the light on a white surface a metre away.");
}

// What every material's picture of bumps is applied by, for seeing what the
// pictures do (docs/notes/materials.md, "Bumps"). It changes nothing in a
// scene with no such pictures.
//
// The slider stops at four times, which is well past where bumps look like
// anything real: far enough to find a faint picture by.
constexpr float bump_strength_limit = 4.0F;
void surface_controls(float &bump_strength) {
  number_slider("Bumps", bump_strength, 0.0F, bump_strength_limit, "%.2f times");
  text("0 is flat, 1 as each material was made.");
}

// The settings of smooth edges (gfx::Smoothing, docs/notes/anti-aliasing.md),
// for trying what each does while looking at it. Their ends are ones the
// renderer accepts: a share of nothing would show no new frame at all, and is
// refused (gfx::check_mix), so the share stops short of it.
//
// The same guard as number_slider's for the whole number: typed in with Ctrl
// and click, any number arrives, and one past the ends is not kept.
bool count_slider(const char *label, std::uint32_t &value, int least, int most,
                  const char *format) {
  int edited = static_cast<int>(value);
  if (!ImGui::SliderInt(label, &edited, least, most, format, ImGuiSliderFlags_AlwaysClamp)) {
    return false;
  }
  if (edited < least || edited > most) {
    return false;
  }
  value = static_cast<std::uint32_t>(edited);
  return true;
}

void smoothing_controls(gfx::Smoothing &smoothing) {
  // Less of the new frame is smoother and slower to catch up with change.
  number_slider("New frame", smoothing.fresh_share, 0.02F, 1.0F, "%.2f of the mix");
  // Less lets less of the frames before through where the picture changes:
  // fewer trails, and edges less smooth.
  number_slider("Kept within", smoothing.spread, 0.0F, 8.0F, "%.2f deviations");
  // How many spots inside a pixel the frames are drawn from before they come
  // round again.
  count_slider("Spots", smoothing.cycle, 1, 32, "%d in a pixel");
  if (ImGui::Button("As they were")) {
    smoothing = gfx::Smoothing{};
  }
}

// Ways of looking at the sun's maps (docs/notes/shadows.md).
void shadow_controls(ShadowViews &shadows) {
  ImGui::Checkbox("Colour each map's stretch", &shadows.colour_stretches);
  text("Red is the nearest map, then green, blue and yellow.");
  text("Where two mix, so do their colours.");
  ImGui::Checkbox("Show the maps", &shadows.show_maps);
}

// The exposure, and the curve that brings light brighter than a screen's
// white into range (docs/notes/tone-mapping.md).
void display_controls(gfx::Display &display) {
  number_slider("Exposure", display.exposure_stops, -6.0F, 6.0F, "%+.1f stops");
  // In the order of gfx::ToneMap's numbers.
  constexpr std::array<const char *, 4> curves{"None (cut off at white)", "Reinhard",
                                               "ACES (filmic)", "Neutral"};
  int chosen = static_cast<int>(std::to_underlying(display.tone_map));
  // The plain kind of combo, for a fixed list of names: it returns true on
  // the frame another is picked.
  if (ImGui::Combo("Curve", &chosen, curves.data(), static_cast<int>(curves.size()))) {
    display.tone_map = static_cast<gfx::ToneMap>(chosen);
  }
  text("Each stop doubles or halves the light.");
  // A tick box: Checkbox returns true on the frame it is clicked, having
  // already changed the bool it was given.
  bool smooth = display.smoothing.has_value();
  if (ImGui::Checkbox("Smooth edges", &smooth)) {
    display.smoothing = smooth ? std::optional{gfx::Smoothing{}} : std::nullopt;
  }
  if (display.smoothing.has_value()) {
    smoothing_controls(*display.smoothing);
  }
}

// A list that drops down to pick the scene from, with what the scene shown is
// for under it. A "combo" in ImGui is a box showing the present choice that
// opens into a list: BeginCombo returns true while the list is open, and only
// then are its rows described. As with a slider, there is no "choice made"
// event: Selectable returns true on the frame its row is clicked.
void scene_chooser(SceneMenu &menu) {
  if (menu.current >= menu.titles.size()) {
    return;
  }
  // ImGui wants text that ends with a zero, which a string_view may not.
  const std::string shown{menu.titles[menu.current]};
  if (ImGui::BeginCombo("Scene", shown.c_str())) {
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
  // Wrapped at the panel's width, which the lines above it set.
  ImGui::PushTextWrapPos(0.0F);
  text(menu.about);
  ImGui::PopTextWrapPos();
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

void Overlay::sun_map_window(std::span<const vk::ImageView> maps, bool &open) {
  ImGui::SetNextWindowPos(ImVec2{460.0F, 12.0F}, ImGuiCond_FirstUseEver);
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

void Overlay::debug_panel(const DebugStats &stats, float &vertical_fov, gfx::Sun &sun,
                          std::vector<gfx::PointLight> &lights, std::optional<gfx::DayCycle> &cycle,
                          float &bump_strength, gfx::Display &display, ShadowViews &shadows,
                          SceneMenu &scenes) {
  ImGui::SetNextWindowPos(ImVec2{12.0F, 12.0F}, ImGuiCond_FirstUseEver);
  if (ImGui::Begin("Debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const double frames_per_second =
        stats.frame_milliseconds > 0.0 ? 1000.0 / stats.frame_milliseconds : 0.0;
    text(std::format("{:.2f} ms per frame ({:.0f} per second)", stats.frame_milliseconds,
                     frames_per_second));
    text(std::format("{} frames, {} simulation steps", stats.frames, stats.simulation_steps));
    if (stats.gpu_times) {
      text(std::format("{:.2f} ms on the GPU", stats.gpu_times->total));
    } else {
      text("No times from the GPU yet.");
    }
    // The last few seconds, with the budget as a line across.
    time_graph(*m_look, "CPU", stats.cpu_history, stats.budget_milliseconds);
    time_graph(*m_look, "GPU", stats.gpu_history, stats.budget_milliseconds);
    text(std::format("The line is the budget: {:.1f} ms.", stats.budget_milliseconds));
    // Each pass's share of the GPU's time, which can be folded away.
    if (stats.gpu_times && ImGui::TreeNodeEx("GPU passes", ImGuiTreeNodeFlags_DefaultOpen)) {
      for (std::size_t pass = 0; pass < gfx::pass_count; ++pass) {
        text(std::format("{:>13}  {:6.3f} ms", gfx::pass_names.at(pass),
                         stats.gpu_times->passes.at(pass)));
      }
      ImGui::TreePop();
    }
    ImGui::Separator();
    text(std::format("GPU: {}", stats.gpu_name));
    text(std::format("Validation messages: {}", stats.validation_messages));
    // Our own buffers only; ImGui's are not counted. "Reserved" is what the
    // allocator has taken from the driver to cut them from.
    constexpr double megabyte = 1024.0 * 1024.0;
    text(std::format("GPU memory: {} allocations, {:.2f} MB ({:.0f} MB reserved)",
                     stats.gpu_memory.allocations,
                     static_cast<double>(stats.gpu_memory.bytes_used) / megabyte,
                     static_cast<double>(stats.gpu_memory.bytes_reserved) / megabyte));
    ImGui::Separator();
    text(std::format("Camera: {:.2f}, {:.2f}, {:.2f}", stats.camera_position.x,
                     stats.camera_position.y, stats.camera_position.z));
    text("Hold the right mouse button to look around.");
    text("W A S D move, Q and E go down and up, Shift is faster.");
    ImGui::Separator();
    scene_chooser(scenes);
    // A heading that folds away what is under it, open to begin with.
    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
      camera_controls(vertical_fov);
    }
    if (cycle && ImGui::CollapsingHeader("Time of day", ImGuiTreeNodeFlags_DefaultOpen)) {
      day_controls(*cycle);
    }
    if (ImGui::CollapsingHeader("Sun", ImGuiTreeNodeFlags_DefaultOpen)) {
      sun_controls(sun);
    }
    if (ImGui::CollapsingHeader("Sky", sun.air ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
      sky_controls(sun);
    }
    if (sun.moon && ImGui::CollapsingHeader("Moon", ImGuiTreeNodeFlags_DefaultOpen)) {
      moon_controls(*sun.moon);
    }
    if (sun.stars && ImGui::CollapsingHeader("Stars", ImGuiTreeNodeFlags_DefaultOpen)) {
      star_controls(*sun.stars);
    }
    if (!lights.empty() && ImGui::CollapsingHeader("Lights", ImGuiTreeNodeFlags_DefaultOpen)) {
      light_controls(lights);
    }
    if (ImGui::CollapsingHeader("Surfaces", ImGuiTreeNodeFlags_DefaultOpen)) {
      surface_controls(bump_strength);
    }
    if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
      display_controls(display);
    }
    // Closed to begin with: for looking into how shadows are made, not for
    // everyday use.
    if (ImGui::CollapsingHeader("Shadow maps")) {
      shadow_controls(shadows);
    }
  }
  // End is called whether or not Begin returned true; that is ImGui's rule.
  ImGui::End();
  // The maps' window is a window of its own, after the panel's.
  if (shadows.show_maps) {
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
