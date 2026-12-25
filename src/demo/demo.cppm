// airship.demo: the test scenes. Each is a small world made to try one thing
// the engine can do: what is in it, where it is seen from and how it is lit.
// The module describes scenes as plain data and draws nothing, so it uses the
// types airship.gfx is handed and never the GPU.
export module airship.demo;

import std;
import glm;
import airship.assets;
import airship.gfx;
import airship.sim;
export import :afloat;
export import :ground;
export import :note;
export import :surfaces;

export namespace airship::demo {

// The files the scenes are made from, read into memory once. They are few and
// small, so every scene's files are read whichever scene is shown.
struct Resources {
  assets::Image checker;
  assets::Model airship;
  assets::Model detailed_airship;
  // A test scene that is a file, with its own camera and sun
  // (assets/scenes/test-scene.glb).
  assets::Model test_scene;
  // Khronos' standard test of metal and roughness: spheres from metal at the
  // top to not at the bottom, and from smooth on the left to rough on the
  // right (assets/khronos/MetalRoughSpheres.glb).
  assets::Model metal_rough_spheres;
};

// Reads them from the folder the game's assets are in. Throws assets::Error if
// one is missing or cannot be read.
[[nodiscard]] Resources load_resources(const std::filesystem::path &asset_directory);

// A model as it was read from a file, in the layout the renderer takes. The
// renderer does not know about model files, nor the loader about the GPU;
// this carries the one to the other. The model must outlive what is
// returned, whose textures point at its pictures. Throws assets::Error if a
// mesh names a material, or a material a picture, that the model does not
// have.
[[nodiscard]] gfx::ModelSource model_source(const assets::Model &model);

// One scene, ready to be shown.
struct Setup {
  // What is drawn. Its textures point at pixels in the Resources it was built
  // from, which must stay where they are until a gfx::Scene has been made,
  // or at pictures the scene worked out, which it keeps for as long as the
  // program runs.
  gfx::SceneSource content;
  // The colour of the background.
  gfx::Colour sky;
  gfx::Sun sun;
  // Lights at places in the scene, beside the sun (gfx::PointLight). The
  // debug panel can change them.
  std::vector<gfx::PointLight> lights;
  // For a scene with a day and a night: the time of day, which moves the sun
  // and the moon and sets the look each frame (gfx::DayCycle). The debug
  // panel can stop it, or set the time.
  std::optional<gfx::DayCycle> cycle;
  // For a scene whose sea has waves: the dials its trains are made from
  // (sim::make_waves, docs/notes/waves.md). The debug panel can change them.
  // They do nothing in a scene with no sea.
  std::optional<sim::WaveSettings> waves;
  // For a scene with boxes in its sea: each box as it starts, and which of
  // content.items is drawn as it (Floating). The simulation moves them, a
  // step at a time, and they do nothing in a scene with no sea.
  std::vector<Floating> floats;
  // How the picture is brought to the screen: the exposure, and the curve
  // that deals with light brighter than a screen's white.
  gfx::Display display;
  // Where the camera starts, and the point it starts by looking at.
  glm::vec3 camera_position{0.0F};
  glm::vec3 camera_target{0.0F};
  // How much the camera takes in: the angle from the bottom of its view to
  // the top, in radians. Sixty degrees is an ordinary view. A small angle
  // from far away is a long lens, which shows things at the edge of the
  // picture in nearly the shape of those in the middle.
  float camera_view = glm::radians(60.0F);
  // For a scene in which things move: called before every frame with the
  // seconds since the scene was shown and the placements of content.items,
  // in their order, to change in place. At no seconds it leaves them as
  // content has them. Nothing for a scene that stands still.
  void (*animate)(float seconds, std::span<glm::mat4> placements) = nullptr;
};

// The game's trains of waves as a frame is told of them
// (gfx::View::sea_waves): each with where it is in its cycle after `seconds`
// at `around`, a place on the sea east and south in metres, which is what
// goes in gfx::View::sea_waves_around. No more of them than a frame has
// room for, the longest first if they were made by sim::make_waves.
[[nodiscard]] std::vector<gfx::SeaWave> waves_drawn(std::span<const sim::Wave> waves,
                                                    glm::vec2 around, double seconds);

// How many lux of a file's sun make the game's 1, a screen's white on a white
// surface facing it. Blender writes a sun's strength, in watts a square
// metre, as lux by multiplying by 683 (the exporter's "standard" units), so
// a Blender sun of strength 1 is the game's 1.
inline constexpr float lux_per_unit = 683.0F;

// A model read from a file, shown as a scene: from the first camera the file
// places, if it places one, and under the first directional light, if it has
// one, as the sun. Of the camera, where it is, the way it looks and how much
// it sees from top to bottom are taken; not its roll, since the game's camera
// is one that turns and tilts but never leans, nor its shape, since the
// picture is the window's shape. Without them, from where model_alone would look and under
// its sun. The model must outlive what is returned, as with model_source.
[[nodiscard]] Setup file_scene(const assets::Model &model);

// A scene in the list: what it is called, and how to build it.
struct Entry {
  // What the scene is asked for by, on the command line: lower-case words
  // joined by hyphens.
  std::string_view name;
  // What it is called in a menu.
  std::string_view title;
  // One sentence on what it is for.
  std::string_view about;
  Setup (*build)(const Resources &resources);
};

// Every scene, in the order a menu shows them: first the stages the renderer
// went through, oldest first, then the others.
[[nodiscard]] std::span<const Entry> scenes();

// The scene shown when none is asked for.
[[nodiscard]] const Entry &starting_scene();

// The scene with that name, or nothing.
[[nodiscard]] const Entry *find_scene(std::string_view name);

} // namespace airship::demo
