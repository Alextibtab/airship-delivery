// airship.ui: the debug overlay, and later the in-game interface. This is the
// only module that includes Dear ImGui.
export module airship.ui;

import std;
import glm;
import vulkan;
import airship.gfx;
import airship.platform;
import airship.sim;

export import :theme;

namespace airship::ui {

// A Theme turned into what Dear ImGui takes, with the typefaces loaded. It is
// defined in ui.cpp, since only that file may name ImGui's types.
struct Look;

} // namespace airship::ui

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
  // How long the last frame whose times are known took on the GPU, pass by
  // pass (gfx::Renderer::gpu_times), if any are.
  std::optional<gfx::PassTimes> gpu_times = std::nullopt;
  // The time each of the last few seconds of frames took, oldest first, in
  // milliseconds: from one frame's start to the next on the CPU, and on the
  // GPU. Shown as graphs.
  std::span<const float> cpu_history;
  std::span<const float> gpu_history;
  // What a frame may take, in milliseconds: drawn across the graphs.
  double budget_milliseconds{};
  // The sun's maps as grey pictures (gfx::Renderer::sun_map_pictures), for
  // showing when the panel asks. They must last as long as the overlay does
  // and stay the same views: the overlay makes ImGui textures of them once.
  // None on a GPU that cannot show them.
  std::span<const vk::ImageView> sun_maps;
};

// How the sun's shadows are found and ways of looking at its maps, from the
// debug panel (docs/notes/shadows.md, "Seeing the maps"). The first two do
// nothing while `by_rays` has the shadows found without maps.
struct ShadowViews {
  // Colour what is lit by which map it was read from (gfx::View::colour_stretches).
  bool colour_stretches = false;
  // Show the maps themselves, as grey pictures, in a window of their own.
  bool show_maps = false;
  // Find the shadows by following rays and not from the maps, where the GPU
  // can (gfx::Shadows::by_rays).
  bool by_rays = true;
};

// What the debug panel's "Note" page is filled in with, for a note of a view
// (demo::Note, docs/notes/view-notes.md). The panel only takes the words and
// says when the button is pressed; writing the file is up to the caller, who
// has the scene, the camera and the settings the note is of.
struct NoteForm {
  // The words as they are typed. ImGui's text boxes write into a block of
  // chars of a fixed length that ends with a zero, which is what these are.
  std::array<char, 80> title{};
  std::array<char, 1200> description{};
  // Set when "Save note" is pressed. The caller saves, says how it went in
  // the two below, and clears this.
  bool save_pressed = false;
  // How the last save went, for the page to show: the name of the file the
  // note is in, or why there is none. Empty until a note has been saved.
  std::string outcome;
  bool failed = false;
  // The whole path of that file, for "Copy path". Empty if there is none.
  std::string saved_path;
  // The picture saved with the last note, for the page to show: the frame as
  // the renderer set it aside on the GPU (gfx::Renderer::set_capture_aside),
  // and its width over its height. None if the last note has no picture.
  // The view must be good for as long as it is here.
  std::optional<vk::ImageView> picture;
  float picture_shape = 1.0F;
  // Which picture it is: the caller adds one for each new picture. The view
  // cannot say, because Vulkan may give a new view the same handle as one
  // that has been destroyed.
  std::uint64_t picture_number = 0;

