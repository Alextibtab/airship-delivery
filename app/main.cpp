import std;
import glm;
import airship.assets;
import airship.core;
import airship.demo;
import airship.gfx;
import airship.platform;
import airship.scene;
import airship.sim;
import airship.ui;

namespace {

using namespace airship;

struct Options {
  bool headless = false;
  // Stop after this many frames. Unset means run until the user quits.
  std::optional<std::uint64_t> max_frames;
  // Which of the test scenes to start in.
  const demo::Entry *scene = &demo::starting_scene();
  // Move on to the next scene every so many frames, round and round. For
  // checking that every scene can be shown and replaced, with nobody there to
  // pick them from the menu.
  std::optional<std::uint64_t> next_scene_every;
  // Change the window's size every so many frames, to and fro between the
  // size it opened with and a smaller one. For checking, with nobody there to
  // drag the window's edge, that the renderer copes with its images being
  // replaced while it draws.
  std::optional<std::uint64_t> resize_every;
  // Make the frame with this number fail once, as if the debug panel had
  // thrown while it was being drawn, report it and go on. If that frame is
  // not drawn at all (the window had no image to give), the next one that is
  // fails instead. For checking that the renderer draws on after a frame
  // fails, with nobody there to make one.
  std::optional<std::uint64_t> fail_frame;
  // Print the scenes' names, one to a line, and do nothing else.
  bool list_scenes = false;
  // Start every scene with smooth edges switched on, as the debug panel's
  // tick box does. They are, unless --no-smooth-edges says otherwise: that
  // is for checking the plain way of drawing with nobody there to untick it.
  // (--smooth-edges is still taken, and says what is so anyway.)
  bool smooth_edges = true;
  // Move the camera by itself: sideways and turning, one way for two seconds
  // of frames and back for the next two, as if someone held a key and moved
  // the mouse. For checking how a moving view is drawn with nobody there to
  // move it. The same every run, whatever the frame rate.
  bool camera_drifts = false;
  // Start with the scene's airship being flown, full ahead: for a picture of
  // it under way with nobody there to press F and W.
  bool fly_airship = false;
  // Let a crate go from the scene's airship every two seconds of frames,
  // the first after one: for a picture of one falling with nobody there to
  // press G.
  bool drop_crates = false;
  // Start with the camera that follows the airship high over it, looking
  // down past it at the sea: for a picture of what falls from it.
  bool look_down = false;
  // Start as a note of a view says (demo::Note): its scene, with the camera
  // and every setting as they were when it was saved.
  std::optional<std::filesystem::path> note;
  // Whether --scene was given. A note names its own scene, so the two cannot
  // both be asked for.
  bool scene_chosen = false;
  // Time stands still: the scene's clock stays where it starts (nought, or
  // where a note has it) and the time of day does not move on. For taking a
  // picture of a moment that was noted, however long after starting it is
  // taken. The camera can still be moved.
  bool still = false;
  // Write every frame that is drawn into this folder as a PNG, numbered in
  // order, without the debug panel over it: for looking at a run of frames
  // one by one. Each frame then waits for the GPU and for its file, so the
  // game runs slowly; what is drawn in each frame is not changed by that
  // where time stands still or a recording is being played.
  std::optional<std::filesystem::path> save_frames;
};

// What the player is doing to steer the debug camera, gathered from events as
// they arrive and handed to the camera once per frame.
struct FlyControls {
  bool forward = false;
  bool back = false;
  bool left = false;
  bool right = false;
  // Two keys go up. Each has its own switch, so that letting go of one while
  // the other is still held does not stop the camera.
  bool up_e = false;
  bool up_space = false;
  bool down = false;
  bool fast = false;
  // True while the right mouse button is held: the mouse then turns the camera.
  bool looking = false;
  float mouse_x = 0.0F;
  float mouse_y = 0.0F;

  // The switch a key controls, or nothing if it is not one of the camera's keys.
  bool *held(platform::Key key) {
    switch (key) {
    case platform::Key::W:
      return &forward;
    case platform::Key::S:
      return &back;
    case platform::Key::A:
      return &left;
    case platform::Key::D:
      return &right;
    case platform::Key::E:
      return &up_e;
    case platform::Key::Space:
      return &up_space;
    case platform::Key::Q:
      return &down;
    case platform::Key::LeftShift:
      return &fast;
    default:
      return nullptr;
    }
  }

