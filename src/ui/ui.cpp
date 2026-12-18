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

namespace {

// ImGui's colours are sRGB values, but it writes them to the window unconverted,
// and the window's image expects linear ones (see docs/notes/vulkan.md, Colour).
// Converting the theme once makes panels look as designed. Blending of
// see-through parts is still slightly off, which is fine for a debug UI.
float srgb_to_linear(float encoded) {
  return encoded <= 0.04045F ? encoded / 12.92F : std::pow((encoded + 0.055F) / 1.055F, 2.4F);
}

void convert_theme_to_linear() {
  for (ImVec4 &colour : ImGui::GetStyle().Colors) {
    colour.x = srgb_to_linear(colour.x);
    colour.y = srgb_to_linear(colour.y);
    colour.z = srgb_to_linear(colour.z);
  }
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
// `by_multiples` makes equal lengths of the slider multiply the value by
// equal amounts, for a number worth setting to 20 and to 2000 alike.
bool number_slider(const char *label, float &value, float least, float most, const char *format,
                   bool by_multiples = false) {
  float edited = value;
  const ImGuiSliderFlags flags =
      ImGuiSliderFlags_AlwaysClamp | (by_multiples ? ImGuiSliderFlags_Logarithmic : 0);
  if (!ImGui::SliderFloat(label, &edited, least, most, format, flags)) {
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
  // would be lost.
  moved |= number_slider("Height", height, 0.0F, 89.0F, "%.0f degrees");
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

// The sun's shadows: whether there are any, how many maps they are divided
// among, where the first and sharpest map ends and how far they reach
// (docs/notes/shadows.md, "Several maps at once"). For finding numbers that
// suit a scene: the nearer the first map ends, the sharper the shadows by
// the camera; the further they reach, the coarser every map after the first.
//
// The first map may end from 1 to 16 m ahead and shadows reach from 20 m to
// 5 km, so that whatever the sliders say, the first map ends before the
// last: gfx::cascade_ends refuses anything else, and the renderer with it.
// What comes in from outside is brought inside those limits first, for the
// same reason.
constexpr float first_ends_least = 1.0F;
constexpr float first_ends_most = 16.0F;
constexpr float reach_least = 20.0F;
constexpr float reach_most = 5000.0F;
// How wide a shadow's soft edge is asked to be: from nothing, which is the
// narrowest a map can make, to half a metre.
constexpr float soft_most = 0.5F;
void shadow_controls(ShadowSettings &settings) {
  gfx::Shadows &shadows = settings.shadows;
  const auto within = [](float value, float least, float most, float otherwise) {
    return value >= least && value <= most ? value : otherwise;
  };
  const gfx::Shadows usual{};
  shadows.maps = std::clamp(shadows.maps, 1U, gfx::most_cascades);
  shadows.first_ends =
      within(shadows.first_ends, first_ends_least, first_ends_most, usual.first_ends);
  shadows.farthest = within(shadows.farthest, reach_least, reach_most, usual.farthest);
  shadows.soft = within(shadows.soft, 0.0F, soft_most, usual.soft);

  ImGui::Checkbox("Shadows", &settings.shown);
  // A whole number cannot be typed in as "nan", so this slider needs no copy.
  int maps = static_cast<int>(shadows.maps);
  if (ImGui::SliderInt("Maps", &maps, 1, static_cast<int>(gfx::most_cascades), "%d",
                       ImGuiSliderFlags_AlwaysClamp)) {
    shadows.maps = static_cast<std::uint32_t>(std::clamp(maps, 1, int{gfx::most_cascades}));
  }
  number_slider("First map ends", shadows.first_ends, first_ends_least, first_ends_most, "%.1f m");
  number_slider("Reach", shadows.farthest, reach_least, reach_most, "%.0f m", true);
  // Where each map stops, so the numbers can be seen and not only their
  // effect.
  std::string ends;
  for (const float end : gfx::cascade_ends(shadows)) {
    ends += std::format("{}{:.0f}", ends.empty() ? "" : ", ", end);
  }
  text(std::format("Maps end {} m ahead.", ends));
  number_slider("Soft edges", shadows.soft, 0.0F, soft_most, "%.2f m");
  text(std::format("Each map gets as near this as {} to {} pixels can.", gfx::narrowest_edge,
                   gfx::widest_edge));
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
                 const gfx::Device &device)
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
  ImGui::StyleColorsDark();
  convert_theme_to_linear();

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
  info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE;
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

void Overlay::begin_frame() {
  ImGui_ImplVulkan_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
}

void Overlay::debug_panel(const DebugStats &stats, float &vertical_fov, gfx::Sun &sun,
                          float &bump_strength, ShadowSettings &shadows, gfx::Display &display,
                          SceneMenu &scenes) {
  ImGui::SetNextWindowPos(ImVec2{12.0F, 12.0F}, ImGuiCond_FirstUseEver);
  // The panel is as large as what is in it, but no taller than the window
  // less the margin above and below it: with every section open there is
  // more than a small window has room for, and past that height the panel
  // scrolls.
  const float room = std::max(ImGui::GetIO().DisplaySize.y - 24.0F, 100.0F);
  ImGui::SetNextWindowSizeConstraints(ImVec2{0.0F, 0.0F},
                                      ImVec2{std::numeric_limits<float>::max(), room});
  if (ImGui::Begin("Debug", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    const double frames_per_second =
        stats.frame_milliseconds > 0.0 ? 1000.0 / stats.frame_milliseconds : 0.0;
    text(std::format("{:.2f} ms per frame ({:.0f} per second)", stats.frame_milliseconds,
                     frames_per_second));
    text(std::format("{} frames, {} simulation steps", stats.frames, stats.simulation_steps));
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
    if (ImGui::CollapsingHeader("Sun", ImGuiTreeNodeFlags_DefaultOpen)) {
      sun_controls(sun);
    }
    if (ImGui::CollapsingHeader("Surfaces", ImGuiTreeNodeFlags_DefaultOpen)) {
      surface_controls(bump_strength);
    }
    // Folded away to begin with: the sections above fill a small window.
    if (ImGui::CollapsingHeader("Shadows")) {
      shadow_controls(shadows);
    }
    if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
      display_controls(display);
    }
  }
  // End is called whether or not Begin returned true; that is ImGui's rule.
  ImGui::End();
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
