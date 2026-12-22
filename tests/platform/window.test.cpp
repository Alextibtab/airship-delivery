#include <catch2/catch_test_macros.hpp>

import std;
import airship.core;
import airship.platform;

using namespace airship::platform;
using airship::core::Extent;

namespace {

// Polls until the queue is empty and reports whether a quit request was among
// the events. Creating a window queues events of its own, so tests cannot assume
// the first event is theirs.
bool drain_and_find_quit(Context &context) {
  bool found = false;
  while (const auto event = context.poll_event()) {
    found = found || std::holds_alternative<QuitRequested>(*event);
  }
  return found;
}

} // namespace

TEST_CASE("A headless window has the size it was created with", "[platform]") {
  const Context context{{.headless = true}};
  const Window window{context, {.title = "test", .width = 320, .height = 200}};

  CHECK(window.size_in_pixels() == Extent{.width = 320, .height = 200});
}

TEST_CASE("A quit request comes back as an event, once", "[platform]") {
  Context context{{.headless = true}};
  const Window window{context, {.title = "test"}};

  CHECK_FALSE(drain_and_find_quit(context));
  context.request_quit();
  CHECK(drain_and_find_quit(context));
  CHECK_FALSE(drain_and_find_quit(context));
}

TEST_CASE("A headless window cannot be connected to Vulkan", "[platform]") {
  const Context context{{.headless = true}};
  const Window window{context, {.title = "test"}};

  CHECK_THROWS_AS(window.vulkan_instance_extensions(), Error);
  CHECK_THROWS_AS(window.create_vulkan_surface(nullptr), Error);
}

TEST_CASE("SDL can be started again after it was shut down", "[platform]") {
  {
    const Context first{{.headless = true}};
  }
  Context second{{.headless = true}};

  CHECK_FALSE(second.poll_event().has_value());
}

TEST_CASE("The executable's folder is found and exists", "[platform]") {
  const std::filesystem::path folder = executable_directory();

  CHECK(folder.is_absolute());
  CHECK(std::filesystem::is_directory(folder));
}

TEST_CASE("Mouse capture that the display cannot provide is reported, not thrown", "[platform]") {
  const Context context{{.headless = true}};
  Window window{context, {.title = "capture"}};

  // The headless display may or may not support it; either answer is fine, and
  // neither is an exception.
  CHECK_NOTHROW(static_cast<void>(window.set_mouse_captured(true)));
  CHECK_NOTHROW(static_cast<void>(window.set_mouse_captured(false)));
}

TEST_CASE("There is a folder for the user's files, and it is there", "[platform]") {
  // SDL finds it without a window or a display.
  const Context context{{.headless = true}};
  const std::filesystem::path folder = user_directory();
  CHECK(folder.is_absolute());
  CHECK(std::filesystem::is_directory(folder));
  // The game's name is in it, so that it is the game's own.
  CHECK(folder.string().contains("airship-delivery"));
  CHECK(user_directory() == folder);
}