  // This frame's input. The mouse movement is handed over once and then
  // forgotten; held keys stay held.
  scene::FlyInput take() {
    const auto axis = [](bool positive, bool negative) {
      return (positive ? 1.0F : 0.0F) - (negative ? 1.0F : 0.0F);
    };
    return {
        .forward = axis(forward, back),
        .right = axis(right, left),
        .up = axis(up_e || up_space, down),
        .mouse_x = std::exchange(mouse_x, 0.0F),
        .mouse_y = std::exchange(mouse_y, 0.0F),
        .fast = fast,
    };
  }
};

// What a frame may take, in milliseconds: 60 frames a second. A placeholder
// until the GPU the budget is set for is chosen (docs/PLAN.md, section 9,
// decision 14). The debug panel draws it across its graphs of frame times.
constexpr double frame_budget_milliseconds = 1000.0 / 60.0;

constexpr std::string_view usage =
    "usage: airship-delivery [--headless] [--frames <count>] [--scene <name>]"
    " [--next-scene-every <frames>] [--resize-every <frames>] [--no-smooth-edges] [--camera-drifts]"
    " [--fly-airship] [--drop-crates] [--look-down]"
    " [--fail-frame <frame>] [--note <file>] [--still] [--save-frames <folder>]"
    " [--list-scenes]";

// The whole of a text file. Throws if it cannot be read.
std::string read_text(const std::filesystem::path &path) {
  std::ifstream file{path, std::ios::binary};
  if (!file) {
    throw std::runtime_error{std::format("could not open {}", path.string())};
  }
  return std::string{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
}

// Returns the parsed options, or a message describing what was wrong.
std::expected<Options, std::string> parse_options(std::span<const char *const> arguments) {
  Options options;
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const std::string_view argument = arguments[i];
    if (argument == "--headless") {
      options.headless = true;
    } else if (argument == "--smooth-edges") {
      // Taken and left alone: smooth edges are on unless --no-smooth-edges
      // says otherwise, wherever the two are in the line.
    } else if (argument == "--no-smooth-edges") {
      options.smooth_edges = false;
    } else if (argument == "--camera-drifts") {
      options.camera_drifts = true;
    } else if (argument == "--fly-airship") {
      options.fly_airship = true;
    } else if (argument == "--drop-crates") {
      options.drop_crates = true;
    } else if (argument == "--look-down") {
      options.look_down = true;
    } else if (argument == "--still") {
      options.still = true;
    } else if (argument == "--note") {
      if (++i == arguments.size()) {
        return std::unexpected("--note needs a file");
      }
      options.note = std::filesystem::path{arguments[i]};
    } else if (argument == "--save-frames") {
      if (++i == arguments.size()) {
        return std::unexpected("--save-frames needs a folder");
      }
      options.save_frames = std::filesystem::path{arguments[i]};
    } else if (argument == "--list-scenes") {
      options.list_scenes = true;
    } else if (argument == "--frames" || argument == "--next-scene-every" ||
               argument == "--resize-every" || argument == "--fail-frame") {
      if (++i == arguments.size()) {
        return std::unexpected(std::format("{} needs a count", argument));
      }
      const std::string_view text = arguments[i];
      std::uint64_t count = 0;
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
      if (error != std::errc{} || end != text.data() + text.size()) {
        return std::unexpected(std::format("'{}' is not a frame count", text));
      }
      if (argument == "--frames") {
        options.max_frames = count;
      } else if (argument == "--fail-frame") {
        options.fail_frame = count;
      } else if (count == 0) {
        return std::unexpected(std::format("{} needs a count above zero", argument));
      } else if (argument == "--next-scene-every") {
        options.next_scene_every = count;
      } else {
        options.resize_every = count;
      }
    } else if (argument == "--scene") {
      if (++i == arguments.size()) {
        return std::unexpected("--scene needs a name");
      }
      options.scene_chosen = true;
      options.scene = demo::find_scene(arguments[i]);
      if (options.scene == nullptr) {
        std::string names;
        for (const demo::Entry &entry : demo::scenes()) {
          names += std::format("{}{}", names.empty() ? "" : ", ", entry.name);
        }
        return std::unexpected(
            std::format("there is no scene called '{}'; the scenes are: {}", arguments[i], names));
      }
    } else {
      return std::unexpected(std::format("unknown option '{}'", argument));
    }
  }
  if (options.note && options.scene_chosen) {
    return std::unexpected("a note names its own scene, so --note and --scene do not go together");
  }
  return options;
}

int run(const Options &options) {
  platform::Context context{{.headless = options.headless}};
  platform::Window window{context, {.title = "Airship Delivery"}};

  // Without a display there is nothing to draw to, so a headless run has no
  // renderer or debug UI. The order matters: each depends on the one before it,
  // and they are destroyed in reverse.
  std::optional<gfx::Device> device;
  std::optional<gfx::Renderer> renderer;
  std::optional<ui::Overlay> overlay;
  // What the renderer draws. It is made from the renderer's surroundings and
  // must be destroyed first: declared after the renderer, so that happens if
  // an exception ends this function, and reset before it at the end.
  std::optional<gfx::Scene> scene;

  // Shaders and assets sit in folders next to the executable, in a build and
  // in a package alike. The scene is built in memory even when there is no
  // display to draw it on, so that a headless run reads the same files and
  // goes through the same code.
  const std::filesystem::path home = platform::executable_directory();
  const demo::Resources resources = demo::load_resources(home / "assets");
  const std::span<const demo::Entry> entries = demo::scenes();
  // The scene to start in. A note says which itself, and is read in two
  // steps: its scene here, and everything else further down, over that
  // scene's own settings once they are in place.
  const demo::Entry *first = options.scene;
  std::optional<std::string> note_text;
  if (options.note) {
    note_text = read_text(*options.note);
    const std::optional<std::string> name = demo::scene_named_in(*note_text);
    first = name ? demo::find_scene(*name) : nullptr;
    if (first == nullptr) {
      throw std::runtime_error{
          std::format("the note {} does not name a scene this game has (its 'scene' line)",
                      options.note->string())};
    }
  }
  // The scene being shown: its place in the list, and what it was built into.
  auto shown = static_cast<std::size_t>(first - entries.data());
  demo::Setup setup = first->build(resources);
  if (!options.headless) {
    device.emplace(gfx::DeviceOptions{
        .surface = gfx::SurfaceSource{
            .instance_extensions = window.vulkan_instance_extensions(),
            .create = [&window](void *instance) { return window.create_vulkan_surface(instance); },
        }});
    renderer.emplace(*device, window.size_in_pixels(), home / "shaders");
    // Making the scene copies its pixels to the GPU.
    scene.emplace(*device, setup.content, renderer->surroundings());
    overlay.emplace(context, window, *device, home / "assets");
    const gfx::DeviceInfo &gpu = device->info();
    std::println("GPU: {} (Vulkan {}), validation layers {}, present fences {}, ray queries {}.",
                 gpu.name, gpu.api_version, gpu.validation_enabled ? "on" : "off",
                 gpu.present_fences ? "on" : "off", gpu.traces_rays ? "on" : "off");
  }
  // Said at the start and at every change, so that a log shows which scenes a
  // run went through.
  std::println("Scene: {}.", entries[shown].name);
  // How many frames of the scene being shown have been drawn. Said when the
  // scene is replaced and at the end, so that the log shows that each scene
  // was drawn and not only built. tools/render-smoke.sh reads these lines too.
  std::uint64_t drawn_frames = 0;
  const auto say_drawn = [&] {
    std::println("Drew {} {} times.", entries[shown].name, drawn_frames);
    // Written out at once. Output that goes to a file is otherwise kept back
    // until there is a lot of it, and the smoke test reads the log while the
    // game runs. A null pointer means every open output.
    std::fflush(nullptr);
  };
  // For a scene in which things move: when it was shown, and where each of
  // its items is now.
  auto scene_shown = std::chrono::steady_clock::now();
  // A recording being played (--note): its frames, each a whole note, and
  // which of them the next frame drawn is. Empty when none is being played.
  // While one is, the scene's clock and the time of day are the frames' and
  // do not move by themselves, as with --still.
  std::vector<demo::Note> playing;
  std::size_t playing_at = 0;
  // Where the scene's clock stands when time stands still (--still).
  float held_seconds = 0.0F;
  // What the scene's clock said for the frame last drawn, which is what a
  // note of that frame records.
  float drawn_seconds = 0.0F;
  // How long the scene has been shown, in seconds. A note can put this
  // forward: the scene then counts as shown that much earlier. In doubles,
  // for the sea's waves: a float's seconds are a sixtieth of a second apart
  // after a day and a half, and the waves would move in steps.
  const auto scene_time = [&] {
    return options.still || !playing.empty()
               ? static_cast<double>(held_seconds)
               : std::chrono::duration<double>{std::chrono::steady_clock::now() - scene_shown}
                     .count();
  };
  std::vector<glm::mat4> placements;
  // The boxes in the scene's sea, if it has any: the one thing so far that
  // the simulation moves, a step at a time (demo::Afloat).
  demo::Afloat afloat;
  // And the crates let go from its airship, if it has any (demo::Dropped).
  demo::Dropped dropped;
  std::size_t crates_dropped = 0;
  const auto placements_as_built = [&] {
    afloat = demo::Afloat{setup.floats};
    dropped = demo::Dropped{setup.crates};
    crates_dropped = 0;
    scene_shown = std::chrono::steady_clock::now();
    held_seconds = 0.0F;
    drawn_seconds = 0.0F;
    placements.clear();
    for (const gfx::SceneSource::Item &item : setup.content.items) {
      placements.push_back(item.placement);
    }
  };
  placements_as_built();
  gfx::Colour sky = setup.sky;
  // The scene says where the sun starts. The debug panel can move it.
  gfx::Sun sun = setup.sun;
  // And its lights, which the panel can change too.
  std::vector<gfx::PointLight> lights = setup.lights;
  // And its day and night, if it has one.
  std::optional<gfx::DayCycle> cycle = setup.cycle;
  // And the dials its sea's waves are made from, if its sea has waves. The
  // trains themselves are made from them when a frame first needs them, and
  // again whenever the dials have changed since.
  std::optional<sim::WaveSettings> waves = setup.waves;
  std::optional<sim::WaveSettings> trains_made_from;
  std::vector<sim::Wave> trains;
  // And how the picture is brought to the screen, which the panel can change
  // too.
  gfx::Display display = setup.display;
  if (options.smooth_edges) {
    display.smoothing = gfx::Smoothing{};
  }
  // What every picture of bumps is applied by: as each was made, until the
  // panel's slider says otherwise.
  float bump_strength = 1.0F;
  // How the sun's maps are to be looked at, from the panel.
  ui::ShadowViews shadow_views;
  // The panel's form for a note of what is on screen.
  ui::NoteForm note_form;
  // Whether a note is waiting to be saved. It is saved with a picture of the
  // frame, so it waits for the next frame to be drawn and kept.
  bool note_wanted = false;
  // A recording being made from the panel: a note of every frame while
  // `recording_on`, and how long it has run, by the real clock.
  demo::Recording recording;
  bool recording_on = false;
  float recorded_seconds = 0.0F;
  // For --save-frames: how many have been handed over to be written, which
  // numbers their files, and how many are in their files. The second is
  // counted by the threads that write them, so it is atomic; and it is made
  // before their futures, further down, so that it outlives the threads.
  std::uint64_t frames_kept = 0;
  std::atomic<std::uint64_t> frames_written = 0;
  if (options.save_frames) {
    std::filesystem::create_directories(*options.save_frames);
  }
  // Pictures on their way into files. Packing a frame as a PNG takes a good
  // part of a second, far longer than a frame, so it is not done here in the
  // loop: each picture is handed to a thread of its own (std::async starts
  // one and gives back a "future", which is how its end is waited for).
  // `written`, if there is one, is counted up once the picture is in its file.
  std::deque<std::future<void>> pictures_being_written;
  const auto write_picture = [&](std::filesystem::path file, gfx::Pixels picture,
                                 std::atomic<std::uint64_t> *written) {
    // Said and passed over: a picture that could not be written is no reason
    // to end the game, and nothing waits to be told.
    const auto say_failed = [](const std::exception &error) {
      std::println(std::cerr, "A picture could not be saved: {}", error.what());
    };
    // No more than a few at once: each holds a whole frame in memory. When
    // that many are under way, the oldest is waited for, which is also what
    // paces --save-frames.
    constexpr std::size_t most_at_once = 8;
    while (pictures_being_written.size() >= most_at_once) {
      pictures_being_written.front().get();
      pictures_being_written.pop_front();
    }
    try {
      pictures_being_written.push_back(
          std::async(std::launch::async,
                     [file = std::move(file), picture = std::move(picture), written, say_failed] {
                       try {
                         assets::save_png(file, picture.size, picture.rgba);
                         if (written != nullptr) {
                           ++*written;
                         }
                       } catch (const std::exception &error) {
                         say_failed(error);
                       }
                     }));
    } catch (const std::exception &error) {
      // The system would not start another thread, say.
      say_failed(error);
    }
  };

  // The scene also says where it is first seen from.
  scene::Camera camera;
  camera.position = setup.camera_position;
  camera.look_at(setup.camera_target);
  camera.vertical_fov = setup.camera_view;
  core::Extent window_size = window.size_in_pixels();
  // For --resize-every: the size to come back to, and which of the two sizes
  // the window was last asked for. In the window system's units, which is
  // what a size is asked for in, and not in pixels like window_size.
  const core::Extent opening_size = window.size();
  bool shrunk = false;
  // For looking around while developing: hold the right mouse button to turn,
  // and move with W, A, S, D, with Q and E for down and up.
  scene::FlyCamera fly{camera};
  // What the panel's Camera page changes. The flying numbers begin as the
  // free camera's own and are kept here, not in `fly`, which is made again
  // with each scene and each note: a speed that was set stays set.
  ui::CameraDials camera_dials{.vertical_fov = camera.vertical_fov,
                               .speed = fly.speed,
                               .fast_multiplier = fly.fast_multiplier,
                               .sensitivity = fly.sensitivity};
  FlyControls controls;
  // The scene's airship, if it has one to fly (demo::Flown, sim::fly): where
  // it is now, where its throttle was left, and whether the keys are flying
  // it or moving the free camera. While it is flown the camera follows it.
  std::optional<demo::Flown> flown = setup.flown;
  sim::Flight flight = flown ? flown->start : sim::Flight{};
  float throttle = 0.0F;
  bool flying_airship = false;
  // F was pressed, or the panel's tick clicked, since the last frame.
  bool airship_key_pressed = false;
  // The same for G and the panel's "Drop a crate".
  bool crate_key_pressed = false;
  scene::ChaseCamera chase;
  // Its own fresh start, with a scene or a note.
  const auto airship_as_built = [&] {
    flown = setup.flown;
    flight = flown ? flown->start : sim::Flight{};
    throttle = 0.0F;
    flying_airship = false;
    chase = scene::ChaseCamera{};
    if (options.look_down) {
      chase.above = 1.2F;
    }
    if (options.fly_airship && flown) {
      throttle = 1.0F;
      flying_airship = true;
    }
  };
  airship_as_built();
  const auto stop_looking = [&] {
    if (controls.looking) {
      controls.looking = false;
      static_cast<void>(window.set_mouse_captured(false));
    }
  };

  // A note of what is on screen now: the scene, the camera, and every setting
  // above as it stands.
  const auto noted = [&] {
    return demo::Note{
        .title = {},
        .description = {},
        .scene = std::string{entries[shown].name},
        .camera_position = camera.position,
        .camera_orientation = camera.orientation,
        .camera_vertical_fov = camera.vertical_fov,
        .seconds = drawn_seconds,
        .sun = sun,
        .lights = lights,
        .cycle = cycle,
        .waves = waves,
        .display = display,
        .bump_strength = bump_strength,
        .colour_stretches = shadow_views.colour_stretches,
        .shadows_by_rays = shadow_views.by_rays,
    };
  };
  // Puts the camera, the clock and every setting where a note has them. The
  // note must be of the scene being shown.
  const auto take_up = [&](const demo::Note &note) {
    camera.position = note.camera_position;
    camera.orientation = note.camera_orientation;
    camera.vertical_fov = note.camera_vertical_fov;
    // The controller keeps the camera's direction as two angles of its own.
    fly = scene::FlyCamera{camera};
    // A note says where the camera is, which a camera following the airship
    // would not keep to. It does not say where the airship is, so the
    // airship is left where it is with its engines stopped.
    flying_airship = false;
    throttle = 0.0F;
    held_seconds = note.seconds;
    drawn_seconds = note.seconds;
    scene_shown = std::chrono::steady_clock::now() -
                  std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                      std::chrono::duration<float>{note.seconds});
    sun = note.sun;
    lights = note.lights;
    cycle = note.cycle;
    waves = note.waves;
    display = note.display;
    bump_strength = note.bump_strength;
    shadow_views.colour_stretches = note.colour_stretches;
    shadow_views.by_rays = note.shadows_by_rays;
  };
  if (note_text) {
    // Read over what the scene starts with, so that a setting the note does
    // not name is as the scene has it.
    demo::Frames read = demo::read_frames(*note_text, noted());
    const demo::Note &note = read.frames.front();
    take_up(note);
    std::println("Note: {}{}", note.title.empty() ? "(no title)" : note.title,
                 read.problems.empty() ? "." : ", but not all of it could be applied:");
    // A recording can have the same thing wrong in every frame.
    constexpr std::size_t most_said = 12;
    for (const std::string &problem : read.problems | std::views::take(most_said)) {
      std::println("  {}", problem);
    }
    if (read.problems.size() > most_said) {
      std::println("  and {} more.", read.problems.size() - most_said);
    }
    if (read.frames.size() > 1) {
      // With --still, a recording is the note of its first frame.
      std::println("A recording of {} frames{}.", read.frames.size(),
                   options.still ? ", held at the first" : ", played round and round");
      if (!options.still) {
        playing = std::move(read.frames);
      }
    }
  }

