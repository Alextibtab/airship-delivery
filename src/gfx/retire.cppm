// Destroying GPU objects later, once the GPU has finished with them.
export module airship.gfx:retire;

import std;

export namespace airship::gfx {

// A queue of things waiting to be destroyed.
//
// The GPU runs behind the CPU: when the CPU has finished with a mesh or a
// texture, a frame that draws it may still be in flight (see frames_in_flight).
// Destroying it then is an error. One cure is to stop and wait for the GPU to
// finish everything, which freezes the game for a moment. The other is this:
// the object is "retired" into the queue, the game carries on, and the object
// is destroyed a frame or two later, when the frames that could have used it
// have been drawn.
//
// The queue does not know about the GPU. It is told when a frame is submitted
// and which frames have finished, and counts.
class DeletionQueue {
public:
  DeletionQueue() = default;
  DeletionQueue(const DeletionQueue &) = delete;
  DeletionQueue &operator=(const DeletionQueue &) = delete;
  // Destroys whatever is left, oldest first. The GPU must have finished.
  ~DeletionQueue() { flush(); }

  // Takes the object, to destroy it when every frame submitted so far has
  // finished. Any type that can be moved will do; what destroys it is its own
  // destructor. If this throws, for want of memory, the object has not been
  // touched and is still the caller's.
  template <typename T>
    requires std::is_object_v<T> && std::is_nothrow_move_constructible_v<T>
  void retire(T &&object) {
    add(m_submitted, std::move(object));
  }

  // The same, for what is used in showing a frame as well as in drawing it: a
  // window's images, and the semaphores that say they have been drawn.
  //
  // A frame is drawn and then handed to the display ("presented"). The frame's
  // fence says the drawing is done. The hand-over comes just after and has no
  // signal of its own, but it goes through the same queue, in order. So when
  // the next frame submitted after it has finished, the hand-over has too.
  // That is one frame more to wait: until the frame that has yet to be
  // submitted has finished.
  template <typename T>
    requires std::is_object_v<T> && std::is_nothrow_move_constructible_v<T>
  void retire_after_present(T &&object) {
    add(m_submitted + 1, std::move(object));
  }

  // Says that a frame has been handed to the GPU. Whatever is retired from now
  // on may be in use by it.
  void frame_submitted() { ++m_submitted; }

  // Says that the GPU has finished every frame except the `still_in_flight`
  // most recently submitted, and destroys what only finished frames could have
  // used, oldest first.
  void frames_finished(std::size_t still_in_flight) {
    const std::uint64_t in_flight = std::min<std::uint64_t>(still_in_flight, m_submitted);
    const std::uint64_t finished = m_submitted - in_flight;
    while (!m_entries.empty() && m_entries.front().last_frame <= finished) {
      m_entries.pop_front();
    }
  }

  // Destroys everything now. Only when the GPU has finished all its work, as
  // after waiting for the device to be idle.
  void flush() {
    while (!m_entries.empty()) {
      m_entries.pop_front();
    }
  }

  // How many objects are waiting.
  [[nodiscard]] std::size_t size() const { return m_entries.size(); }

private:
  // The queue holds objects of any type. Each is kept inside a Holder, and the
  // queue knows the holders only by their common base, whose virtual
  // destructor destroys the right kind of object. (This is "type erasure".)
  struct Held {
    Held() = default;
    Held(const Held &) = delete;
    Held &operator=(const Held &) = delete;
    virtual ~Held() = default;
  };
  template <typename T>
  struct Holder final : Held {
    explicit Holder(T &&held) noexcept : object{std::move(held)} {}
    T object;
  };
  struct Entry {
    // The number of the last frame that has to have finished before the object
    // may go.
    std::uint64_t last_frame = 0;
    std::unique_ptr<Held> object;
  };

  // The room in the list first, then the object, so that a failure at either
  // step leaves `object` where it was.
  template <typename T>
  void add(std::uint64_t last_frame, T &&object) {
    m_entries.push_back({.last_frame = last_frame, .object = nullptr});
    try {
      m_entries.back().object = std::make_unique<Holder<T>>(std::move(object));
    } catch (...) {
      m_entries.pop_back();
      throw;
    }
  }

  // In the order they were retired, and destroyed in that order: frames_finished
  // stops at the first entry that is not due. An entry can therefore wait a
  // frame longer than it needs, behind one retired earlier that has longer to
  // go (retire_after_present). That costs nothing but the frame.
  std::deque<Entry> m_entries;
  // How many frames have been submitted.
  std::uint64_t m_submitted = 0;
};

} // namespace airship::gfx
