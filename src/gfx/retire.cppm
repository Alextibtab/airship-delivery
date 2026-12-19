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
    // The room in the list first, then the object, so that a failure at either
    // step leaves `object` where it was.
    m_entries.push_back({.last_frame = m_submitted, .object = nullptr});
    try {
      m_entries.back().object = std::make_unique<Holder<T>>(std::forward<T>(object));
    } catch (...) {
      m_entries.pop_back();
      throw;
    }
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
    // The number of the last frame submitted before the object was retired:
    // the last that could have used it.
    std::uint64_t last_frame = 0;
    std::unique_ptr<Held> object;
  };

  // Oldest first, so last_frame never decreases along it.
  std::deque<Entry> m_entries;
  // How many frames have been submitted.
  std::uint64_t m_submitted = 0;
};

} // namespace airship::gfx
