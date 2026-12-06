import std;
import glm;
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
  if (!options.headless) {
    device.emplace(gfx::DeviceOptions{
        .surface = gfx::SurfaceSource{
            .instance_extensions = window.vulkan_instance_extensions(),
            .create = [&window](void *instance) { return window.create_vulkan_surface(instance); },
        }});
    renderer.emplace(*device, window.size_in_pixels(),
                     platform::executable_directory() / "shaders");
    overlay.emplace(context, window, *device);
    const gfx::DeviceInfo &gpu = device->info();
    std::println("GPU: {} (Vulkan {}), validation layers {}.", gpu.name, gpu.api_version,
                 gpu.validation_enabled ? "on" : "off");
  }
  const gfx::Colour sky = gfx::Colour::from_srgb(0x6c, 0xa6, 0xd9);

  // Where the scene is seen from: a little to the right of and above the
  // origin, two metres back, turned to face it. tools/render-smoke.sh relies
  // on this view.
  scene::Camera camera;
  camera.position = {1.2F, 0.9F, 2.0F};
  camera.look_at({0.0F, 0.0F, 0.0F});
  core::Extent window_size = window.size_in_pixels();

  // The simulation will advance in fixed steps of one sixtieth of a second, however
  // long each frame takes. Nothing is simulated yet; the steps are only counted.
  core::FixedTimestep clock{core::Duration{std::chrono::seconds{1}} / 60};
  auto previous = std::chrono::steady_clock::now();

  std::uint64_t frames = 0;
  std::uint64_t steps = 0;
  // Averaged over recent frames, so the number on screen is readable.
  double frame_milliseconds = 0.0;
  bool running = true;
  while (running && frames != options.max_frames) {
    while (const auto event = context.poll_event()) {
      std::visit(core::Overloaded{
                     [&](const platform::QuitRequested &) { running = false; },
                     [&](const platform::KeyChanged &key) {
                       if (key.key == platform::Key::Escape && key.down) {
                         running = false;
                       }
                     },
                     [&](const platform::WindowResized &resized) {
                       window_size = resized.size;
                       if (renderer) {
                         renderer->resize(resized.size);
                       }
                     },
                 },
                 *event);
    }

    const auto now = std::chrono::steady_clock::now();
    const auto frame_time = now - previous;
    steps += static_cast<std::uint64_t>(clock.advance(frame_time));
    previous = now;
    const double milliseconds = std::chrono::duration<double, std::milli>{frame_time}.count();
    frame_milliseconds += (milliseconds - frame_milliseconds) * 0.05;

    if (overlay) {
      overlay->begin_frame();
      overlay->debug_panel({
          .gpu_name = device->info().name,
          .frame_milliseconds = frame_milliseconds,
          .frames = frames,
          .simulation_steps = steps,
          .validation_messages = device->validation_message_count(),
          .gpu_memory = gfx::memory_usage(*device),
      });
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
    const bool drawn =
        renderer && renderer->draw_frame(sky, view_projection,
                                         overlay ? overlay->drawer() : gfx::DrawOverlay{});
    if (!drawn) {
      std::this_thread::sleep_for(clock.step());
    }
    ++frames;
  }

  std::println("Ran {} frames and {} simulation steps.", frames, steps);

  // Shut the debug UI and renderer down before counting, so that anything the
  // validation layers say about how they were shut down is counted too.
  overlay.reset();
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
    std::println(std::cerr, "error: {}", error.what());
    return 1;
  }
}
