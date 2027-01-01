module airship.demo;

import std;
import glm;
import airship.gfx;
import airship.terrain;

namespace airship::demo {

gfx::ModelSource::Mesh ground_mesh(const terrain::HeightField &ground, float deepest_kept,
                                   std::uint32_t every) {
  gfx::ModelSource::Mesh mesh;
  mesh.look = gfx::Look::Ground;
  const std::uint32_t side = ground.side;
  if (side < 2 || every == 0) {
    return mesh;
  }
  // The rows and columns of the grid that the mesh uses: every so-many-th,
  // and the last.
  std::vector<std::uint32_t> used;
  for (std::uint32_t point = 0; point + 1 < side; point += every) {
    used.push_back(point);
  }
  used.push_back(side - 1);
  const auto across = static_cast<std::uint32_t>(used.size());
  // How steeply the ground climbs to the east and to the south at a point,
  // from the mesh's points either side of it: its own and its one neighbour
  // at an edge, where there is nothing on the other side.
  const auto slope_at = [&](std::uint32_t column, std::uint32_t row) {
    const std::uint32_t west_of = used[column > 0 ? column - 1 : column];
    const std::uint32_t east_of = used[column + 1 < across ? column + 1 : column];
    const std::uint32_t north_of = used[row > 0 ? row - 1 : row];
    const std::uint32_t south_of = used[row + 1 < across ? row + 1 : row];
    return glm::vec2{
        (ground.at(east_of, used[row]) - ground.at(west_of, used[row])) /
            (ground.spacing * static_cast<float>(east_of - west_of)),
        (ground.at(used[column], south_of) - ground.at(used[column], north_of)) /
            (ground.spacing * static_cast<float>(south_of - north_of)),
    };
  };
  // Each of the mesh's points that some square uses becomes a vertex the
  // first time it is asked for. Until then it has no number.
  constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();
  std::vector<std::uint32_t> number(std::size_t{across} * across, none);
  const auto vertex_of = [&](std::uint32_t column, std::uint32_t row) {
    std::uint32_t &mine = number[std::size_t{row} * across + column];
    if (mine != none) {
      return mine;
    }
    mine = static_cast<std::uint32_t>(mesh.vertices.size());
    const float height = ground.at(used[column], used[row]);
    const glm::vec2 place = ground.place_of(used[column], used[row]);
    const glm::vec2 slope = slope_at(column, row);
    // A surface that climbs to the east leans its face to the west, and the
    // same to the south: up, less the slope each way, made one unit long.
    const glm::vec3 normal = glm::normalize(glm::vec3{-slope.x, 1.0F, -slope.y});
    const glm::vec2 on_square = (place + 0.5F * ground.size()) / ground.size();
    mesh.vertices.push_back({.position = {place.x, height, place.y},
                             .colour = {1.0F, 1.0F, 1.0F},
                             .uv = {on_square.x, on_square.y},
                             .normal = {normal.x, normal.y, normal.z}});
    return mine;
  };
  for (std::uint32_t row = 0; row + 1 < across; ++row) {
    for (std::uint32_t column = 0; column + 1 < across; ++column) {
      // A square of the mesh is left out only if all the grid's points in
      // it are deep, not just its four corners: a coarse square may have a
      // shoal in its middle that the finer copies show.
      float highest = -std::numeric_limits<float>::max();
      for (std::uint32_t south = used[row]; south <= used[row + 1]; ++south) {
        for (std::uint32_t east = used[column]; east <= used[column + 1]; ++east) {
          highest = std::max(highest, ground.at(east, south));
        }
      }
      if (highest < -deepest_kept) {
        continue;
      }
      const float top_left = ground.at(used[column], used[row]);
      const float top_right = ground.at(used[column + 1], used[row]);
      const float bottom_left = ground.at(used[column], used[row + 1]);
      const float bottom_right = ground.at(used[column + 1], used[row + 1]);
      const std::uint32_t a = vertex_of(column, row);
      const std::uint32_t b = vertex_of(column + 1, row);
      const std::uint32_t c = vertex_of(column + 1, row + 1);
      const std::uint32_t d = vertex_of(column, row + 1);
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
