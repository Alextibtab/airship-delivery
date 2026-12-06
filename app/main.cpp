import std;
import airship.core;
import airship.gfx;
import airship.platform;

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
  // renderer. The device is declared first because the renderer depends on it.
  std::optional<gfx::Device> device;
  std::optional<gfx::Renderer> renderer;
  if (!options.headless) {
    device.emplace(gfx::DeviceOptions{
        .surface = gfx::SurfaceSource{
            .instance_extensions = window.vulkan_instance_extensions(),
            .create = [&window](void *instance) { return window.create_vulkan_surface(instance); },
        }});
    renderer.emplace(*device, window.size_in_pixels());
    const gfx::DeviceInfo &gpu = device->info();
    std::println("GPU: {} (Vulkan {}), validation layers {}.", gpu.name, gpu.api_version,
                 gpu.validation_enabled ? "on" : "off");
  }
  const gfx::Colour sky = gfx::Colour::from_srgb(0x6c, 0xa6, 0xd9);

  // The simulation will advance in fixed steps of one sixtieth of a second, however
  // long each frame takes. Nothing is simulated yet; the steps are only counted.
  core::FixedTimestep clock{core::Duration{std::chrono::seconds{1}} / 60};
  auto previous = std::chrono::steady_clock::now();

  std::uint64_t frames = 0;
  std::uint64_t steps = 0;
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
                       if (renderer) {
                         renderer->resize(resized.size);
                       }
                     },
                 },
                 *event);
    }

    const auto now = std::chrono::steady_clock::now();
    steps += static_cast<std::uint64_t>(clock.advance(now - previous));
    previous = now;

    // Drawing waits for the display's refresh, which paces the loop. When nothing
    // is drawn, wait roughly one frame instead to avoid spinning a processor core.
    if (!renderer || !renderer->draw_frame(sky)) {
      std::this_thread::sleep_for(clock.step());
    }
    ++frames;
  }

  std::println("Ran {} frames and {} simulation steps.", frames, steps);

  // Shut the renderer down before counting, so that anything the validation
  // layers say about how it was shut down is counted too.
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
