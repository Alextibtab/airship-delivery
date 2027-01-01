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

// A scancode names a key by its position on the keyboard, whatever the layout.
Key translate_key(SDL_Scancode key) {
  switch (key) {
  case SDL_SCANCODE_ESCAPE:
    return Key::Escape;
  case SDL_SCANCODE_W:
    return Key::W;
  case SDL_SCANCODE_A:
    return Key::A;
  case SDL_SCANCODE_S:
    return Key::S;
  case SDL_SCANCODE_D:
    return Key::D;
  case SDL_SCANCODE_Q:
    return Key::Q;
  case SDL_SCANCODE_E:
    return Key::E;
  case SDL_SCANCODE_SPACE:
    return Key::Space;
  case SDL_SCANCODE_LSHIFT:
    return Key::LeftShift;
  case SDL_SCANCODE_F:
    return Key::F;
  case SDL_SCANCODE_G:
    return Key::G;
  default:
    return Key::Unknown;
  }
}

MouseButton translate_button(Uint8 button) {
  switch (button) {
  case SDL_BUTTON_LEFT:
    return MouseButton::Left;
  case SDL_BUTTON_MIDDLE:
    return MouseButton::Middle;
  case SDL_BUTTON_RIGHT:
    return MouseButton::Right;
  default:
    return MouseButton::Other;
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
        .key = translate_key(event.key.scancode),
        .down = event.key.down,
        .repeat = event.key.repeat,
    };
  case SDL_EVENT_MOUSE_MOTION:
    return MouseMoved{.dx = event.motion.xrel, .dy = event.motion.yrel};
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
  case SDL_EVENT_MOUSE_BUTTON_UP:
    return MouseButtonChanged{.button = translate_button(event.button.button),
                              .down = event.button.down};
  case SDL_EVENT_WINDOW_FOCUS_LOST:
    return FocusLost{};
  default:
    return std::nullopt;
  }
}

} // namespace

Context::Context(ContextOptions options) : m_headless{options.headless} {
  // We provide main() ourselves instead of letting SDL wrap it, so SDL needs
  // telling that the program has started normally.
  SDL_SetMainReady();
  // SDL's "dummy" video driver implements windows without a display. Override
  // priority makes this win over an SDL_VIDEO_DRIVER environment variable, which
  // players on Linux often set and which would otherwise select a real display.
  if (options.headless &&
      !SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE)) {
    fail("Could not select the headless video driver");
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

core::Extent Window::size() const {
  core::Extent size;
  if (!SDL_GetWindowSize(m_window.get(), &size.width, &size.height)) {
    fail("Could not read the window size");
  }
  return size;
}

void Window::request_size(core::Extent size) {
  if (!SDL_SetWindowSize(m_window.get(), size.width, size.height)) {
    fail("Could not resize the window");
  }
}

bool Window::set_mouse_captured(bool captured) {
  return SDL_SetWindowRelativeMouseMode(m_window.get(), captured);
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

namespace {

// A path from the UTF-8 that SDL gives on every system. A path built from
// plain chars is read in the system's own encoding, which on Windows is an
// older one, so a folder with, say, Chinese characters in its name would come
// out wrong and the game would not find its files. char8_t is the type that
// says "this is UTF-8", and a path built from it is converted correctly
// everywhere.
std::filesystem::path path_from_utf8(std::string_view bytes) {
  std::u8string utf8(bytes.size(), u8'\0');
  std::ranges::transform(bytes, utf8.begin(), [](char byte) { return static_cast<char8_t>(byte); });
  return std::filesystem::path{utf8};
}

} // namespace

std::filesystem::path executable_directory() {
  // SDL owns the string and keeps it for the life of the program.
  const char *path = SDL_GetBasePath();
  if (path == nullptr) {
    fail("Could not find the folder the game is in");
  }
  return path_from_utf8(path);
}

std::filesystem::path user_directory() {
  // SDL makes the folder, and hands back a string that is ours to free. The
  // first name is for a company's folder around the game's; there is none.
  char *const path = SDL_GetPrefPath("", "airship-delivery");
  if (path == nullptr) {
    fail("Could not find a folder for the user's files");
  }
  std::filesystem::path folder = path_from_utf8(path);
  SDL_free(path);
  return folder;
}

} // namespace airship::platform