  // Saves a note of what is on screen, with the words typed into the panel's
  // form, and tells the form how it went. A note that cannot be saved is
  // said so on the page and the game goes on. `picture` is the frame the
  // note is of, if it could be kept: it is saved beside the note, as a PNG
  // with the same name.
  const auto save_note = [&](std::string_view gpu, const gfx::Pixels *picture) {
    demo::Note note = noted();
    note.title = note_form.title.data();
    note.description = note_form.description.data();
    const auto saved = std::chrono::system_clock::now();
    const glm::vec3 facing = camera.forward();
    // For whoever reads the file: none of these is a setting.
    const bool moving = recording.frames() > 0;
    std::vector<std::string> remarks{
        moving ? std::format("A recording of a view in motion: {} frames over {:.1f} seconds "
                             "(docs/notes/view-notes.md). Play it with --note.",
                             recording.frames(), recorded_seconds)
               : "A note of a view (docs/notes/view-notes.md). Start the game from it with --note.",
        std::format("Saved {:%Y-%m-%d %H:%M:%S} UTC.",
                    std::chrono::floor<std::chrono::seconds>(saved)),
        std::format("Window: {} by {} pixels.", window_size.width, window_size.height),
        std::format("GPU: {}.", gpu),
    };
    if (!moving) {
      remarks.push_back(
          std::format("The camera faces {:.3f} {:.3f} {:.3f}.", facing.x, facing.y, facing.z));
    }
    std::expected<std::filesystem::path, std::string> file = std::unexpected(std::string{});
    try {
      const std::filesystem::path folder = platform::user_directory() / "notes";
      file = moving ? demo::save(recording, note.title, note.description, remarks, folder, saved)
                    : demo::save(note, remarks, folder, saved);
    } catch (const platform::Error &error) {
      file = std::unexpected(std::string{error.what()});
    }
    note_form.failed = !file.has_value();
    // The page shows the file's name, which is short enough to read; the
    // folder is always the same one, and "Copy path" gives the whole of it.
    note_form.outcome = file ? file->filename().string() : file.error();
    note_form.saved_path = file ? file->string() : std::string{};
    if (file && picture != nullptr) {
      write_picture(std::filesystem::path{*file}.replace_extension(".png"), *picture, nullptr);
      // And shown on the page, from the GPU: the renderer sets its copy aside,
      // so that it stays this note's picture whatever is kept later.
      note_form.picture = renderer->set_capture_aside();
      note_form.picture_shape =
          static_cast<float>(picture->size.width) / static_cast<float>(picture->size.height);
      ++note_form.picture_number;
    } else if (file) {
      // A note with no picture is not shown with the last one's.
      note_form.picture.reset();
    }
    if (file) {
      // The words are in the file now. The boxes are emptied for the next.
      note_form.title = {};
      note_form.description = {};
      std::println("Saved a {}: {}", moving ? "recording" : "note", file->string());
      // And so are the frames. One that could not be saved is kept, to be
      // tried again.
      recording.clear();
    } else {
      std::println(std::cerr, "A note could not be saved: {}", file.error());
    }
  };

