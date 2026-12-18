module airship.gfx;

import std;
import glm;

namespace airship::gfx {

float halton(std::uint32_t index, std::uint32_t base) {
  if (base < 2) {
    throw Error{std::format("A Halton sequence needs a base of 2 or more; it was given {}.", base)};
  }
  // The last digit of the index becomes the first after the point, the one
  // before it the second, and so on. In doubles, so that the sum of up to 32
  // digits is rounded once, at the end.
  double result = 0.0;
  double place = 1.0;
  while (index > 0) {
    place /= static_cast<double>(base);
    result += place * static_cast<double>(index % base);
    index /= base;
  }
  return static_cast<float>(result);
}

glm::vec2 jitter_offset(std::uint64_t frame, std::uint32_t cycle) {
  if (cycle == 0) {
    throw Error{"The spots a picture is drawn from need a cycle of at least one frame."};
  }
  if (cycle > longest_jitter_cycle) {
    throw Error{std::format("The spots a picture is drawn from can come round after at most {} "
                            "frames; {} were asked for.",
                            longest_jitter_cycle, cycle)};
  }
  // Index 0 is left out: it is 0 in every base, which would be a corner of
  // the pixel shared by both directions.
  const auto index = static_cast<std::uint32_t>(frame % cycle) + 1;
  return {halton(index, 2) - 0.5F, halton(index, 3) - 0.5F};
}

glm::mat4 jittered(const glm::mat4 &view_projection, glm::vec2 pixels, glm::uvec2 size) {
  if (size.x == 0 || size.y == 0) {
    throw Error{
        std::format("A picture {} by {} pixels has nothing to be moved across.", size.x, size.y)};
  }
  // The matrix gives each corner four numbers, and the GPU divides x and y by
  // the fourth, w, to get where on screen it goes: from -1 at one side to 1
  // at the other, so that a pixel is 2 / width of that. To move a corner by
  // the same amount on screen whatever its w, the amount times w is added
  // before the division. That is one more matrix, applied last. (GLM's
  // matrices are indexed [column][row]: this adds to rows x and y from w.)
  glm::mat4 move{1.0F};
  move[3][0] = 2.0F * pixels.x / static_cast<float>(size.x);
  move[3][1] = 2.0F * pixels.y / static_cast<float>(size.y);
  return move * view_projection;
}

} // namespace airship::gfx
