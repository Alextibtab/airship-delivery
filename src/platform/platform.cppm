// airship.platform: the window, input events and other services of the operating
// system. This is the only module that includes SDL; nothing else may.
module;

#include <SDL3/SDL.h>

export module airship.platform;

import std;
import airship.core;

export namespace airship::platform {

// Thrown when the operating system or SDL refuses a request, such as opening a
// window. The message includes SDL's own description of what went wrong.
class Error : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// Keys the game reacts to. This grows as input handling does. They are named
// by where the key is on a US keyboard, not by the letter printed on it, so
// that "W, A, S, D" is the same hand position on every layout.
enum class Key { Unknown, Escape, W, A, S, D, Q, E, F, G, Space, LeftShift };

enum class MouseButton { Left, Middle, Right, Other };

// The user asked to close the game: the window's close button, or the system's
// quit shortcut.
struct QuitRequested {};

// The window's drawable area changed. The size is in pixels, which on a
// high-density display is more than the size the window was created with.
struct WindowResized {
  core::Extent size;
};

struct KeyChanged {
  Key key{};
  bool down{};
  // True when the event comes from the key being held, not from a new press.
  bool repeat{};
};

// The mouse moved by this many pixels since its last event: right and down are
// positive.
struct MouseMoved {
  float dx{};
  float dy{};
};

struct MouseButtonChanged {
  MouseButton button{};
  bool down{};
};

// The window stopped being the one the user is typing into. Keys held at that
// moment will never be reported as released, so treat them all as released.
struct FocusLost {};

using Event = std::variant<QuitRequested, WindowResized, KeyChanged, MouseMoved, MouseButtonChanged,
                           FocusLost>;

struct ContextOptions {
  // Run without a display, for tests and CI. Windows can still be created, but
  // nothing appears on screen.
  bool headless = false;
};

// Starts SDL and shuts it down again. Create exactly one, before anything else in
// this module, and keep it alive for as long as any window exists.
class Context {
public:
  explicit Context(ContextOptions options = {});
  ~Context();

  Context(const Context &) = delete;
  Context &operator=(const Context &) = delete;

  // Returns the next waiting event the game understands, or nothing when the
  // queue is empty. Call it in a loop once per frame.
  [[nodiscard]] std::optional<Event> poll_event();

  // Queues a QuitRequested event, as if the user had closed the window.
  void request_quit();

  [[nodiscard]] bool headless() const { return m_headless; }

  // Hands every event to `observer` in SDL's own form, before poll_event
  // translates it. The argument is an SDL_Event, passed as an untyped pointer
  // because this module's interface does not expose SDL's types. It is for code
  // that drives a library with SDL support of its own, such as the debug UI.
  // Pass an empty function to stop.
  void set_raw_event_observer(std::function<void(const void *event)> observer);

private:
  bool m_headless = false;
  std::function<void(const void *event)> m_raw_event_observer;
};

struct WindowOptions {
  std::string title;
  int width = 1280;
  int height = 720;
  bool resizable = true;
};

class Window {
public:
  // Taking the context makes it impossible to open a window before SDL is started.
  Window(const Context &context, const WindowOptions &options);

  [[nodiscard]] core::Extent size_in_pixels() const;

  // The window's size as the window system counts it, which on a display with
  // a scale factor is not in pixels: a 1280 by 720 window at a scale of two is
  // 2560 by 1440 pixels. Drawing wants size_in_pixels; this is for
  // request_size.
  [[nodiscard]] core::Extent size() const;

  // Asks for a new size, in the units of size(), as if the player had dragged
  // the window's edge. The window system may refuse or choose another size,
  // and the change is reported like any other, by a WindowResized event. For
  // tests: a game does not resize its own window.
  void request_size(core::Extent size);

  // While captured, the pointer is hidden and held inside the window, and the
  // mouse can be moved without limit: what mouse-look needs. Not every display
  // can do this (a remote or virtual one may not). Returns false if it could
  // not; MouseMoved events are reported either way, so looking around still
  // works, only with the pointer visible and stopping at the screen's edge.
  bool set_mouse_captured(bool captured);

  // The SDL_Window behind this window, as an untyped pointer. For the same kind
  // of code as Context::set_raw_event_observer.
  [[nodiscard]] void *native_handle() const { return m_window.get(); }

  // The two functions below connect the window to Vulkan. This module does not
  // know Vulkan's types, so its handles are passed as untyped pointers; the
  // renderer converts them back. Both throw on a window that cannot be connected
  // to Vulkan, which a headless one cannot.

  // The names of the Vulkan instance extensions needed to draw to a window on
  // this system. They differ between Windows, X11 and Wayland.
  [[nodiscard]] std::vector<std::string> vulkan_instance_extensions() const;

  // Creates the Vulkan surface for this window. `instance` is a VkInstance and
  // the result is a VkSurfaceKHR. The caller owns the surface and must destroy
  // it before the window.
  [[nodiscard]] void *create_vulkan_surface(void *instance) const;

private:
  struct Deleter {
    void operator()(SDL_Window *window) const noexcept;
  };

  std::unique_ptr<SDL_Window, Deleter> m_window;
};

// The folder the running program's executable is in. Files that ship with the
// game, such as compiled shaders, are found relative to this, so it does not
// matter which folder the game was started from.
[[nodiscard]] std::filesystem::path executable_directory();

// A folder for files the game writes for whoever is running it, such as notes
// of a view: ~/.local/share/airship-delivery on Linux, and under
// AppData\Roaming on Windows. It is the same folder whichever copy of the game
// is run and wherever it is run from, and it is made if it is not there.
// Throws Error if there is no such folder to be had.
[[nodiscard]] std::filesystem::path user_directory();

} // namespace airship::platform
