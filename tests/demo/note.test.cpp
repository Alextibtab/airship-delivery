#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.demo;
import airship.gfx;
import airship.sim;

using namespace airship;

namespace {

// A note with everything a scene can have, and no two settings alike where
// that is cheap to arrange, so that one read into another's place would show.
demo::Note full_note() {
  demo::Note note;
  note.title = "The shadow under the gondola";
  note.description = "Steps along its edge.\nWorse as the sun gets low.";
  note.scene = "airship";
  note.camera_position = {1.5F, 20.25F, -3.125F};
  note.camera_orientation = glm::normalize(glm::quat{0.9F, 0.1F, -0.4F, 0.05F});
  note.camera_vertical_fov = 0.7F;
  note.seconds = 12.34F;
  note.sun.colour = {0.1F, 0.2F, 0.3F};
  note.sun.surroundings = {.overhead = {0.4F, 0.5F, 0.6F},
                           .horizon = {0.7F, 0.8F, 0.9F},
                           .below = {0.01F, 0.02F, 0.03F}};
  note.sun.style.sky_tint = {1.1F, 1.2F, 1.3F};
  note.sun.style.disc_size = 2.5F;
  note.sun.style.air_distance = 3.5F;
  note.sun.air = gfx::Atmosphere{.mie_asymmetry = 0.76F};
  note.sun.moon = gfx::Moon{.phase = 0.37F};
  note.sun.stars = gfx::Stars{.density = 1.7F};
  note.sun.cloud = gfx::Cloud{.centre = {120.0F, 900.0F, -3400.0F},
                              .size = {2100.0F, 800.0F, 1900.0F},
                              .seed = 7.0F,
                              .thickness = 0.012F,
                              .wisps = 0.35F,
                              .glow = 1.4F};
  note.sun.clouds = gfx::CloudLayer{.base = 750.0F,
                                    .height = 1100.0F,
                                    .cover = 0.55F,
                                    .size = 1800.0F,
                                    .towards = 2.5F,
                                    .speed = 14.0F,
                                    .seed = 3.0F,
                                    .thickness = 0.021F,
                                    .wisps = 0.45F,
                                    .glow = 0.8F,
                                    .step_rate = 3.0F,
                                    .reach = 35'000.0F};
  note.sun.sea = gfx::Sea{.level = -3.5F,
                          .colour = {0.02F, 0.05F, 0.11F},
                          .roughness = 0.35F,
                          .ripples = 0.21F,
                          .ripple_size = 9.5F,
                          .ripple_towards = 2.5F,
                          .ripple_speed = 0.7F};
  note.lights = {gfx::PointLight{.place = {1.0F, 2.0F, 3.0F}, .reach = 14.0F},
                 gfx::PointLight{.colour = {4.0F, 5.0F, 6.0F}, .size = 0.3F}};
  note.cycle = gfx::DayCycle{.hours = 19.4F, .running = false, .moon_age = 3.0F};
  note.waves = sim::WaveSettings{.seed = 7,
                                 .count = 11,
                                 .towards = 4.0F,
                                 .spread = 0.25F,
                                 .longest = 95.0F,
                                 .shorter = 0.8F,
                                 .steepness = 0.55F};
  note.display = {.tone_map = gfx::ToneMap::Neutral,
                  .smoothing = gfx::Smoothing{.cycle = 16, .fresh_share = 0.07F, .spread = 1.25F},
                  .cloud_detail = gfx::CloudDetail::Full};
  note.bump_strength = 0.6F;
  note.colour_stretches = true;
  note.shadows_by_rays = false;
  note.shadow_sun_width = 2.5F;
  note.shadow_edge_rays = 48;
  // As the game does every frame, and so as every note it writes has them:
  // what the time of day decides is what this time of day decides.
  const gfx::DayLook look = gfx::day_look(*note.cycle);
  note.sun.towards = look.towards_sun;
  note.sun.moon->towards = look.towards_moon;
  note.display.exposure_stops = look.exposure_stops;
  return note;
}

// A note of the same scene as full_note's, as that scene would start: it has
// the same things, each as it is made.
demo::Note same_scene_as_started() {
  demo::Note note;
  note.sun.air.emplace();
  note.sun.moon.emplace();
  note.sun.stars.emplace();
  note.sun.cloud.emplace();
  note.sun.clouds.emplace();
  note.sun.sea.emplace();
  note.lights.resize(2);
  note.cycle.emplace();
  note.waves.emplace();
  return note;
}

// What an optional holds. Throws, which fails the test, if it holds nothing.
template <typename T>
const T &held(const std::optional<T> &maybe) {
  if (!maybe) {
    throw std::runtime_error{"nothing where something was expected"};
  }
  return *maybe;
}

bool has(std::span<const std::string> problems, std::string_view problem) {
  return std::ranges::contains(problems, problem);
}

} // namespace

TEST_CASE("A note is written as lines that can be read by eye", "[demo][note]") {
  const std::vector<std::string> remarks{"Window 2560 by 1440."};
  const std::string text = demo::to_text(full_note(), remarks);
  const auto has_line = [&](std::string_view line) {
    return std::ranges::contains(std::views::split(text, '\n'), true,
                                 [&](auto part) { return std::string_view{part} == line; });
  };
  // The remarks come first, as comments.
  CHECK(text.starts_with("# Window 2560 by 1440.\n"));
  CHECK(has_line("title = The shadow under the gondola"));
  CHECK(has_line("description = Steps along its edge.\\nWorse as the sun gets low."));
  CHECK(has_line("scene = airship"));
  CHECK(has_line("camera.position = 1.5 20.25 -3.125"));
  CHECK(has_line("time.seconds = 12.34"));
  CHECK(has_line("cycle.running = no"));
  CHECK(has_line("light.1.colour = 4 5 6"));
  CHECK(has_line("display.tone_map = neutral"));
  CHECK(has_line("display.cloud_detail = full"));
  CHECK(has_line("display.smooth_edges = yes"));
  CHECK(has_line("smoothing.cycle = 16"));
  CHECK(has_line("shadows.colour_stretches = yes"));
  CHECK(has_line("shadows.by_rays = no"));
  CHECK(has_line("shadows.sun_width = 2.5"));
  CHECK(has_line("shadows.edge_rays = 48"));
  CHECK(has_line("waves.count = 11"));
  CHECK(has_line("waves.seed = 7"));
  CHECK(has_line("waves.steepness = 0.55"));
}

TEST_CASE("A note read back is the note that was written", "[demo][note]") {
  const demo::Note written = full_note();
  const std::string text = demo::to_text(written);
  CHECK(demo::scene_named_in(text) == "airship");

  demo::Note read = same_scene_as_started();
  const std::vector<std::string> problems = demo::read_over(text, read);
  CHECK(problems.empty());
  // Every setting has a line, so two notes with the same text are the same.
  CHECK(demo::to_text(read) == text);
  // And a few by name, in case writing and reading were wrong the same way.
  CHECK(read.description == written.description);
  CHECK(read.camera_position == written.camera_position);
  CHECK(read.camera_orientation == written.camera_orientation);
  CHECK(read.sun.towards == written.sun.towards);
  CHECK(held(read.sun.moon).phase == 0.37F);
  CHECK(held(read.sun.clouds).step_rate == 3.0F);
  CHECK(held(read.sun.clouds).reach == 35'000.0F);
  CHECK(read.lights[1].colour == glm::vec3{4.0F, 5.0F, 6.0F});
  CHECK(held(read.cycle).hours == 19.4F);
  CHECK_FALSE(held(read.cycle).running);
  CHECK(read.display.tone_map == gfx::ToneMap::Neutral);
  CHECK(read.display.cloud_detail == gfx::CloudDetail::Full);
  CHECK(held(read.display.smoothing).cycle == 16);
  CHECK(held(read.waves) == held(written.waves));
}

TEST_CASE("A note's waves are ones a sea can be made from", "[demo][note]") {
  // Each of these is outside what sim::make_waves takes, or is more trains
  // than a frame can be told of, and is refused.
  const std::string before = demo::to_text(same_scene_as_started());
  for (const std::string_view line : {
           "waves.count = 0",
           "waves.count = 17",
           "waves.longest = 0",
           "waves.shorter = 1",
           "waves.shorter = 0",
           "waves.steepness = -0.1",
           "waves.steepness = 0.95",
           "waves.towards = nan",
           "waves.spread = inf",
       }) {
    CAPTURE(line);
    demo::Note note = same_scene_as_started();
    CHECK(demo::read_over(line, note).size() == 1);
    CHECK(demo::to_text(note) == before);
  }
  // Both ends of what is allowed make a sea.
  demo::Note note = same_scene_as_started();
  CHECK(demo::read_over("waves.count = 16\nwaves.steepness = 0.9\nwaves.shorter = 0.95\n"
                        "waves.longest = 10000\n",
                        note)
            .empty());
  CHECK(sim::make_waves(held(note.waves)).size() == gfx::most_sea_waves);
  CHECK(demo::read_over("waves.count = 1\nwaves.steepness = 0\nwaves.shorter = 0.05\n"
                        "waves.longest = 0.1\n",
                        note)
            .empty());
  CHECK(sim::make_waves(held(note.waves)).size() == 1);
  // A count the scene has that no note could hold is left alone by a note
  // that does not name it, and by one whose count is refused.
  demo::Note none_asked = same_scene_as_started();
  sim::WaveSettings without = held(none_asked.waves);
  without.count = 0;
  none_asked.waves = without;
  CHECK(demo::read_over("waves.steepness = 0.2\n", none_asked).empty());
  CHECK(held(none_asked.waves).count == 0);
  CHECK(demo::read_over("waves.count = 17\n", none_asked).size() == 1);
  CHECK(held(none_asked.waves).count == 0);
  // A scene whose sea has no waves has no such settings.
  demo::Note calm;
  CHECK(demo::read_over("waves.count = 4\n", calm).size() == 1);
  CHECK_FALSE(calm.waves.has_value());
}

TEST_CASE("A setting a note does not name stays as the scene has it", "[demo][note]") {
  demo::Note note = same_scene_as_started();
  note.camera_position = {7.0F, 8.0F, 9.0F};
  note.sun.colour = {0.5F, 0.25F, 0.125F};
  const std::vector<std::string> problems =
      demo::read_over("scene = airship\ncycle.hours = 4.5\nlight.0.reach = 30\n", note);
  CHECK(problems.empty());
  CHECK(note.scene == "airship");
  CHECK(held(note.cycle).hours == 4.5F);
  CHECK(note.lights[0].reach == 30.0F);
  CHECK(note.camera_position == glm::vec3{7.0F, 8.0F, 9.0F});
  CHECK(note.sun.colour == glm::vec3{0.5F, 0.25F, 0.125F});
  CHECK(note.lights[1].reach == gfx::PointLight{}.reach);
}

TEST_CASE("A note switches smooth edges on and off", "[demo][note]") {
  demo::Note note;
  REQUIRE_FALSE(note.display.smoothing);
  CHECK(demo::read_over("display.smooth_edges = yes\nsmoothing.spread = 2.5\n", note).empty());
  CHECK(held(note.display.smoothing).spread == 2.5F);
  // What the note leaves out is as smooth edges are made.
  CHECK(held(note.display.smoothing).cycle == gfx::Smoothing{}.cycle);

  CHECK(demo::read_over("display.smooth_edges = no\n", note).empty());
  CHECK_FALSE(note.display.smoothing);
  // Written without them, a note has no lines for their settings.
  CHECK_FALSE(demo::to_text(note).contains("smoothing."));
}

TEST_CASE("What a note cannot apply is said, and the rest is applied", "[demo][note]") {
  // A scene with one light and no moon, and a note from one with more.
  demo::Note note;
  note.lights.resize(1);
  const std::vector<std::string> problems = demo::read_over("scene = airship\n"
                                                            "camera.position = 1 2\n"
                                                            "display.tone_map = filmic\n"
                                                            "display.cloud_detail = quarter\n"
                                                            "display.exposure_stops = 2\n"
                                                            "moon.phase = 0.5\n"
                                                            "light.1.reach = 3\n"
                                                            "sun.color = 1 1 1\n"
                                                            "not a line\n",
                                                            note);
  CHECK(note.display.exposure_stops == 2.0F);
  CHECK(note.camera_position == glm::vec3{0.0F});
  CHECK(note.display.tone_map == gfx::Display{}.tone_map);
  CHECK(note.display.cloud_detail == gfx::Display{}.cloud_detail);
  CHECK(problems.size() == 7);
  CHECK(has(problems, "line 9 is not 'name = value': not a line"));
  CHECK(has(problems, "'display.cloud_detail' is 'quarter', which is not a size the clouds are "
                      "drawn at"));
  CHECK(has(problems, "'camera.position' has 2 number(s) where 3 belong: 1 2"));
  CHECK(has(problems, "'display.tone_map' is 'filmic', which is not a tone-mapping curve"));
  CHECK(has(problems, "there is no setting called 'moon.phase' here"));
  CHECK(has(problems, "there is no setting called 'light.1.reach' here"));
  CHECK(has(problems, "there is no setting called 'sun.color' here"));
}

TEST_CASE("A number the game could not draw with is refused and said", "[demo][note]") {
  // Each on its own, over a scene that has everything. The setting stays as
  // it was, so the whole note does.
  const std::string before = demo::to_text(same_scene_as_started());
  for (const std::string_view line : {
           "time.seconds = 1e20",
           "time.seconds = nan",
           "time.seconds = -1",
           "camera.position = 0 inf 0",
           "camera.orientation = 0 0 0 0",
           "camera.vertical_fov = 0",
           "camera.vertical_fov = 3.2",
           "sun.surroundings.horizon = 1 -1 1",
           "air.ground_radius = 0",
           "air.ground_radius = 7000",
           "air.top_radius = 6000",
           "air.mie_scattering = -0.1",
           "air.mie_height = 0",
           "air.mie_asymmetry = 1",
           "air.ground_albedo = 1.5",
           "surfaces.bump_strength = -1",
           "cycle.moon_age = 1e38",
           // Lower than a sea may lie (gfx::Sea::lowest_level).
           "sea.level = -10.5",
       }) {
    CAPTURE(line);
    demo::Note note = same_scene_as_started();
    CHECK(demo::read_over(line, note).size() == 1);
    CHECK(demo::to_text(note) == before);
  }

  // What is said, and that both ends of the limits are allowed.
  demo::Note note;
  note.display.smoothing = gfx::Smoothing{.cycle = 16};
  CHECK(has(demo::read_over("smoothing.cycle = 5000\n", note),
            "'smoothing.cycle' cannot be 5000: it must be from 1 to 1024"));
  CHECK(has(demo::read_over("smoothing.cycle = 0\n", note),
            "'smoothing.cycle' cannot be 0: it must be from 1 to 1024"));
  CHECK(demo::read_over("smoothing.fresh_share = 0\n", note).size() == 1);
  CHECK(demo::read_over("smoothing.spread = -1\n", note).size() == 1);
  CHECK(held(note.display.smoothing).cycle == 16);
  CHECK(demo::read_over("smoothing.cycle = 1024\n", note).empty());
  CHECK(held(note.display.smoothing).cycle == gfx::longest_jitter_cycle);
  CHECK(has(demo::read_over("sun.towards = 0 0 0\n", note),
            "'sun.towards' has no length, so it is not a direction"));
  CHECK(note.sun.towards == gfx::Sun{}.towards);
}

TEST_CASE("The limits of a note's numbers are ones the renderer accepts", "[demo][note]") {
  // The least of each that has limits. The renderer's own checks throw.
  demo::Note note = same_scene_as_started();
  note.display.smoothing.emplace();
  CHECK(demo::read_over("air.ground_radius = 1\n"
                        "air.rayleigh_scattering = 0 0 0\n"
                        "air.mie_scattering = 0\n"
                        "air.mie_absorption = 0\n"
                        "air.ozone_absorption = 0 0 0\n"
                        "air.rayleigh_height = 0.01\n"
                        "air.mie_height = 0.01\n"
                        "air.ozone_half_width = 0.01\n"
                        "air.mie_asymmetry = -0.999\n"
                        "air.ground_albedo = 0\n"
                        "smoothing.fresh_share = 0.001\n"
                        "smoothing.spread = 0\n",
                        note)
            .empty());
  CHECK_NOTHROW(gfx::transmittance_to_top(held(note.sun.air), 0.0F, 1.0F));
  CHECK_NOTHROW(gfx::check_mix(held(note.display.smoothing).fresh_share,
                               held(note.display.smoothing).spread));
}

TEST_CASE("A direction typed in by hand need not be one unit long", "[demo][note]") {
  demo::Note note;
  CHECK(demo::read_over("camera.orientation = 2 0 0 0\nsun.towards = 0 3 0\n", note).empty());
  CHECK(note.camera_orientation == glm::quat{1.0F, 0.0F, 0.0F, 0.0F});
  CHECK(note.sun.towards == glm::vec3{0.0F, 3.0F, 0.0F});
}

TEST_CASE("Settings that are no longer there are passed over without a word", "[demo][note]") {
  // Every note saved before the hand-set light from the surroundings was
  // removed names these four. Such a note still loads, says nothing of them,
  // and what it says of other things is listened to.
  demo::Note note = same_scene_as_started();
  const demo::Note before = note;
  const std::vector<std::string> problems =
      demo::read_over("cycle.day_surroundings = 0.06 0.075 0.11\n"
                      "cycle.twilight_surroundings = 0.012 0.012 0.022\n"
                      "cycle.night_surroundings = 0.0012 0.0016 0.0028\n"
                      "sun.surroundings_tint = 0.06 0.075 0.11\n"
                      "cycle.moon_age = 3\n",
                      note);
  CHECK(problems.empty());
  CHECK(held(note.cycle).moon_age == 3.0F);
  // A name near one of them is still a name there is no setting for.
  demo::Note other = before;
  const std::vector<std::string> said = demo::read_over("sun.surroundings_tin = 1 1 1\n", other);
  REQUIRE(said.size() == 1);
  CHECK(said.front() == "there is no setting called 'sun.surroundings_tin' here");
}

TEST_CASE("A setting the time of day decides otherwise is said", "[demo][note]") {
  demo::Note note = same_scene_as_started();
  const std::vector<std::string> problems = demo::read_over("cycle.hours = 12\n"
                                                            "sun.towards = 1 0 0\n"
                                                            "moon.towards = 1 0 0\n"
                                                            "display.exposure_stops = -3\n",
                                                            note);
  CHECK(problems.size() == 3);
  CHECK(has(problems, "'sun.towards' is decided by the time of day here, not by the note"));
  CHECK(has(problems, "'moon.towards' is decided by the time of day here, not by the note"));
  CHECK(has(problems,
            "'display.exposure_stops' is decided by the time of day here, not by the note"));

  // Only what the note names is told of, and only where there is a day.
  CHECK(demo::read_over("cycle.hours = 3\n", note).empty());
  note.cycle.reset();
  CHECK(demo::read_over("sun.towards = 1 0 0\n", note).empty());
}

TEST_CASE("A text with no scene in it names none", "[demo][note]") {
  CHECK_FALSE(demo::scene_named_in(""));
  CHECK_FALSE(demo::scene_named_in("title = No scene\n"));
  CHECK_FALSE(demo::scene_named_in("scene =\n"));
  CHECK(demo::scene_named_in("# A note.\nscene = day-and-night\n") == "day-and-night");
}

TEST_CASE("A note's file is named for when it was saved and its title", "[demo][note]") {
  using namespace std::chrono;
  const system_clock::time_point saved = sys_days{2026y / December / 22} + 14h + 5min + 3s + 250ms;
  demo::Note note;
  CHECK(demo::file_name(note, saved) == "2026-12-22-140503-untitled.note");
  note.title = "  The shadow, under the GONDOLA?! (2nd try) ";
  CHECK(demo::file_name(note, saved) ==
        "2026-12-22-140503-the-shadow-under-the-gondola-2nd-try.note");
  // Nothing that could leave the folder or upset a file system.
  note.title = "../../etc/passwd: a \"test\" <of> names|*";
  CHECK(demo::file_name(note, saved) == "2026-12-22-140503-etc-passwd-a-test-of-names.note");
  // A long title is cut short, and not in the middle of a dash.
  note.title = std::string(47, 'a') + " b c d";
  CHECK(demo::file_name(note, saved) == "2026-12-22-140503-" + std::string(47, 'a') + ".note");
  // Letters outside the English alphabet are left out, not mangled.
  note.title = "Caf\xC3\xA9 au lait";
  CHECK(demo::file_name(note, saved) == "2026-12-22-140503-caf-au-lait.note");
}

TEST_CASE("A note is saved as a file that reads back, and never over another", "[demo][note]") {
  using namespace std::chrono;
  const system_clock::time_point saved = sys_days{2026y / December / 22} + 9h;
  // A folder of this test's own, inside one that is not there yet.
  const std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                       std::format("airship-note-test-{}", std::random_device{}()) /
                                       "notes";
  const demo::Note note = full_note();
  const std::vector<std::string> remarks{"Saved by a test."};

  const auto first = demo::save(note, remarks, folder, saved);
  REQUIRE(first.has_value());
  CHECK(first->parent_path() == folder);
  CHECK(first->filename() == "2026-12-22-090000-the-shadow-under-the-gondola.note");
  {
    // In a block of its own, so that the file is closed again before the
    // folder is removed below: Windows will not remove a file that is open.
    std::ifstream file{*first, std::ios::binary};
    const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    CHECK(text == demo::to_text(note, remarks));
  }

  // The same title in the same second: a file of its own each time.
  const auto second = demo::save(note, remarks, folder, saved);
  const auto third = demo::save(note, remarks, folder, saved);
  REQUIRE(second.has_value());
  REQUIRE(third.has_value());
  CHECK(second->filename() == "2026-12-22-090000-the-shadow-under-the-gondola-2.note");
  CHECK(third->filename() == "2026-12-22-090000-the-shadow-under-the-gondola-3.note");

  // Where a folder cannot be made, that is said and nothing is thrown: here
  // the folder asked for is inside a file.
  const auto nowhere = demo::save(note, remarks, *first / "inside-a-file", saved);
  REQUIRE_FALSE(nowhere.has_value());
  CHECK(nowhere.error().contains("could not be made"));

  std::filesystem::remove_all(folder.parent_path());
}

namespace {

// Three frames of full_note's view in motion: the camera and the clock move
// on in each, and smooth edges go off in the second and come back, changed,
// in the third.
std::vector<demo::Note> three_frames() {
  std::vector<demo::Note> frames(3, full_note());
  for (demo::Note &frame : frames) {
    frame.title.clear();
    frame.description.clear();
  }
  frames[1].camera_position.x += 0.5F;
  frames[1].seconds += 0.016F;
  frames[1].display.smoothing.reset();
  frames[2].camera_position = frames[1].camera_position + glm::vec3{0.5F, 0.0F, 0.0F};
  frames[2].seconds = frames[1].seconds + 0.016F;
  frames[2].display.smoothing = gfx::Smoothing{.cycle = 8, .fresh_share = 0.2F, .spread = 1.0F};
  return frames;
}

demo::Recording recording_of(std::span<const demo::Note> frames) {
  demo::Recording recording;
  for (const demo::Note &frame : frames) {
    REQUIRE(recording.add(frame));
  }
  return recording;
}

} // namespace

TEST_CASE("A recording is its first frame whole, then what each frame changes",
          "[demo][note][recording]") {
  const std::vector<demo::Note> frames = three_frames();
  const demo::Recording recording = recording_of(frames);
  CHECK(recording.frames() == 3);
  const std::vector<std::string> remarks{"Recorded by a test."};
  const std::string text = recording.to_text("Crawl", "The edge moves in steps.", remarks);

  // The first frame is a note like any other, under the recording's words.
  demo::Note first = frames[0];
  first.title = "Crawl";
  first.description = "The edge moves in steps.";
  CHECK(text.starts_with(demo::to_text(first, remarks)));

  // The second frame: the camera, the clock and smooth edges going off, and
  // none of the eighty-odd settings that stayed as they were.
  const std::size_t second = text.find("--- frame 2\n");
  const std::size_t third = text.find("--- frame 3\n");
  REQUIRE(second != std::string::npos);
  REQUIRE(third != std::string::npos);
  const std::string_view changed = std::string_view{text}.substr(second, third - second);
  CHECK(std::ranges::count(changed, '\n') == 4);
  CHECK(changed.contains("\ncamera.position = 2 20.25 -3.125\n"));
  CHECK(changed.contains("\ntime.seconds = "));
  CHECK(changed.contains("\ndisplay.smooth_edges = no\n"));
  // The third: smooth edges back on, and with them their own settings again.
  CHECK(text.substr(third).contains("\nsmoothing.spread = 1\n"));
}

TEST_CASE("A recording read back is every frame that was recorded", "[demo][note][recording]") {
  std::vector<demo::Note> frames = three_frames();
  const std::string text = recording_of(frames).to_text("Crawl", "The edge moves in steps.");

  const demo::Frames read = demo::read_frames(text, same_scene_as_started());
  CHECK(read.problems.empty());
  REQUIRE(read.frames.size() == 3);
  for (std::size_t i = 0; i < frames.size(); ++i) {
    CAPTURE(i);
    // Every frame read carries the recording's words.
    frames[i].title = "Crawl";
    frames[i].description = "The edge moves in steps.";
    CHECK(demo::to_text(read.frames[i]) == demo::to_text(frames[i]));
  }
  CHECK_FALSE(read.frames[1].display.smoothing.has_value());
  CHECK(held(read.frames[2].display.smoothing).cycle == 8);
}

TEST_CASE("A recording of a day going by has nothing amiss in any frame",
          "[demo][note][recording]") {
  // Each frame as the game leaves it: the time of day has moved on, and what
  // it decides has followed. Read back, none of that is told of as a setting
  // the time of day decides otherwise.
  std::vector<demo::Note> frames(4, full_note());
  for (std::size_t i = 0; i < frames.size(); ++i) {
    demo::Note &frame = frames[i];
    gfx::DayCycle cycle = held(frame.cycle);
    cycle.hours += 0.25F * static_cast<float>(i);
    const gfx::DayLook look = gfx::day_look(cycle);
    frame.cycle = cycle;
    frame.sun.towards = look.towards_sun;
    gfx::Moon moon = held(frame.sun.moon);
    moon.towards = look.towards_moon;
    frame.sun.moon = moon;
    frame.display.exposure_stops = look.exposure_stops;
  }
  const std::string text = recording_of(frames).to_text("Dusk", {});
  CHECK(demo::read_frames(text, same_scene_as_started()).problems.empty());

  // A later frame's numbers have the same limits as a note's.
  const demo::Frames read =
      demo::read_frames(text + "--- frame 5\ncamera.vertical_fov = 0\n", same_scene_as_started());
  REQUIRE(read.frames.size() == 5);
  REQUIRE(read.problems.size() == 1);
  CHECK(read.problems[0].starts_with("frame 5: 'camera.vertical_fov' cannot be 0"));
  CHECK(read.frames[4].camera_vertical_fov == full_note().camera_vertical_fov);
}

TEST_CASE("What reads a note reads a recording's first frame", "[demo][note][recording]") {
  std::vector<demo::Note> frames = three_frames();
  // The scene is named in the later frames too, to see that only the first
  // is asked: the text is not one a game would write.
  frames[1].scene = "another";
  const std::string text = recording_of(frames).to_text("Crawl", {});
  REQUIRE(text.contains("\nscene = another\n"));

  CHECK(demo::scene_named_in(text) == "airship");
  demo::Note read = same_scene_as_started();
  CHECK(demo::read_over(text, read).empty());
  frames[0].title = "Crawl";
  CHECK(demo::to_text(read) == demo::to_text(frames[0]));

  // And a note is a recording of one frame.
  const demo::Frames one = demo::read_frames(demo::to_text(full_note()), same_scene_as_started());
  CHECK(one.problems.empty());
  REQUIRE(one.frames.size() == 1);
  CHECK(demo::to_text(one.frames[0]) == demo::to_text(full_note()));
}

TEST_CASE("What a later frame cannot apply is said with the frame's number",
          "[demo][note][recording]") {
  const std::string text =
      demo::to_text(full_note()) + "--- frame 2\ntime.seconds = soon\n--- frame 3\nno.such = 1\n";
  const demo::Frames read = demo::read_frames(text, same_scene_as_started());
  REQUIRE(read.frames.size() == 3);
  REQUIRE(read.problems.size() == 2);
  CHECK(read.problems[0].starts_with("frame 2: "));
  CHECK(read.problems[1] == "frame 3: there is no setting called 'no.such' here");
  // A frame that could not be read is the frame before it.
  CHECK(read.frames[1].seconds == full_note().seconds);
}

TEST_CASE("A recording holds so many frames and no more", "[demo][note][recording]") {
  demo::Recording recording;
  CHECK(recording.frames() == 0);
  CHECK_THROWS_AS(recording.to_text("Nothing", {}), std::logic_error);

  demo::Note frame = full_note();
  for (std::size_t i = 0; i < demo::Recording::most_frames; ++i) {
    frame.seconds += 0.016F;
    REQUIRE(recording.add(frame));
  }
  CHECK(recording.full());
  CHECK_FALSE(recording.add(frame));
  CHECK(recording.frames() == demo::Recording::most_frames);
  // And all of them come back.
  const demo::Frames read =
      demo::read_frames(recording.to_text("Long", {}), same_scene_as_started());
  CHECK(read.problems.empty());
  CHECK(read.frames.size() == demo::Recording::most_frames);
  CHECK(read.frames.back().seconds == frame.seconds);

  recording.clear();
  CHECK(recording.frames() == 0);
  CHECK_FALSE(recording.full());
}

TEST_CASE("A recording is saved as a note is", "[demo][note][recording]") {
  using namespace std::chrono;
  const system_clock::time_point saved = sys_days{2026y / December / 22} + 9h;
  const std::filesystem::path folder = std::filesystem::temp_directory_path() /
                                       std::format("airship-note-test-{}", std::random_device{}());
  const std::vector<demo::Note> frames = three_frames();
  const demo::Recording recording = recording_of(frames);
  const std::vector<std::string> remarks{"Recorded by a test."};

  const auto file = demo::save(recording, "Crawl", "Steps.", remarks, folder, saved);
  REQUIRE(file.has_value());
  CHECK(file->filename() == "2026-12-22-090000-crawl.note");
  {
    // Closed again before the folder is removed, as for a note's file.
    std::ifstream in{*file, std::ios::binary};
    const std::string text{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
    CHECK(text == recording.to_text("Crawl", "Steps.", remarks));
  }

  const auto nothing = demo::save(demo::Recording{}, "Empty", {}, {}, folder, saved);
  REQUIRE_FALSE(nothing.has_value());
  CHECK(nothing.error().contains("no frames"));

  std::filesystem::remove_all(folder);
}
