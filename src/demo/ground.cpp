module airship.demo;

import std;
import glm;
import airship.gfx;
import airship.terrain;

namespace airship::demo {

gfx::ModelSource::Mesh ground_mesh(const terrain::HeightField &ground, const GroundLook &look) {
  gfx::ModelSource::Mesh mesh;
  const std::uint32_t side = ground.side;
  if (side < 2) {
    return mesh;
  }
  // How steeply the ground climbs to the east and to the south at a point,
  // from the points either side of it: its own and its one neighbour at an
  // edge, where there is nothing on the other side.
  const auto slope_at = [&](std::uint32_t east, std::uint32_t south) {
    const std::uint32_t west_of = east > 0 ? east - 1 : east;
    const std::uint32_t east_of = east + 1 < side ? east + 1 : east;
    const std::uint32_t north_of = south > 0 ? south - 1 : south;
    const std::uint32_t south_of = south + 1 < side ? south + 1 : south;
    return glm::vec2{
        (ground.at(east_of, south) - ground.at(west_of, south)) /
            (ground.spacing * static_cast<float>(east_of - west_of)),
        (ground.at(east, south_of) - ground.at(east, north_of)) /
            (ground.spacing * static_cast<float>(south_of - north_of)),
    };
  };
  // Each point of the grid that some square uses becomes a vertex the first
  // time it is asked for. Until then it has no number.
  constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
  std::vector<std::uint32_t> number(std::size_t{side} * side, none);
  const auto vertex_of = [&](std::uint32_t east, std::uint32_t south) {
    std::uint32_t &mine = number[std::size_t{south} * side + east];
    if (mine != none) {
      return mine;
    }
    mine = static_cast<std::uint32_t>(mesh.vertices.size());
    const float height = ground.at(east, south);
    const glm::vec2 place = ground.place_of(east, south);
    const glm::vec2 slope = slope_at(east, south);
    // A surface that climbs to the east leans its face to the west, and the
    // same to the south: up, less the slope each way, made one unit long.
    const glm::vec3 normal = glm::normalize(glm::vec3{-slope.x, 1.0F, -slope.y});
    const float rocky = glm::smoothstep(look.rock_from, look.rock_by, glm::length(slope));
    const float sandy =
        1.0F - glm::smoothstep(look.sand_up_to, look.sand_up_to + look.sand_fades, height);
    const glm::vec3 colour = glm::mix(glm::mix(look.grass, look.rock, rocky), look.sand, sandy);
    mesh.vertices.push_back({.position = {place.x, height, place.y},
                             .colour = {colour.r, colour.g, colour.b},
                             .normal = {normal.x, normal.y, normal.z}});
    return mine;
  };
  for (std::uint32_t south = 0; south + 1 < side; ++south) {
    for (std::uint32_t east = 0; east + 1 < side; ++east) {
      const float top_left = ground.at(east, south);
      const float top_right = ground.at(east + 1, south);
      const float bottom_left = ground.at(east, south + 1);
      const float bottom_right = ground.at(east + 1, south + 1);
      if (std::max({top_left, top_right, bottom_left, bottom_right}) < -look.deepest_kept) {
        continue;
      }
      const std::uint32_t a = vertex_of(east, south);
      const std::uint32_t b = vertex_of(east + 1, south);
      const std::uint32_t c = vertex_of(east + 1, south + 1);
      const std::uint32_t d = vertex_of(east, south + 1);
      // A square is two triangles, cut along one of its two diagonals. It is
      // cut along the one whose ends are nearer in height, which is the one
      // lying along a ridge or a valley and not across it: cut the other
      // way, a ridge running that way would be drawn as a row of teeth.
      if (std::abs(top_left - bottom_right) <= std::abs(top_right - bottom_left)) {
        mesh.indices.insert(mesh.indices.end(), {a, d, c, a, c, b});
      } else {
        mesh.indices.insert(mesh.indices.end(), {a, d, b, b, d, c});
      }
    }
  }
  return mesh;
}

} // namespace airship::demo
