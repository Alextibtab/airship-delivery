module airship.demo;

import std;
import glm;
import airship.sim;

namespace airship::demo {

glm::mat4 crate_parked() {
  return glm::translate(glm::mat4{1.0F}, glm::vec3{0.0F, -5000.0F, 0.0F});
}

float splash_size(const sim::Box &crate, float speed) {
  const float width = std::max(crate.size.x, crate.size.z);
  return width * std::clamp(1.0F + 1.5F * (speed - gentlest_splash) / (40.0F - gentlest_splash),
                            1.0F, 2.5F);
}

Dropped::Dropped(const Crates &crates) : m_crate{crates.crate} {
  m_crates.reserve(crates.items.size());
  for (const std::size_t item : crates.items) {
    m_crates.push_back({.item = item});
  }
}

void Dropped::drop(const sim::Box &from, double seconds) {
  if (m_crates.empty() || !std::isfinite(seconds)) {
    return;
  }
  One &one = m_crates[m_next];
  m_next = (m_next + 1) % m_crates.size();
  one.out = true;
  one.now = from;
  one.now.size = m_crate.size;
  one.now.mass = m_crate.mass;
  one.before = one.now;
  if (m_moved_to < 0.0) {
    m_moved_to = seconds;
  }
}

void Dropped::move_to(double seconds, std::span<const sim::Wave> waves, float level) {
  if (!std::isfinite(seconds)) {
    return;
  }
  constexpr double step = 1.0 / steps_a_second;
  if (m_moved_to < 0.0 || seconds < m_moved_to || seconds - m_moved_to > 1.0) {
    m_moved_to = seconds;
    m_past = 0.0F;
    for (One &one : m_crates) {
      one.before = one.now;
    }
    return;
  }
  while (m_moved_to + step <= seconds) {
    for (One &one : m_crates) {
      if (!one.out) {
        continue;
      }
      one.before = one.now;
      // A splash: out of the water before the step, going down fast enough,
      // and in it after.
      const float falling = -one.now.velocity.y;
      const bool may_splash =
          falling > gentlest_splash && sim::share_under(one.now, waves, level, m_moved_to) <= 0.0F;
      sim::move(one.now, waves, level, m_moved_to, static_cast<float>(step));
      if (may_splash && sim::share_under(one.now, waves, level, m_moved_to + step) > 0.0F) {
        if (m_splashes.size() == splashes_kept) {
          m_splashes.erase(m_splashes.begin());
        }
        m_splashes.push_back({.at = {one.now.at.x, one.now.at.z},
                              .seconds = m_moved_to + step,
                              .size = splash_size(one.now, falling)});
      }
    }
    m_moved_to += step;
  }
  m_past = static_cast<float>((seconds - m_moved_to) / step);
}

glm::mat4 Dropped::placement(std::size_t which) const {
  const One &one = m_crates[which];
  if (!one.out) {
    return crate_parked();
  }
  sim::Box between = one.now;
  between.at = glm::mix(one.before.at, one.now.at, m_past);
  between.turned = glm::slerp(one.before.turned, one.now.turned, m_past);
  return placement_of(between);
}

} // namespace airship::demo