  // Replaces the scene being shown with another from the list. Nothing waits
  // for the GPU: the old scene's models are retired, to be destroyed once the
  // frames that drew them have finished (gfx::DeletionQueue). The sky, the
  // sun, the display and the camera start again as the new scene has them,
  // and bumps are as they were made again.
  const auto show = [&](std::size_t index) {
    say_drawn();
    drawn_frames = 0;
    // A recording is of one scene: one being played ends here, and one being
    // made is dropped.
    playing.clear();
    recording_on = false;
    recording.clear();
    scene.reset();
    setup = entries[index].build(resources);
    if (renderer) {
      // With smooth edges on, the new scene's first frame is not to be mixed
      // into the old one's last.
      renderer->start_afresh();
      scene.emplace(*device, setup.content, renderer->surroundings());
    }
    shown = index;
    placements_as_built();
    std::println("Scene: {}.", entries[shown].name);
    sky = setup.sky;
    sun = setup.sun;
    lights = setup.lights;
    cycle = setup.cycle;
    waves = setup.waves;
    display = setup.display;
    if (options.smooth_edges) {
      display.smoothing = gfx::Smoothing{};
    }
    bump_strength = 1.0F;
    camera.position = setup.camera_position;
    camera.look_at(setup.camera_target);
    camera.vertical_fov = setup.camera_view;
    // The controller keeps the direction the camera faces as two angles of
    // its own, so it is started again from the camera's new direction.
    fly = scene::FlyCamera{camera};
    airship_as_built();
  };
  // The titles in the debug panel's list of scenes, in the list's order.
  std::vector<std::string_view> titles;
  titles.reserve(entries.size());
  for (const demo::Entry &entry : entries) {
    titles.push_back(entry.title);
  }

