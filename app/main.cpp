import std;
import glm;
import airship.assets;
import airship.core;
import airship.gfx;
import airship.platform;
import airship.scene;
import airship.ui;

namespace {

using namespace airship;

struct Options {
  bool headless = false;
  // Stop after this many frames. Unset means run until the user quits.
  std::optional<std::uint64_t> max_frames;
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

// The renderer does not know about image and model files, nor the loaders
// about the GPU. These two functions carry what was loaded from one to the
// other.

// The pixels are not copied: the image must outlive what is returned.
gfx::TextureSource texture_source(const assets::Image &image) {
  return {
      .extent = {.width = static_cast<std::uint32_t>(image.size.width),
                 .height = static_cast<std::uint32_t>(image.size.height)},
      .pixels = image.pixels,
  };
}

// The model must outlive what is returned, because of its textures.
gfx::ModelSource model_source(const assets::Model &model) {
  gfx::ModelSource source;
  for (const assets::ModelMesh &mesh : model.meshes) {
    gfx::ModelSource::Mesh &result = source.meshes.emplace_back();
    result.vertices.reserve(mesh.vertices.size());
    for (const assets::ModelVertex &vertex : mesh.vertices) {
      // The corners are white, so the colour seen is the material's.
      result.vertices.push_back({
          .position = {vertex.position.x, vertex.position.y, vertex.position.z},
          .colour = {1.0F, 1.0F, 1.0F},
          .uv = {vertex.uv.x, vertex.uv.y},
          .normal = {vertex.normal.x, vertex.normal.y, vertex.normal.z},
      });
    }
    result.indices = mesh.indices;
    if (const std::optional<std::size_t> index = mesh.material) {
      const assets::ModelMaterial &material = model.materials[*index];
      result.colour = material.base_colour;
      result.texture = material.base_colour_image;
    }
  }
  for (const assets::Image &image : model.images) {
    source.textures.push_back(texture_source(image));
  }
  // A node can hold several meshes; each is a part of its own.
  for (const assets::ModelNode &node : model.nodes) {
    for (const std::size_t mesh : node.meshes) {
      source.parts.push_back({.mesh = mesh, .transform = node.transform});
    }
  }
  return source;
}

// A square one metre across, standing upright at the world's origin and facing
// +Z: four corners, and two triangles that share the corners on one diagonal.
// Positions are in metres with +Y up. tools/render-smoke.sh checks the picture
// this produces.
constexpr std::array coloured_square{
    gfx::Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 0.0F, 0.0F}}, // top left, red
    gfx::Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {0.0F, 1.0F, 0.0F}},  // top right, green
    gfx::Vertex{.position = {0.5F, -0.5F, 0.0F},
                .colour = {0.0F, 0.0F, 1.0F}}, // bottom right, blue
    gfx::Vertex{.position = {-0.5F, -0.5F, 0.0F},
                .colour = {1.0F, 1.0F, 0.0F}}, // bottom left, yellow
};
constexpr std::array white_square{
    // The whole texture, the right way up: its top left corner on the
    // square's top left, and so on round.
    gfx::Vertex{.position = {-0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 0.0F}},
    gfx::Vertex{.position = {0.5F, 0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 0.0F}},
    gfx::Vertex{.position = {0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {1.0F, 1.0F}},
    gfx::Vertex{.position = {-0.5F, -0.5F, 0.0F}, .colour = {1.0F, 1.0F, 1.0F}, .uv = {0.0F, 1.0F}},
};
// Each triangle's corners are listed anticlockwise as seen from +Z, the side
// the squares' normals point to. That is how the GPU tells a triangle's front
// from its back, and the shader lights the two sides differently.
constexpr std::array<std::uint32_t, 6> square_indices{0, 3, 2, 2, 1, 0};

// A model of one square. `texture` is the picture on it, if it has one.
gfx::ModelSource square(std::span<const gfx::Vertex> corners,
                        std::optional<gfx::TextureSource> texture = std::nullopt) {
  gfx::ModelSource source;
  gfx::ModelSource::Mesh &mesh = source.meshes.emplace_back();
  mesh.vertices.assign(corners.begin(), corners.end());
  mesh.indices.assign(square_indices.begin(), square_indices.end());
  if (texture) {
    source.textures.push_back(*texture);
    mesh.texture = 0;
  }
  source.parts.push_back({.mesh = 0});
  return source;
}

// What the game draws for now: two squares that pass through each other, and
// the airship in the distance behind them. The image and the model must
// outlive what is returned, because their pixels are not copied.
gfx::SceneSource test_scene(const assets::Image &checker, const assets::Model &airship) {
  gfx::SceneSource scene;
  // The coloured square sits at the world's origin, so its placement is the
  // matrix that changes nothing.
  scene.items.push_back({.model = square(coloured_square)});

  // The white square shows the test texture. It is enlarged to a metre and a
  // half and turned a quarter turn about the vertical axis, so that it stands
  // across the coloured one and passes through it. From any viewpoint half of
  // each square is then in front of half of the other, which only a depth
  // test per pixel can draw correctly. It is listed second on purpose: without
  // the depth test it would cover the half of the coloured square that is in
  // front of it.
  const glm::mat4 turned =
      glm::rotate(glm::mat4{1.0F}, glm::half_pi<float>(), glm::vec3{0.0F, 1.0F, 0.0F});
  scene.items.push_back({.model = square(white_square, texture_source(checker)),
                         .placement = glm::scale(turned, glm::vec3{1.5F})});

  // The airship is 44 metres beyond the squares and 20 below them, which from
  // the starting camera is to the right of the squares and about a third of
  // the window wide. It is turned so that it is seen from the front left, with
  // its nose towards the squares. tools/render-smoke.sh checks points on it,
  // so the two must be changed together.
  const glm::mat4 moved = glm::translate(glm::mat4{1.0F}, glm::vec3{1.0F, -20.0F, -44.0F});
  scene.items.push_back(
      {.model = model_source(airship),
       .placement = glm::rotate(moved, glm::radians(140.0F), glm::vec3{0.0F, 1.0F, 0.0F})});
  return scene;
}

constexpr std::string_view usage = "usage: airship-delivery [--headless] [--frames <count>]";

// Returns the parsed options, or a message describing what was wrong.
std::expected<Options, std::string> parse_options(std::span<const char *const> arguments) {
  Options options;
  for (std::size_t i = 0; i < arguments.size(); ++i) {
    const std::string_view argument = arguments[i];
    if (argument == "--headless") {
      options.headless = true;
    } else if (argument == "--frames") {
      if (++i == arguments.size()) {
        return std::unexpected("--frames needs a count");
      }
      const std::string_view text = arguments[i];
      std::uint64_t count = 0;
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
      if (error != std::errc{} || end != text.data() + text.size()) {
        return std::unexpected(std::format("'{}' is not a frame count", text));
      }
      options.max_frames = count;
    } else {
      return std::unexpected(std::format("unknown option '{}'", argument));
    }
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
  if (!options.headless) {
    device.emplace(gfx::DeviceOptions{
        .surface = gfx::SurfaceSource{
            .instance_extensions = window.vulkan_instance_extensions(),
            .create = [&window](void *instance) { return window.create_vulkan_surface(instance); },
        }});
    // Shaders and assets sit in folders next to the executable, in a build
    // and in a package alike.
    const std::filesystem::path home = platform::executable_directory();
    renderer.emplace(*device, window.size_in_pixels(), home / "shaders");
    // Making the scene copies the pixels to the GPU, so the image and the
    // model in memory are only needed until it has been made.
    const assets::Image checker = assets::load_image(home / "assets/textures/uv-checker.png");
    const assets::Model airship = assets::load_model(home / "assets/models/airship.glb");
    scene.emplace(*device, test_scene(checker, airship), renderer->surroundings());
    overlay.emplace(context, window, *device);
    const gfx::DeviceInfo &gpu = device->info();
    std::println("GPU: {} (Vulkan {}), validation layers {}.", gpu.name, gpu.api_version,
                 gpu.validation_enabled ? "on" : "off");
  }
  const gfx::Colour sky = gfx::Colour::from_srgb(0x6c, 0xa6, 0xd9);
  // A mid-morning sun, up and to the right of where the camera starts. The
  // debug panel can move it.
  gfx::Sun sun;

  // Where the scene is seen from: a little to the right of and above the
  // origin, two metres back, turned to face it. tools/render-smoke.sh relies
  // on this view.
  scene::Camera camera;
  camera.position = {1.2F, 0.9F, 2.0F};
  camera.look_at({0.0F, 0.0F, 0.0F});
  core::Extent window_size = window.size_in_pixels();
  // For looking around while developing: hold the right mouse button to turn,
  // and move with W, A, S, D, with Q and E for down and up.
  scene::FlyCamera fly{camera};
  FlyControls controls;
  const auto stop_looking = [&] {
    if (controls.looking) {
      controls.looking = false;
      static_cast<void>(window.set_mouse_captured(false));
    }
  };

  // The simulation will advance in fixed steps of one sixtieth of a second, however
  // long each frame takes. Nothing is simulated yet; the steps are only counted.
  core::FixedTimestep clock{core::Duration{std::chrono::seconds{1}} / 60};
  auto previous = std::chrono::steady_clock::now();

  std::uint64_t frames = 0;
  std::uint64_t steps = 0;
  // Averaged over recent frames, so the number on screen is readable.
  double frame_milliseconds = 0.0;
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

    // The camera moves in real time, not in simulation steps. A very long
    // frame (the window was being dragged, say) is cut short so that the
    // camera does not leap.
    const float seconds = std::min(std::chrono::duration<float>{frame_time}.count(), 0.1F);
    fly.update(camera, controls.take(), seconds);

    // The device is asked for as well as the overlay, though one is never made
    // without the other: the panel reads from the device.
    if (overlay && device) {
      overlay->debug_panel(
          {
              .gpu_name = device->info().name,
              .frame_milliseconds = frame_milliseconds,
              .frames = frames,
              .simulation_steps = steps,
              .validation_messages = device->validation_message_count(),
              .gpu_memory = gfx::memory_usage(*device),
              .camera_position = camera.position,
          },
          sun);
      overlay->end_frame();
    }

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
    const bool drawn = renderer && scene &&
                       renderer->draw_frame(sky, view_projection, sun, *scene,
                                            overlay ? overlay->drawer() : gfx::DrawOverlay{});
    if (!drawn) {
      std::this_thread::sleep_for(clock.step());
    }
    ++frames;
  }

  // Give the pointer back if the loop ended while the camera was being turned:
  // Escape with the button still held, or a press that arrived in the same batch
  // of events as the request to quit.
  stop_looking();

  std::println("Ran {} frames and {} simulation steps.", frames, steps);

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
