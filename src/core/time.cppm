export module airship.core:time;

import std;

export namespace airship::core {

using Duration = std::chrono::nanoseconds;

// Turns variable frame times into a whole number of fixed-length simulation steps.
//
// The game simulates at a fixed rate so that flight behaves the same at any frame
// rate and can be tested deterministically. Each frame, pass the elapsed time to
// advance() and run that many simulation steps. Whatever time is left over stays
// banked for the next frame; alpha() reports it as a fraction of a step so the
// renderer can blend between the previous and current simulation states.
//
// Time is kept in integer nanoseconds, so no rounding error builds up.
class FixedTimestep {
public:
  // `max_steps_per_frame` bounds the work done after a long stall (a breakpoint, a
  // window drag). Without it a slow frame asks for more steps, which makes the
  // next frame slower still.
  constexpr explicit FixedTimestep(Duration step, int max_steps_per_frame = 8)
      : m_step{step}, m_max_steps_per_frame{max_steps_per_frame} {
    if (step <= Duration::zero()) {
      throw std::invalid_argument{"FixedTimestep: step must be positive"};
    }
    if (max_steps_per_frame < 1) {
      throw std::invalid_argument{"FixedTimestep: max_steps_per_frame must be at least 1"};
    }
  }

  // Banks `frame_time` and returns how many simulation steps to run now.
  // Zero and negative frame times are ignored. If more steps are due than the
  // per-frame limit, the limit is returned and the backlog is dropped: the game
  // slows down for a moment instead of trying to catch up.
  [[nodiscard]] constexpr int advance(Duration frame_time) {
    if (frame_time <= Duration::zero()) {
      return 0;
    }
    // Split the frame time into whole steps and a remainder before combining it
    // with the banked time. Adding a huge frame time straight onto the banked time
    // could overflow; this way every intermediate value stays below one step.
    const auto whole = frame_time / m_step;
    const Duration rest = frame_time % m_step;
    // The banked time is always less than one step. If the remainder fills the
    // room left in it, that completes one more step.
    const Duration room = m_step - m_banked;
    const bool carry = rest >= room;
    if (whole > m_max_steps_per_frame - (carry ? 1 : 0)) {
      m_banked = Duration::zero();
      return m_max_steps_per_frame;
    }
    m_banked = carry ? rest - room : m_banked + rest;
    return static_cast<int>(whole) + (carry ? 1 : 0);
  }

  // Fraction of a step currently banked, in [0, 1).
  [[nodiscard]] constexpr double alpha() const {
    const double fraction =
        static_cast<double>(m_banked.count()) / static_cast<double>(m_step.count());
    // Two very large counts can round to the same double, giving exactly 1.0.
    // Keep the result inside [0, 1).
    constexpr double below_one = 1.0 - std::numeric_limits<double>::epsilon() / 2;
    return std::min(fraction, below_one);
  }

  [[nodiscard]] constexpr Duration step() const { return m_step; }

  // The step length in seconds, for use as `dt` in simulation code.
  [[nodiscard]] constexpr double step_seconds() const {
    return std::chrono::duration<double>{m_step}.count();
  }

private:
  Duration m_step;
  Duration m_banked{};
  int m_max_steps_per_frame;
};

} // namespace airship::core