  // The simulation advances in fixed steps of one sixtieth of a second, however
  // long each frame takes. These steps are only counted; the boxes in a
  // scene's sea, the one thing simulated so far, take their steps by the
  // scene's own time, which a note can set (demo::Afloat).
  // Whether --fail-frame's failure has happened yet.
  bool failed_on_purpose = false;
  core::FixedTimestep clock{core::Duration{std::chrono::seconds{1}} / demo::steps_a_second};
  auto previous = std::chrono::steady_clock::now();

  std::uint64_t frames = 0;
  std::uint64_t steps = 0;
  // Averaged over recent frames, so the number on screen is readable.
  double frame_milliseconds = 0.0;
  // The last four seconds of frame times at 60 a second, on the CPU and the
  // GPU, for the debug panel's graphs.
  core::Recent<float, 240> cpu_history;
  core::Recent<float, 240> gpu_history;
  // How many GPU times the renderer had last time one was put in.
  std::uint64_t gpu_times_seen = 0;
  bool running = true;
  // This frame's input events, kept between frames only to reuse the memory.
  std::vector<platform::Event> events;
  while (running && frames != options.max_frames) {
    // Input is handled in three steps, so that the debug UI gets first refusal.
    // First, collect everything that has happened since the last frame. The UI
    // is shown each event as it is collected (see ui::Overlay's constructor).
    events.clear();
    while (auto event = context.poll_event()) {
      events.push_back(*event);
    }
    // Second, begin the UI's frame. That is when it takes those events in, so
    // from here it knows where the pointer is now and whether a panel is under
    // it. Asking before this point would get last frame's answer, and a click
    // made just as the pointer arrived on a panel would go to the game as well.
    //
    // The answer is one per frame, not one per event. ImGui takes in at most one
    // change of each button per frame and holds the rest of a burst back for the
    // next, so if a button is pressed, released and pressed again within a single
    // frame, the answer can be about the first press while the game handles the
    // second. Nobody clicks that fast unless a frame has stalled, and the worst
    // outcome is the debug camera turning until the button is let go, so the
    // game does not keep its own record of which panel each click landed on.
    if (overlay) {
      overlay->begin_frame();
    }
    // Third, give the events to the game.
    for (const platform::Event &event : events) {
      std::visit(core::Overloaded{
                     [&](const platform::QuitRequested &) { running = false; },
                     [&](const platform::KeyChanged &key) {
                       // A key pressed while typing into the debug UI belongs
                       // to the UI. A release is always taken, so that a key
                       // cannot be left stuck down.
                       const bool ours = !key.down || !(overlay && overlay->wants_keyboard());
                       if (!ours) {
                         return;
                       }
                       if (key.key == platform::Key::Escape && key.down) {
                         running = false;
                       } else if (key.key == platform::Key::F) {
                         airship_key_pressed = airship_key_pressed || (key.down && !key.repeat);
                       } else if (key.key == platform::Key::G) {
                         crate_key_pressed = crate_key_pressed || (key.down && !key.repeat);
                       } else if (bool *const held = controls.held(key.key)) {
                         *held = key.down;
                       }
                     },
                     [&](const platform::MouseButtonChanged &button) {
                       if (button.button != platform::MouseButton::Right) {
                         return;
                       }
                       // A click on a debug panel belongs to the panel.
                       if (button.down && !(overlay && overlay->wants_mouse())) {
                         controls.looking = true;
                         // If the display cannot capture the mouse, looking
                         // around still works, with the pointer visible.
                         static_cast<void>(window.set_mouse_captured(true));
                       } else if (!button.down) {
                         stop_looking();
                       }
                     },
                     [&](const platform::MouseMoved &moved) {
                       if (controls.looking) {
                         controls.mouse_x += moved.dx;
                         controls.mouse_y += moved.dy;
                       }
                     },
                     [&](const platform::FocusLost &) {
                       stop_looking();
                       controls = {};
                     },
                     [&](const platform::WindowResized &resized) {
                       if (options.resize_every) {
                         // So that a log shows the window really changed.
                         std::println("Window: {} by {}.", resized.size.width, resized.size.height);
                       }
                       window_size = resized.size;
                       if (renderer) {
                         renderer->resize(resized.size);
                       }
                     },
                 },
                 event);
    }

    const auto now = std::chrono::steady_clock::now();
    const auto frame_time = now - previous;
    steps += static_cast<std::uint64_t>(clock.advance(frame_time));
    previous = now;
    const double milliseconds = std::chrono::duration<double, std::milli>{frame_time}.count();
    frame_milliseconds += (milliseconds - frame_milliseconds) * 0.05;
    cpu_history.put(static_cast<float>(milliseconds));
    // A GPU time only when a new one has come in: while no frame is drawn
    // (the window is minimised, say) the last stays as it was, and is not
    // to be put in again and again.
    if (renderer && renderer->gpu_times_count() != gpu_times_seen) {
      gpu_times_seen = renderer->gpu_times_count();
      if (const auto &times = renderer->gpu_times()) {
        gpu_history.put(static_cast<float>(times->total));
      }
    }

    // The camera moves in real time, not in simulation steps. A very long
    // frame (the window was being dragged, say) is cut short so that the
    // camera does not leap.
    float seconds = std::min(std::chrono::duration<float>{frame_time}.count(), 0.1F);
    scene::FlyInput flying = controls.take();
    if (options.camera_drifts) {
      // To the right for 120 frames, then back for 120, with the mouse moved
      // two pixels a frame the same way, each frame counted as a sixtieth of
      // a second however long it took.
      const float way = (frames / 120) % 2 == 0 ? 1.0F : -1.0F;
      flying.right += way;
      flying.mouse_x += 2.0F * way;
      seconds = 1.0F / 60.0F;
    }
    fly.speed = camera_dials.speed;
    fly.fast_multiplier = camera_dials.fast_multiplier;
    fly.sensitivity = camera_dials.sensitivity;
    // F, or the panel's tick, hands the keys to the airship or back to the
    // free camera, which carries on from where the camera is.
    if (std::exchange(airship_key_pressed, false) && flown) {
      flying_airship = !flying_airship;
      if (!flying_airship) {
        fly = scene::FlyCamera{camera};
      }
    }
    if (flown) {
      // Flown, the keys are its controls: W and S move the throttle, which
      // stays where it is left, and Shift is four times the speed. Not
      // flown, it keeps to its throttle, with its helm amidships.
      sim::FlightControls asked{.throttle = throttle};
      if (flying_airship) {
        constexpr float throttle_a_second = 0.5F;
        throttle = std::clamp(throttle + flying.forward * throttle_a_second * seconds, -1.0F, 1.0F);
        asked = {.throttle = throttle,
                 .helm = flying.right,
                 .lift = flying.up,
                 .boost = flying.fast ? 4.0F : 1.0F};
      }
      // While the scene's clock is held (--still, or a recording being
      // played) nothing in the scene moves, and nor does the airship.
      if (!options.still && playing.empty()) {
        sim::fly(flight, asked, seconds, flown->settings);
      }
    }
    if (flown && flying_airship) {
      // The camera looks at a place a little over the airship's own, which
      // is the bottom of its gondola.
      constexpr glm::vec3 looked_at{0.0F, 12.0F, 0.0F};
      chase.sensitivity = camera_dials.sensitivity;
      chase.turn(flying.mouse_x, flying.mouse_y);
      chase.place(camera, flight.at + looked_at, flight.heading);
    } else {
      fly.update(camera, flying, seconds);
    }
    // A recording being played says where the camera and everything else is
    // for this frame, whatever the keys and the mouse just did. Before the
    // panel, so that its pages show the frame's settings.
    if (!playing.empty()) {
      take_up(playing[playing_at]);
    }
    // And which frame that is, for the Note page to say.
    note_form.playing_frame = playing.empty() ? 0 : playing_at + 1;
    note_form.playing_frames = playing.size();

    // The device is asked for as well as the overlay, though one is never made
    // without the other: the panel reads from the device.
    // The scene to show next: the one picked in the panel, or the one whose
    // turn it is.
    std::size_t wanted = shown;
    if (overlay && device) {
      ui::SceneMenu menu{.titles = titles, .about = entries[shown].about, .current = shown};
      // The field of view goes in as the camera has it now, since a scene, a
      // note or a recording may just have set it, and comes back out below
      // with whatever the panel changed. The flying numbers are the dials'
      // own.
      camera_dials.vertical_fov = camera.vertical_fov;
      camera_dials.airship = flown.has_value();
      camera_dials.flying_airship = flying_airship;
      camera_dials.airship_speed = flight.speed;
      camera_dials.airship_throttle = throttle;
      camera_dials.airship_height = flight.at.y;
      camera_dials.airship_heading = flight.heading;
      camera_dials.crates =
          flown.has_value() && dropped.size() > 0 && !options.still && playing.empty();
      overlay->debug_panel(
          {
              .gpu_name = device->info().name,
              .frame_milliseconds = frame_milliseconds,
              .frames = frames,
              .simulation_steps = steps,
              .validation_messages = device->validation_message_count(),
              .gpu_memory = gfx::memory_usage(*device),
              .camera_position = camera.position,
              .gpu_times = renderer ? renderer->gpu_times() : std::nullopt,
              .cpu_history = cpu_history.in_order(),
              .gpu_history = gpu_history.in_order(),
              .budget_milliseconds = frame_budget_milliseconds,
              .sun_maps = renderer ? renderer->sun_map_pictures()
                                   : decltype(renderer->sun_map_pictures()){},
          },
          camera_dials, sun, lights, cycle, waves, bump_strength, display, shadow_views, menu,
          note_form);
      camera.vertical_fov = camera_dials.vertical_fov;
      crate_key_pressed = crate_key_pressed || camera_dials.drop_crate;
      // A click on the panel's tick is F pressed.
      airship_key_pressed = airship_key_pressed || camera_dials.flying_airship != flying_airship;
      overlay->end_frame();
      wanted = menu.current;
      // Taken whether or not a note is waiting already: a press left standing
      // would save a second, empty note once the first is saved.
      const bool save_pressed = std::exchange(note_form.save_pressed, false);
      note_wanted = note_wanted || save_pressed;
      if (std::exchange(note_form.record_pressed, false)) {
        recording.clear();
        recorded_seconds = 0.0F;
        recording_on = true;
      }
      if (std::exchange(note_form.discard_pressed, false)) {
        recording_on = false;
        recording.clear();
      }
      // Saving ends a recording as "Stop" does.
      if (std::exchange(note_form.stop_pressed, false) || note_wanted) {
        recording_on = false;
      }
    }
    if (options.next_scene_every && frames > 0 && frames % *options.next_scene_every == 0) {
      wanted = (shown + 1) % entries.size();
    }
    if (options.resize_every && frames > 0 && frames % *options.resize_every == 0) {
      // Three quarters of the opening size, then back, and so on.
      shrunk = !shrunk;
      window.request_size(shrunk ? core::Extent{.width = opening_size.width * 3 / 4,
                                                .height = opening_size.height * 3 / 4}
                                 : opening_size);
    }
    // Changed here, between the panel and the drawing: the panel's own
    // drawing for this frame is already decided and does not use the scene.
    if (wanted != shown) {
      show(wanted);
    }

    // What moves in the scene moves in real time too, whether it is moved
    // here or by a shader that is told the time. And by the clock, not by
    // adding up the cut-short frame times the camera gets: after a long
    // frame things are where they would have been, and do not fall behind.
    // Worked out here, after any change of scene, so that the time is that of
    // the scene about to be drawn; and from the clock afresh, since `now` was
    // read before a scene shown this frame began.
    const double scene_clock = scene_time();
    const auto scene_seconds = static_cast<float>(scene_clock);
    drawn_seconds = scene_seconds;
    // A scene with a day and a night: the time of day moves on with the
    // frame's time, and places the sun and the moon, and the light from the
    // surroundings and the exposure follow the sun.
    if (cycle) {
      if (cycle->running && !options.still && playing.empty()) {
        cycle->hours = gfx::hours_after(*cycle, cycle->hours,
                                        std::chrono::duration<float>{frame_time}.count());
      }
      const gfx::DayLook look = gfx::day_look(*cycle);
      sun.towards = look.towards_sun;
      if (sun.moon) {
        sun.moon->towards = look.towards_moon;
      }
      display.exposure_stops = look.exposure_stops;
    }
    if (setup.animate != nullptr) {
      setup.animate(scene_seconds, placements);
      for (std::size_t i = 0; scene && i < placements.size(); ++i) {
        scene->place(i, placements[i]);
      }
    }

    // The airship is drawn where its flight has it.
    if (flown && flown->item < placements.size()) {
      placements[flown->item] = sim::placement_of(flight, flown->settings);
      if (scene) {
        scene->place(flown->item, placements[flown->item]);
      }
    }

    // The sea's trains of waves, made from the dials when a frame first
    // needs them and again whenever the dials have changed since.
    if (waves && sun.sea && trains_made_from != waves) {
      trains = sim::make_waves(*waves);
      trains_made_from = waves;
    }
    // Boxes in the sea are stepped along to this frame's moment, on the sea
    // as it is now: its waves, or none, and its level, which the panel can
    // move under them. That is the simulation's sea, whatever is drawn: with
    // "Move the surface" unticked the sea is drawn flat and the boxes still
    // ride the waves, which shows where the water is.
    if (afloat.size() > 0 && sun.sea) {
      afloat.move_to(scene_clock,
                     waves ? std::span<const sim::Wave>{trains} : std::span<const sim::Wave>{},
                     sun.sea->level);
      for (std::size_t which = 0; which < afloat.size(); ++which) {
        const std::size_t item = afloat.item(which);
        placements[item] = afloat.placement(which);
        if (scene) {
          scene->place(item, placements[item]);
        }
      }
    }

    // A crate is let go just under the airship, going as the airship goes
    // and turning over slowly, a different way each time. Then the crates
    // that are out are stepped along as the scene's own boxes are.
    // None is let go while the scene's clock is held (--still, or a
    // recording being played): the crates move by that clock, and one let
    // go then would hang where it was.
    const bool timed_drop = options.drop_crates && frames % 120 == 60;
    const bool time_held = options.still || !playing.empty();
    if ((std::exchange(crate_key_pressed, false) || timed_drop) && flown && sun.sea && !time_held) {
      const auto turn = static_cast<float>(crates_dropped++);
      dropped.drop({.at = flight.at - glm::vec3{0.0F, 1.5F, 0.0F},
                    .velocity = sim::ahead_of(flight) * flight.speed +
                                glm::vec3{0.0F, flight.climbing, 0.0F},
                    .spin = 0.6F * glm::vec3{std::sin(2.4F * turn), 0.3F, std::cos(2.4F * turn)}},
                   scene_clock);
    }
    if (dropped.size() > 0 && sun.sea) {
      dropped.move_to(scene_clock,
                      waves ? std::span<const sim::Wave>{trains} : std::span<const sim::Wave>{},
                      sun.sea->level);
      for (std::size_t which = 0; which < dropped.size(); ++which) {
        const std::size_t item = dropped.item(which);
        placements[item] = dropped.placement(which);
        if (scene) {
          scene->place(item, placements[item]);
        }
      }
    }

    // The frame about to be drawn is settled now, and a recording takes a
    // note of it. A recording that is full stops by itself.
    if (recording_on) {
      recording.add(noted());
      recorded_seconds += std::chrono::duration<float>{frame_time}.count();
      recording_on = !recording.full();
    }
    // What the Note page says about recording from the next frame on.
    note_form.recording = recording_on;
    note_form.recorded_frames = recording.frames();
    note_form.recorded_seconds = recorded_seconds;
    note_form.recording_full = recording.full();

    // Drawing waits for the display's refresh, which paces the loop. When nothing
    // is drawn, wait roughly one frame instead to avoid spinning a processor core.
    // The projection depends on the window's shape, so it is worked out again
    // every frame. A minimised window has no shape, and nothing is drawn to it.
    const bool has_area = window_size.width > 0 && window_size.height > 0;
    const glm::mat4 view_projection =
        has_area ? camera.projection(static_cast<float>(window_size.width) /
                                     static_cast<float>(window_size.height)) *
                       camera.view()
                 : glm::mat4{1.0F};
    // From the frame --fail-frame names until it has happened once, the
    // debug panel's drawing is replaced by something that throws, and says
    // that it did. Only that is reported and passed over: any other failure,
    // on that frame or another, ends the game, as before.
    bool thrown_on_purpose = false;
    const bool failing = options.fail_frame && frames >= *options.fail_frame && !failed_on_purpose;
    gfx::DrawOverlay drawer = overlay ? overlay->drawer() : gfx::DrawOverlay{};
    if (failing) {
      drawer = [&thrown_on_purpose](auto, auto) {
        thrown_on_purpose = true;
        throw std::runtime_error{"this frame was made to fail (--fail-frame)"};
      };
    }
    // A frame that a note is waiting for, or that is to be written out, is
    // kept as a picture as it is drawn.
    if (renderer && (note_wanted || options.save_frames)) {
      renderer->capture_next_frame();
    }
    // The sea's waves as they stand at this frame's moment, worked out for
    // the place under the camera (gfx::SeaWave::angle says why).
    const glm::vec2 waves_around{camera.position.x, camera.position.z};
    // Where crates have just gone into the sea, for the sea to draw.
    const std::vector<gfx::SeaSplash> sea_splashes =
        demo::splashes_drawn(dropped.splashes(), scene_clock);
    std::vector<gfx::SeaWave> sea_waves;
    if (waves && sun.sea) {
      sea_waves = demo::waves_drawn(trains, waves_around, scene_clock);
    }
    bool drawn = false;
    try {
      drawn =
          renderer && scene &&
          renderer->draw_frame(
              sky,
              {.view_projection = view_projection,
               .eye = camera.position,
               .time = scene_seconds,
               .bump_strength = bump_strength,
               // Shadows need a camera's view,
               // which a window with no shape
               // does not give.
               .shadows = has_area ? std::optional{gfx::Shadows{.nearest = camera.near_plane,
                                                                .by_rays = shadow_views.by_rays}}
                                   : std::nullopt,
               .colour_stretches = shadow_views.colour_stretches,
               .lights = lights,
               .sea_waves = sea_waves,
               .sea_waves_around = waves_around,
               .sea_splashes = sea_splashes},
              sun, display, *scene, drawer);
    } catch (const std::exception &error) {
      if (!thrown_on_purpose) {
        throw;
      }
      failed_on_purpose = true;
      std::println("Frame {} failed, as asked: {}. Drawing on.", frames, error.what());
    }
    if (drawn && (note_wanted || options.save_frames)) {
      // Nothing comes back where the window's format is one that cannot be
      // kept; a note is then saved without a picture.
      std::optional<gfx::Pixels> picture = renderer->take_capture();
      if (std::exchange(note_wanted, false)) {
        save_note(device->info().name, picture ? &*picture : nullptr);
      }
      if (picture && options.save_frames) {
        write_picture(*options.save_frames / std::format("frame-{:05}.png", frames_kept),
                      std::move(*picture), &frames_written);
        ++frames_kept;
      }
    }
    if (drawn && !playing.empty()) {
      // One frame of the recording for each frame drawn, however long either
      // took, and from the start again after the last.
      playing_at = (playing_at + 1) % playing.size();
    }
    if (drawn) {
      ++drawn_frames;
    } else {
      std::this_thread::sleep_for(clock.step());
    }
    ++frames;
  }

