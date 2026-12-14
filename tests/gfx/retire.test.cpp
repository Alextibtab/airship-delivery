#include <catch2/catch_test_macros.hpp>

import std;
import airship.gfx;

using namespace airship::gfx;

namespace {

// Writes its name to a list when it is destroyed, unless it has been moved
// from: the list then shows what was destroyed, and in which order.
class Tracked {
public:
  Tracked(std::vector<std::string> &destroyed, std::string name)
      : m_destroyed{&destroyed}, m_name{std::move(name)} {}
  Tracked(Tracked &&other) noexcept
      : m_destroyed{std::exchange(other.m_destroyed, nullptr)}, m_name{std::move(other.m_name)} {}
  Tracked(const Tracked &) = delete;
  Tracked &operator=(const Tracked &) = delete;
  Tracked &operator=(Tracked &&) = delete;
  ~Tracked() {
    if (m_destroyed != nullptr) {
      m_destroyed->push_back(m_name);
    }
  }

private:
  std::vector<std::string> *m_destroyed;
  std::string m_name;
};

using Names = std::vector<std::string>;

} // namespace

TEST_CASE("A retired object outlives the frame that may be using it", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;

  // Frame 1 is handed to the GPU, and then something it draws is retired.
  queue.frame_submitted();
  queue.retire(Tracked{destroyed, "mesh"});
  CHECK(queue.size() == 1);

  // Frame 1 is the one still in flight, so the object has to stay.
  queue.frames_finished(1);
  CHECK(destroyed.empty());

  // Frame 2 is submitted. When all but that one have finished, frame 1 has.
  queue.frame_submitted();
  queue.frames_finished(1);
  CHECK(destroyed == Names{"mesh"});
  CHECK(queue.size() == 0);
}

TEST_CASE("A retired object stays while no later frame is submitted", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;
  queue.frame_submitted();
  queue.retire(Tracked{destroyed, "mesh"});

  // The window is hidden, say: frames are started and none is submitted. The
  // last one submitted may be in flight for as long as that goes on.
  for (int i = 0; i < 5; ++i) {
    queue.frames_finished(1);
  }
  CHECK(destroyed.empty());

  // Once nothing is in flight, it can go.
  queue.frames_finished(0);
  CHECK(destroyed == Names{"mesh"});
}

TEST_CASE("What no frame could have used is destroyed at the first chance", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;

  // Retired before any frame was submitted.
  queue.retire(Tracked{destroyed, "never drawn"});
  queue.frames_finished(1);
  CHECK(destroyed == Names{"never drawn"});

  // More frames said to be in flight than were ever submitted is not an error.
  queue.retire(Tracked{destroyed, "another"});
  queue.frames_finished(3);
  CHECK(destroyed == Names{"never drawn", "another"});
}

TEST_CASE("Retired objects are destroyed oldest first, each in its turn", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;

  queue.frame_submitted();
  queue.retire(Tracked{destroyed, "a"});
  queue.retire(Tracked{destroyed, "b"});
  queue.frame_submitted();
  queue.retire(Tracked{destroyed, "c"});
  queue.frame_submitted();

  // Frames 1 and 2 have finished, frame 3 has not: "a" and "b" were last used
  // by frame 1 and "c" by frame 2.
  queue.frames_finished(1);
  CHECK(destroyed == Names{"a", "b", "c"});

  queue.retire(Tracked{destroyed, "d"});
  queue.frames_finished(1);
  CHECK(destroyed == Names{"a", "b", "c"});
  CHECK(queue.size() == 1);
}

TEST_CASE("What a frame is shown with outlives the frame after it as well", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;

  // Frame 1 is submitted and handed to the display, and then the window's
  // images are replaced.
  queue.frame_submitted();
  queue.retire_after_present(Tracked{destroyed, "image"});

  // Frame 2 is submitted. Frame 1 has finished, which is enough for something
  // that was only drawn with and not for something it was shown with.
  queue.frame_submitted();
  queue.frames_finished(1);
  CHECK(destroyed.empty());

  // Frame 3 is submitted. Frame 2 has finished, and frame 1 was handed to the
  // display before frame 2 was submitted.
  queue.frame_submitted();
  queue.frames_finished(1);
  CHECK(destroyed == Names{"image"});
}

TEST_CASE("Something retired later waits its turn behind what was retired before",
          "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;
  queue.frame_submitted();
  queue.retire_after_present(Tracked{destroyed, "image"});
  queue.retire(Tracked{destroyed, "mesh"});

  // The mesh could go now, and waits for the image so that they go in order.
  queue.frame_submitted();
  queue.frames_finished(1);
  CHECK(destroyed.empty());

  queue.frame_submitted();
  queue.frames_finished(1);
  CHECK(destroyed == Names{"image", "mesh"});
}

TEST_CASE("With nothing in flight, what a frame was shown with still waits for the next",
          "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;
  queue.frame_submitted();
  queue.retire_after_present(Tracked{destroyed, "image"});

  // Every frame's drawing has finished, but nothing was submitted after the
  // hand-over to the display, so nothing says that has finished.
  queue.frames_finished(0);
  CHECK(destroyed.empty());

  queue.frame_submitted();
  queue.frames_finished(0);
  CHECK(destroyed == Names{"image"});
}

TEST_CASE("Flushing destroys everything that is waiting, and so does the end", "[gfx][retire]") {
  Names destroyed;
  {
    DeletionQueue queue;
    queue.frame_submitted();
    queue.retire(Tracked{destroyed, "a"});
    queue.retire(Tracked{destroyed, "b"});
    queue.flush();
    CHECK(destroyed == Names{"a", "b"});
    CHECK(queue.size() == 0);

    queue.retire(Tracked{destroyed, "c"});
    queue.retire(std::vector<int>{1, 2, 3});
    CHECK(destroyed == Names{"a", "b"});
  }
  CHECK(destroyed == Names{"a", "b", "c"});
}

TEST_CASE("Retiring takes the object and leaves nothing behind to destroy", "[gfx][retire]") {
  Names destroyed;
  DeletionQueue queue;
  {
    Tracked mesh{destroyed, "mesh"};
    queue.retire(std::move(mesh));
    // `mesh` goes out of scope here, emptied: only the queue's copy counts.
  }
  CHECK(destroyed.empty());
  queue.flush();
  CHECK(destroyed == Names{"mesh"});
}
