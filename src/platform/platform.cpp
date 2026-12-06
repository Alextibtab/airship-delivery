module;

#include <SDL3/SDL.h>

// SDL_main.h normally renames main() so that SDL can wrap it. This define stops
// that; the header is still needed for SDL_SetMainReady().
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_vulkan.h>

module airship.platform;

import std;
import airship.core;

namespace airship::platform {

namespace {

[[noreturn]] void fail(std::string_view action) {
  throw Error{std::format("{}: {}", action, SDL_GetError())};
}

Key translate_key(SDL_Keycode key) {
  switch (key) {
  case SDLK_ESCAPE:
    return Key::Escape;
  default:
    return Key::Unknown;
  }
}

// Converts an SDL event into one of ours, or nothing if the game has no use for it.
std::optional<Event> translate(const SDL_Event &event) {
  switch (event.type) {
  case SDL_EVENT_QUIT:
  case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    return QuitRequested{};
  case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    return WindowResized{.size = {.width = event.window.data1, .height = event.window.data2}};
  case SDL_EVENT_KEY_DOWN:
  case SDL_EVENT_KEY_UP:
    return KeyChanged{
        .key = translate_key(event.key.key), .down = event.key.down, .repeat = event.key.repeat};
  default:
    return std::nullopt;
  }
}

} // namespace

Context::Context(ContextOptions options) : m_headless{options.headless} {
  // We provide main() ourselves instead of letting SDL wrap it, so SDL needs
  // telling that the program has started normally.
  SDL_SetMainReady();
  if (options.headless) {
    // SDL's "dummy" video driver implements windows without a display. Override
    // priority makes this win over an SDL_VIDEO_DRIVER environment variable, which
    // players on Linux often set and which would otherwise select a real display.
    if (!SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE)) {
      fail("Could not select the headless video driver");
    }
  }
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    fail("Could not start SDL");
  }
}

Context::~Context() {
  SDL_Quit();
}

std::optional<Event> Context::poll_event() {
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (m_raw_event_observer) {
      m_raw_event_observer(&event);
    }
    if (auto translated = translate(event)) {
      return translated;
    }
  }
  return std::nullopt;
}

void Context::set_raw_event_observer(std::function<void(const void *event)> observer) {
  m_raw_event_observer = std::move(observer);
}

void Context::request_quit() {
  SDL_Event event{};
  event.type = SDL_EVENT_QUIT;
  if (!SDL_PushEvent(&event)) {
    fail("Could not queue a quit event");
  }
}

Window::Window(const Context &context, const WindowOptions &options) {
  SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
  if (!context.headless()) {
    // Needed for create_vulkan_surface. The headless video driver has no Vulkan
    // support and refuses to create a window with this flag.
    flags |= SDL_WINDOW_VULKAN;
  }
  if (options.resizable) {
    flags |= SDL_WINDOW_RESIZABLE;
  }
  m_window.reset(SDL_CreateWindow(options.title.c_str(), options.width, options.height, flags));
  if (!m_window) {
    fail("Could not create the window");
  }
}

core::Extent Window::size_in_pixels() const {
  core::Extent size;
  if (!SDL_GetWindowSizeInPixels(m_window.get(), &size.width, &size.height)) {
    fail("Could not read the window size");
  }
  return size;
}

std::vector<std::string> Window::vulkan_instance_extensions() const {
  // SDL crashes if asked for the extensions under a video driver that has no
  // Vulkan support, such as the headless one, so that is ruled out first.
  if ((SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_VULKAN) == 0) {
    throw Error{"This window cannot be connected to Vulkan."};
  }
  Uint32 count = 0;
  const char *const *names = SDL_Vulkan_GetInstanceExtensions(&count);
  if (names == nullptr) {
    fail("Could not find out how to connect Vulkan to the window");
  }
  return {names, names + count};
}

void *Window::create_vulkan_surface(void *instance) const {
  VkSurfaceKHR surface{};
  if (!SDL_Vulkan_CreateSurface(m_window.get(), static_cast<VkInstance>(instance), nullptr,
                                &surface)) {
    fail("Could not create a Vulkan surface for the window");
  }
  return surface;
}

void Window::Deleter::operator()(SDL_Window *window) const noexcept {
  SDL_DestroyWindow(window);
}

std::filesystem::path executable_directory() {
  // SDL owns the string and keeps it for the life of the program.
  const char *path = SDL_GetBasePath();
  if (path == nullptr) {
    fail("Could not find the folder the game is in");
  }
  // SDL gives the path as UTF-8 on every system. A path built from plain chars
  // is read in the system's own encoding, which on Windows is an older one, so a
  // folder with, say, Chinese characters in its name would come out wrong and
  // the game would not find its files. char8_t is the type that says "this is
  // UTF-8", and a path built from it is converted correctly everywhere.
  const std::string_view bytes{path};
  std::u8string utf8(bytes.size(), u8'\0');
  std::ranges::transform(bytes, utf8.begin(), [](char byte) { return static_cast<char8_t>(byte); });
  return std::filesystem::path{utf8};
}

} // namespace airship::platform