  // Give the pointer back if the loop ended while the camera was being turned:
  // Escape with the button still held, or a press that arrived in the same batch
  // of events as the request to quit.
  stop_looking();

  // Every picture is in its file before anything says so.
  for (std::future<void> &written : pictures_being_written) {
    written.get();
  }
  pictures_being_written.clear();
  say_drawn();
  std::println("Ran {} frames and {} simulation steps.", frames, steps);
  if (options.save_frames) {
    std::println("Wrote {} frames to {}.", frames_written.load(), options.save_frames->string());
  }

  // Shut the debug UI, the scene and the renderer down before counting, so
  // that anything the validation layers say about how they were shut down is
  // counted too. The scene goes before the renderer, whose sampler and plain
  // material it uses.
  overlay.reset();
  scene.reset();
  renderer.reset();
  if (device && device->validation_message_count() > 0) {
    std::println(std::cerr, "error: the Vulkan validation layers reported {} problem(s).",
                 device->validation_message_count());
    return 1;
  }
  return 0;
}

} // namespace

int main(int argc, char **argv) {
  try {
    const std::span<const char *const> arguments{argv + 1, static_cast<std::size_t>(argc - 1)};
    const auto options = parse_options(arguments);
    if (!options) {
      std::println(std::cerr, "{}\n{}", options.error(), usage);
      return 2;
    }
    if (options->list_scenes) {
      for (const demo::Entry &entry : demo::scenes()) {
        std::println("{}", entry.name);
      }
      return 0;
    }
    return run(*options);
  } catch (const std::exception &error) {
    // Printing can fail too, if the error stream has been closed. Nothing may
    // leave main as an exception: the program would be ended with no message
    // and without the exit status below.
    try {
      std::println(std::cerr, "error: {}", error.what());
    } catch (...) { // NOLINT(bugprone-empty-catch): there is nowhere left to report it.
    }
    return 1;
  } catch (...) {
    // Nothing of ours throws anything that is not a std::exception.
    return 1;
  }
}
