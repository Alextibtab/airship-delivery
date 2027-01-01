export module airship.demo:dropped;

import std;
import glm;
import airship.sim;

export namespace airship::demo {

// Crates a scene keeps for letting go by hand: from the airship, to watch
// one fall into the sea.
struct Crates {
  // Which of Setup::content.items are drawn as them: each a cube one metre
  // across about its own middle, as a Floating's is. Until it is let go a
  // crate is kept out of sight (crate_parked).
  std::vector<std::size_t> items{};
  // One crate: its size and its mass. Where it is and how it moves are set
  // when it is let go.
  sim::Box crate{};
};

// Where a crate that has not been let go is put: far under the sea.
[[nodiscard]] glm::mat4 crate_parked();

// A scene's crates, moved by the simulation once they are let go.
//
// Unlike a scene's own boxes (Afloat) these are not worked out from the time
// alone: a crate is let go when somebody asks, and where it is depends on
// when that was. So they are not in a note or a recording.
class Dropped {
public:
  Dropped() = default;
  explicit Dropped(const Crates &crates);

  // Lets the next crate go at `seconds` of the scene's clock. `from` says
  // where it is, how it is turned, how fast it moves and how it spins; its
  // size and mass are the scene's. When every crate is out, the one let go
  // longest ago is taken again. Nothing happens in a scene with no crates.
  void drop(const sim::Box &from, double seconds);

  // Moves the crates that are out along to `seconds` of the scene's clock,
  // in steps of one part in steps_a_second, on the sea as it is. If the
  // clock has gone back, or on by more than a second at once, they carry on
  // from the new time from where they are.
  void move_to(double seconds, std::span<const sim::Wave> waves, float level);

  [[nodiscard]] std::size_t size() const { return m_crates.size(); }
  [[nodiscard]] std::size_t item(std::size_t which) const { return m_crates[which].item; }
  // Whether it has been let go.
  [[nodiscard]] bool out(std::size_t which) const { return m_crates[which].out; }
  [[nodiscard]] const sim::Box &box(std::size_t which) const { return m_crates[which].now; }
  // Where it is drawn: between its last two steps, as a scene's boxes are,
  // or parked.
  [[nodiscard]] glm::mat4 placement(std::size_t which) const;

private:
  struct One {
    std::size_t item = 0;
    bool out = false;
    sim::Box before{};
    sim::Box now{};
  };
  std::vector<One> m_crates;
  sim::Box m_crate{};
  // The crate to let go next.
  std::size_t m_next = 0;
  // The time the crates have been moved to, or less than nothing before any
  // has; and how far past it the time last asked for was, in steps.
  double m_moved_to = -1.0;
  float m_past = 0.0F;
};

} // namespace airship::demo
