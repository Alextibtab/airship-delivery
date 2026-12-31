module airship.demo;

import std;
import glm;
import airship.sim;

namespace airship::demo {

glm::mat4 placement_of(const sim::Box &box) {
  return glm::scale(glm::translate(glm::mat4{1.0F}, box.at) * glm::mat4_cast(box.turned), box.size);
}

Afloat::Afloat(std::span<const Floating> floats) {
  m_boxes.reserve(floats.size());
  for (const Floating &made : floats) {
    m_boxes.push_back({.made = made, .before = made.box, .now = made.box});
  }
}

void Afloat::move_to(double seconds, std::span<const sim::Wave> waves, float level) {
  m_steps_taken = 0;
  if (!std::isfinite(seconds) || seconds < 0.0) {
    seconds = 0.0;
  }
  constexpr double step = 1.0 / steps_a_second;
  for (One &one : m_boxes) {
    // A box with no time given to go again is given the ordinary one, and
    // one given a very long time the longest: with none at all, or an hour,
    // a jump far ahead in time would be stepped all the way.
    const float asked = one.made.again_every;
    const auto every = static_cast<double>(
        std::isfinite(asked) && asked >= 1.0F ? std::min(asked, longest_round) : usual_round);
    // How far into its round the moment is. `fmod` is what is left of one
    // number after as many whole lots of the other as will go are taken from
    // it, and it is exact however large the first is: always from nothing up
    // to a round. Dividing, rounding down and multiplying back is not: for a
    // moment far enough off (a note may hold any number) the answer is out
    // by more than a round, and the box would be stepped for ever.
    const double into = std::fmod(seconds, every);
    const double started = seconds - into;
    const double in_steps = into / step;
    const auto wanted = static_cast<std::int64_t>(std::floor(in_steps));
    if (started != one.started || wanted < one.steps) {
      one.before = one.made.box;
      one.now = one.made.box;
      one.started = started;
      one.steps = 0;
    }
    for (; one.steps < wanted; ++one.steps) {
      one.before = one.now;
      // The sea's own time goes on from round to round; only the box starts
      // again.
      sim::move(one.now, waves, level, started + static_cast<double>(one.steps) * step,
                static_cast<float>(step));
      ++m_steps_taken;
    }
    one.past = static_cast<float>(in_steps - static_cast<double>(wanted));
  }
}

glm::mat4 Afloat::placement(std::size_t which) const {
  const One &one = m_boxes[which];
  sim::Box between = one.now;
  between.at = glm::mix(one.before.at, one.now.at, one.past);
  // `slerp` goes from one turn to another the short way round at an even
  // rate, as `mix` goes between two places.
  between.turned = glm::slerp(one.before.turned, one.now.turned, one.past);
  return placement_of(between);
}

} // namespace airship::demo