  // A recording: every frame from "Record" to "Stop", saved with the note in
  // place of the one frame. The page sets what was pressed, and whoever
  // reads one puts it back to false.
  bool record_pressed = false;
  bool stop_pressed = false;
  bool discard_pressed = false;
  // And is told how it stands: whether one is being made, how many frames
  // are held (none: there is no recording), over how many seconds, and
  // whether it stopped by itself because it was full.
  bool recording = false;
  std::size_t recorded_frames = 0;
  float recorded_seconds = 0.0F;
  bool recording_full = false;
  // A recording being played (--note): which of its frames this is, counted
  // from one, and how many it has. Nought frames: none is being played.
  std::size_t playing_frame = 0;
  std::size_t playing_frames = 0;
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

// The camera's numbers that the panel's "Camera" page shows and changes.
// They are the free camera's own (scene::Camera and scene::FlyCamera), copied
// here by the program before the panel is drawn and back again after it, so
// that this module need not know the camera.
struct CameraDials {
  // How wide the camera sees: the angle from the bottom of its view to the
  // top, in radians.
  float vertical_fov{};
  // Flying: metres a second, how many times as fast with Shift held, and how
  // far a pixel of mouse movement turns the camera, in radians.
  float speed{};
  float fast_multiplier{};
  float sensitivity{};
  // Whether the scene has an airship to fly, and whether it is being flown:
  // the panel's tick and the F key both change the second.
  bool airship{};
  bool flying_airship{};
  // The flown airship as it is now, to show: metres a second, the throttle
  // from -1 to 1, its height in metres, and its bearing in radians.
  float airship_speed{};
  float airship_throttle{};
  float airship_height{};
  float airship_heading{};
  // Whether the scene has crates to let go from the airship, and whether
  // the panel's button was pressed this frame (the G key does the same).
  bool crates{};
  bool drop_crate{};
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
  // The first three must outlive the overlay. The device must have been
  // created for the window. `assets` is the game's assets folder, where the
  // theme's typefaces are looked for. Throws Error if a typeface is missing
  // or cannot be read, or the overlay cannot be set up.
  Overlay(platform::Context &context, const platform::Window &window, const gfx::Device &device,
          const std::filesystem::path &assets, const Theme &theme = {});
  ~Overlay();

  Overlay(const Overlay &) = delete;
  Overlay &operator=(const Overlay &) = delete;

  void begin_frame();
  // A small window with frame timing and the GPU in use, a list to pick the
  // scene from, and controls that change `camera` (how wide the camera sees
  // and how it flies: CameraDials), `sun` (where it is in the sky and the
  // colours of its light), `lights` (the scene's point lights), `cycle` (its
  // day and night, if it has one), `waves` (what the sea's waves are made
  // from, if the scene has any: shown on the Sea page),
  // `bump_strength` (what every material's picture of bumps is applied by:
  // gfx::View::bump_strength) and `display` (the exposure and the
  // tone-mapping curve). `note_form` is the form on its "Note" page.
  void debug_panel(const DebugStats &stats, CameraDials &camera, gfx::Sun &sun,
                   std::vector<gfx::PointLight> &lights, std::optional<gfx::DayCycle> &cycle,
                   std::optional<sim::WaveSettings> &waves, float &bump_strength,
                   gfx::Display &display, ShadowViews &shadows, SceneMenu &scenes,
                   NoteForm &note_form);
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
  // Shows the picture saved with the last note, as wide as the page.
  void note_picture(const NoteForm &form);
  // A window showing each of the sun's maps, open while `open` is.
  void sun_map_window(std::span<const vk::ImageView> maps, bool &open);

  platform::Context *m_context;
  const gfx::Device *m_device;
  // What the panels are drawn with. Behind a pointer because its type holds
  // ImGui's, which this file does not know.
  std::unique_ptr<Look> m_look;
  // The format ImGui's pipeline was last built for. Undefined means not built yet.
  vk::Format m_pipeline_format = vk::Format::eUndefined;
  // The most recent error from a Vulkan call made inside ImGui, or eSuccess.
  vk::Result m_backend_failure = vk::Result::eSuccess;
  // ImGui's handle for each map's picture, made the first time they are shown.
  std::vector<vk::DescriptorSet> m_map_textures;
  // The same for the picture on the Note page, and which picture it was made
  // for (NoteForm::picture_number).
  vk::DescriptorSet m_note_texture;
  std::uint64_t m_note_picture = 0;
  // Which page of the debug panel is open, counted down its list of pages.
  std::size_t m_page{};
};

} // namespace airship::ui
