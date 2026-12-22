export module airship.demo:note;

import std;
import glm;
import airship.gfx;

export namespace airship::demo {

// A note of a view: everything needed to see again what was on screen at one
// moment, with a few words on why it was worth noting. Which scene, where the
// camera was and which way it faced, how far the scene's clock had run, and
// what every dial of the debug panel was set to.
//
// It is saved as a text file of `name = value` lines (core::Values), so that
// it can be read by eye, and the game can be started from one (`--note`). The
// names are those of the fields here and in airship.gfx, so that a line can be
// found in the code by searching for it. Angles are in radians and colours are
// linear, as the fields are; the debug panel shows some of them in other units.
struct Note {
  std::string title;
  // What looked wrong, in the words of whoever saw it. May be several lines.
  std::string description;
  // The scene's name, as Entry::name and `--scene` have it.
  std::string scene;

  // The camera, as scene::Camera has it.
  glm::vec3 camera_position{0.0F};
  glm::quat camera_orientation{1.0F, 0.0F, 0.0F, 0.0F};
  float camera_vertical_fov = glm::radians(60.0F);

  // How long the scene had been shown, in seconds: what moves in it is placed
  // by this, and shaders are told it (gfx::View::time).
  float seconds = 0.0F;

  // What a scene starts with (Setup) and the panel then changes. Whether the
  // sun has air, a moon and stars, how many lights there are, and whether
  // there is a day and a night are the scene's to say: a note records the
  // settings of what its scene has, and reading one does not add or remove
  // any of them.
  gfx::Sun sun;
  std::vector<gfx::PointLight> lights;
  std::optional<gfx::DayCycle> cycle;
  gfx::Display display;
  float bump_strength = 1.0F;
  // What is lit is coloured by the shadow map it was read from
  // (gfx::View::colour_stretches).
  bool colour_stretches = false;
};

// The note as the text of a file. `remarks` are written first, as comments:
// things a reader wants to know that are not settings, such as the size of
// the window and the GPU. They are not read back.
[[nodiscard]] std::string to_text(const Note &note, std::span<const std::string> remarks = {});

// The name a note's file is given: when it was saved, to the second and in
// UTC, then its title cut down to what is safe in a file's name on every
// system. Sorted by name, notes are in the order they were saved.
//   2026-12-22-141503-the-shadow-under-the-gondola.note
[[nodiscard]] std::string file_name(const Note &note, std::chrono::system_clock::time_point saved);

// Writes the note as a file in `folder`, which is made if it is not there,
// and returns the file. A file that is already there is never written over:
// the new one's name is given a number. Returns why not, as a sentence, if
// the file could not be written.
[[nodiscard]] std::expected<std::filesystem::path, std::string>
save(const Note &note, std::span<const std::string> remarks, const std::filesystem::path &folder,
     std::chrono::system_clock::time_point saved);

// The scene a note's text names, if it names one. Asked before the rest is
// read, because the rest is read over that scene's own settings.
[[nodiscard]] std::optional<std::string> scene_named_in(std::string_view text);

// Reads a note's text over `note`, which should hold the settings its scene
// starts with: a setting the text does not name stays as it was. Returns what
// could not be applied, each as a sentence: values that made no sense or that
// the renderer would refuse, names this version of the game has no setting for
// (a dial that was since renamed, or a moon in a scene that has none), and
// settings the scene's time of day decides otherwise. None means the note was
// applied whole. Whatever the text says, what `note` then holds can be drawn.
[[nodiscard]] std::vector<std::string> read_over(std::string_view text, Note &note);

} // namespace airship::demo
