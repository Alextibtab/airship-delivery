// airship.ui: the debug overlay, and later the in-game interface. This is the
// only module that includes Dear ImGui.
export module airship.ui;

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.platform;

export namespace airship::ui {

// Thrown when the overlay cannot be set up.
class Error : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// The numbers the debug panel shows.
struct DebugStats {
  std::string_view gpu_name;
  double frame_milliseconds{};
  std::uint64_t frames{};
  std::uint64_t simulation_steps{};
  std::uint64_t validation_messages{};
  gfx::MemoryUsage gpu_memory;
  glm::vec3 camera_position{0.0F};
};

// The scenes the debug panel offers, and the one being shown.
struct SceneMenu {
  // One title for each scene, in the order they are listed.
  std::span<const std::string_view> titles;
  // A sentence on what the scene being shown is for.
  std::string_view about;
  // Which of `titles` is being shown. The panel changes this when another is
  // picked, and does nothing else: showing the scene is up to the caller.
  std::size_t current{};
};

// The sun's shadows as the debug panel sets them: whether there are any, and
// how they are divided among maps and how far they reach (gfx::Shadows;
// docs/notes/shadows.md, "Several maps at once"). The panel leaves `nearest`
// and `casters` alone.
struct ShadowSettings {
  bool shown = true;
  gfx::Shadows shadows{};
};

// Dear ImGui drawn over the game. ImGui is an "immediate mode" UI: there are no
// widget objects to create and keep. Every frame, code simply says what should be
// on screen ("a window called Debug, containing this text"), and ImGui works out
// the triangles to draw and what the mouse is doing to them.
//
// Each frame goes: poll the frame's events, begin_frame, then any panels, then
// end_frame, and finally the renderer is given drawer() so the result is drawn
// on top of the scene.
class Overlay {
public:
  // All three must outlive the overlay. The device must have been created for
  // the window.
  Overlay(platform::Context &context, const platform::Window &window, const gfx::Device &device);
  ~Overlay();

  Overlay(const Overlay &) = delete;
  Overlay &operator=(const Overlay &) = delete;

  void begin_frame();
  // A small window with frame timing and the GPU in use, a list to pick the
  // scene from, and controls that change `vertical_fov` (how wide the camera
  // sees, as the angle from the bottom of its view to the top, in radians:
  // scene::Camera::vertical_fov), `sun` (where it is in the sky and the
  // colours of its light), `bump_strength` (what every material's picture of
  // bumps is applied by: gfx::View::bump_strength), `shadows` and `display`
  // (the exposure and the tone-mapping curve). Whatever the controls are
  // given, `shadows.shadows` is left as something gfx::cascade_ends accepts,
  // so long as its `nearest` is under a metre.
  void debug_panel(const DebugStats &stats, float &vertical_fov, gfx::Sun &sun,
                   float &bump_strength, ShadowSettings &shadows, gfx::Display &display,
                   SceneMenu &scenes);
  void end_frame();

  // Draws what was built between begin_frame and end_frame. Pass it to
  // gfx::Renderer::draw_frame. The overlay must outlive the returned function.
  // The function throws Error if ImGui's Vulkan code fails, which in practice
  // means the GPU has run out of memory.
  [[nodiscard]] gfx::DrawOverlay drawer();

  // Whether the debug UI is using the mouse (the pointer is over a panel, or
  // one is being dragged) or the keyboard (a text box or another control is in
  // use). The game should then leave that input alone. The answer is worked out
  // by begin_frame from the events polled before it, so ask after begin_frame
  // to have it for this frame's input.
  [[nodiscard]] bool wants_mouse() const;
  [[nodiscard]] bool wants_keyboard() const;

private:
  // Builds ImGui's pipeline for images of this format, replacing any earlier one.
  void build_pipeline(vk::Format target_format);
  // Throws Error if a Vulkan call made by ImGui has failed since the last check.
  void throw_if_backend_failed(std::string_view action);

  platform::Context *m_context;
  const gfx::Device *m_device;
  // The format ImGui's pipeline was last built for. Undefined means not built yet.
  vk::Format m_pipeline_format = vk::Format::eUndefined;
  // The most recent error from a Vulkan call made inside ImGui, or eSuccess.
  vk::Result m_backend_failure = vk::Result::eSuccess;
};

} // namespace airship::ui
