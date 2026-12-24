export module airship.terrain:height_field;

import std;
import glm;

export namespace airship::terrain {

// Ground as heights at the points of a square grid: what an island is made
// as, kept as, and later drawn and stood on from.
//
// The grid lies centred on the origin with north (-Z) at its first row. A
// place on it is two numbers, east and south, in metres, as the world's x
// and z are.
struct HeightField {
  // How many points there are along each side, and how many metres lie
  // between neighbours.
  std::uint32_t side = 0;
  float spacing = 1.0F;
  // Each point's height above the sea in metres, below it if less than
  // nothing: row by row from the north, each row from west to east.
  std::vector<float> heights;

  // How far it is from one edge to the other, in metres: nothing for a field
  // with no points.
  [[nodiscard]] float size() const {
    return side == 0 ? 0.0F : spacing * static_cast<float>(side - 1);
  }

  // The height at a point of the grid. Nothing is checked, because this is
  // for loops over many points and for height_at, which has checked already:
  // the caller must see to it that `east` and `south` are below `side`, and
  // that the field has a height for each point.
  [[nodiscard]] float at(std::uint32_t east, std::uint32_t south) const {
    return heights[std::size_t{south} * side + east];
  }

  // Where a point of the grid is.
  [[nodiscard]] glm::vec2 place_of(std::uint32_t east, std::uint32_t south) const {
    const float half = 0.5F * size();
    return {static_cast<float>(east) * spacing - half, static_cast<float>(south) * spacing - half};
  }

  // The height at any place, blended from the four points round it. A place
  // off the grid has the height of the nearest place on its edge, however
  // far off. Throws std::invalid_argument if there are not four points to
  // blend (fewer than two a side, or not a height for each), if the points
  // are no way apart or too far apart for the field's width to be a number,
  // or if the place is not two numbers.
  [[nodiscard]] float height_at(glm::vec2 place) const {
    // "Not more than nothing" also catches a spacing that is not a number,
    // which is neither more nor less than anything.
    // The whole width has to be a number as well: points so far apart that
    // it is not could not be told from places off the edge.
    if (side < 2 || heights.size() != std::size_t{side} * side || !(spacing > 0.0F) ||
        !std::isfinite(size())) {
      throw std::invalid_argument{
          "A height field needs at least two points a side, a height for each point, and its "
          "points more than nothing apart and not too far apart to measure."};
    }
    // A place endlessly far off is still off one edge or another. One that
    // is not a number is nowhere, and turning it into a point's number
    // would be undefined.
    if (std::isnan(place.x) || std::isnan(place.y)) {
      throw std::invalid_argument{"A place on a height field is two numbers."};
    }
    const float half = 0.5F * size();
    const auto last = static_cast<float>(side - 1);
    const glm::vec2 in_points =
        glm::clamp((place + glm::vec2{half}) / spacing, glm::vec2{0.0F}, glm::vec2{last});
    const auto east = std::min(static_cast<std::uint32_t>(in_points.x), side - 2);
    const auto south = std::min(static_cast<std::uint32_t>(in_points.y), side - 2);
    const float across = in_points.x - static_cast<float>(east);
    const float down = in_points.y - static_cast<float>(south);
    return glm::mix(glm::mix(at(east, south), at(east + 1, south), across),
                    glm::mix(at(east, south + 1), at(east + 1, south + 1), across), down);
  }
};

} // namespace airship::terrain
