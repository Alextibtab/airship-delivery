module airship.gfx;

import std;
import glm;

namespace airship::gfx {

namespace {

bool real(glm::dvec3 numbers) {
  return std::isfinite(numbers.x) && std::isfinite(numbers.y) && std::isfinite(numbers.z);
}

} // namespace

Ball ball_round(const View &view, float nearest, float farthest) {
  // Written as "not (valid)" so that a NaN, which fails every comparison, is
  // refused as well.
  if (!(nearest > 0.0F && nearest < farthest && std::isfinite(farthest))) {
    throw Error{std::format(
        "The part of a view between two distances needs 0 < nearest < farthest; it was given {} "
        "and {}.",
        nearest, farthest)};
  }

  // A perspective camera's matrix turns a place in the world into four
  // numbers: x, y and depth, and a fourth, w, which is how far ahead of the
  // camera the place is. The screen position is x / w and y / w, which is
  // what makes distant things small. So the three numbers that multiply a
  // place in the row for w are the direction the camera looks in, and the
  // rows for x and y say how a step sideways or up moves a place on screen.
  //
  // Only those nine numbers are used, and not the matrix turned inside out,
  // though that would give the corners of the view directly. Far from the
  // middle of the world the camera's place is a large number in the matrix,
  // the near plane is a small one, and working back from one to the other
  // loses most of the digits a float has. The ball would change size as the
  // camera turned. The directions have no place in them and lose nothing.
  // Doubles, for the same reason.
  //
  // GLM matrices are indexed [column][row].
  const glm::dmat4 matrix{view.view_projection};
  const auto row = [&](int which) {
    return glm::dvec3{matrix[0][which], matrix[1][which], matrix[2][which]};
  };
  const double scale = glm::length(row(3));
  if (!(scale > 0.0) || !std::isfinite(scale)) {
    throw Error{"A shadow needs a perspective view, in which things further off are drawn "
                "smaller; this view's matrix is not one."};
  }
  const glm::dvec3 ahead = row(3) / scale;
  // The eye is where every sight line starts: x, y and w are all nothing
  // there. If they are not, the matrix was made for an eye somewhere else.
  //
  // "Nothing" is as near as floats come. Each of the three is a sum of
  // products about as large as the row times the eye's distance from the
  // middle of the world, and a float keeps one part in eight million of
  // that, through a few multiplications. A few dozen times a float's
  // smallest step leaves room for the sums and none for another eye: five
  // metres out of place is caught a hundred kilometres out.
  const double slack = 32.0 * static_cast<double>(std::numeric_limits<float>::epsilon());
  const glm::dvec4 eye{glm::dvec3{view.eye}, 1.0};
  for (const int which : {0, 1, 3}) {
    const double at_the_eye = glm::dot(glm::row(matrix, which), eye);
    const double size = glm::length(row(which)) * (glm::length(glm::dvec3{eye}) + 1.0);
    if (!(std::abs(at_the_eye) <= slack * size)) {
      throw Error{"A shadow needs a perspective view seen from its own eye; this view's matrix "
                  "and eye do not agree."};
    }
  }

  // The sight line through a corner of the screen, as a step that goes one
  // unit straight ahead: the direction d for which
  //     row x . d = across * w,  row y . d = down * w,  row w . d = w
  // with `across` and `down` each -1 or 1, and w the length of the row for
  // w so that the step ahead is one unit. `spread` is the part of that step
  // that is not straight ahead: how far the corner's line gets from the
  // middle one for each unit travelled.
  const glm::dmat3 rows = glm::transpose(glm::dmat3{row(0), row(1), row(3)});
  if (!(std::abs(glm::determinant(rows)) > 0.0)) {
    throw Error{"A shadow needs a perspective view that has a width and a height; this view's "
                "matrix has none."};
  }
  const glm::dmat3 back = glm::inverse(rows);
  std::array<glm::dvec3, 4> spread{};
  double widest = 0.0;
  for (std::size_t corner = 0; corner < spread.size(); ++corner) {
    const double across = (corner & 1U) == 0 ? -1.0 : 1.0;
    const double down = (corner & 2U) == 0 ? -1.0 : 1.0;
    const glm::dvec3 line = back * (scale * glm::dvec3{across, down, 1.0});
    if (!real(line)) {
      throw Error{"A shadow needs a perspective view that has a width and a height; this view's "
                  "matrix has none."};
    }
    spread.at(corner) = line - ahead;
    widest = std::max(widest, glm::length(spread.at(corner)));
  }

  // The part of the view between the two distances is a pyramid with its
  // top cut off. The ball round it is centred on the middle sight line, at
  // the distance where the near corners and the far corners are equally far
  // away:
  //     (c - n)^2 + (n k)^2 = (f - c)^2 + (f k)^2
  //     c = (n + f) (1 + k^2) / 2
  // with k the spread. In a wide view or a long stretch that is beyond the
  // far end, and then the smallest ball is the one centred on the far end
  // itself, through its corners.
  const auto n = static_cast<double>(nearest);
  const auto f = static_cast<double>(farthest);
  const double centre = std::min(f, 0.5 * (n + f) * (1.0 + widest * widest));
  // The far corners are never nearer the centre than the near ones: equally
  // far when the sum above places it, and further when it sits on the far
  // end. The radius is measured to them, and not taken from the sum, so
  // that the ball holds every one of them even if the four are not alike.
  double radius = 0.0;
  for (const glm::dvec3 &out : spread) {
    radius = std::max(radius, glm::length(f * (ahead + out) - centre * ahead));
  }
  return {.centre = glm::dvec3{view.eye} + centre * ahead, .radius = radius};
}

SunView sun_view(Ball covered, glm::vec3 towards_sun, std::uint32_t pixels, float casters) {
  const glm::dvec3 centre = covered.centre;
  const double radius = covered.radius;
  const glm::dvec3 sun{towards_sun};
  const double length = glm::length(sun);
  if (!(length > 0.0) || !std::isfinite(length)) {
    throw Error{"A shadow needs a sun with a direction."};
  }
  if (!(radius > 0.0) || !std::isfinite(radius) || !real(centre)) {
    throw Error{std::format("A shadow map cannot cover a ball of radius {}.", covered.radius)};
  }
  if (pixels < least_map_pixels) {
    throw Error{std::format("A shadow map needs at least {} pixels a side; it was given {}.",
                            least_map_pixels, pixels)};
  }
  if (!(casters >= 0.0F) || !std::isfinite(casters)) {
    throw Error{std::format("How far towards the sun a shadow map reaches cannot be {}.", casters)};
  }

  // Three directions at right angles: towards the sun, and two across the
  // map. Any two across would do, so long as they stay put from frame to
  // frame. They are made from the world's up, or from another axis when the
  // sun is so nearly overhead that up is no use for telling sideways from
  // it.
  const glm::dvec3 up = sun / length;
  const glm::dvec3 hint =
      std::abs(up.y) < 0.99 ? glm::dvec3{0.0, 1.0, 0.0} : glm::dvec3{0.0, 0.0, 1.0};
  //
  // The second is taken this way round, and not the other, so that the map
  // is the same way round as a camera's picture: a triangle whose corners
  // run clockwise as the camera would see it from the sun runs clockwise on
  // the map too. Which side of a triangle is its front is told from that, so
  // a pipeline set up for the camera can draw the map.
  const glm::dvec3 across = glm::normalize(glm::cross(hint, up));
  const glm::dvec3 along = glm::cross(across, up);

  // The box is wider than the ball by a pixel and a half each side:
  //     half = radius + 1.5 pixel,  pixel = 2 half / pixels.
  // Half a pixel is for the step below, which can put the middle of the map
  // that far from the middle of the ball. The whole one is what is then left
  // whichever way the step went, so that reading a pixel together with its
  // neighbours, as a soft-edged shadow does, never runs off the map for a
  // place inside the ball.
  const auto count = static_cast<double>(pixels);
  const double half = radius * count / (count - 3.0);
  const double pixel = 2.0 * half / count;
  // The middle of the map, moved to the nearest whole pixel.
  const double middle_across = std::round(glm::dot(centre, across) / pixel) * pixel;
  const double middle_along = std::round(glm::dot(centre, along) / pixel) * pixel;
  // Depth 0 is the far side of the ball from the sun, and depth 1 is the near
  // side and `casters` more.
  const double far_side = glm::dot(centre, up) - radius;
  const double depth = 2.0 * radius + static_cast<double>(casters);

  // GLM matrices are indexed [column][row]. Each row below is one of
  //     x     = (place . across - middle_across) / half
  //     y     = (place . along  - middle_along)  / half
  //     depth = (place . up     - far_side)      / depth
  glm::dmat4 world_to_map{1.0};
  for (int column = 0; column < 3; ++column) {
    world_to_map[column][0] = across[column] / half;
    world_to_map[column][1] = along[column] / half;
    world_to_map[column][2] = up[column] / depth;
  }
  world_to_map[3][0] = -middle_across / half;
  world_to_map[3][1] = -middle_along / half;
  world_to_map[3][2] = -far_side / depth;

  // The sums above are in doubles; what is handed on is in floats, because
  // that is what a shader is given. A ball can be so large, so small or so
  // far away that the floats cannot say it, and it is better to hear that
  // here than to draw with a matrix of infinities.
  const SunView result{.world_to_map = glm::mat4{world_to_map}, .pixel = static_cast<float>(pixel)};
  bool sayable = std::isfinite(result.pixel) && result.pixel > 0.0F;
  for (int column = 0; column < 4; ++column) {
    sayable = sayable && real(glm::dvec3{result.world_to_map[column]});
  }
  // Too large a ball does not overflow: its scale becomes nothing, and a
  // matrix with a row of noughts puts every place in the world on one spot.
  for (int row = 0; row < 3; ++row) {
    const glm::dvec3 scale{result.world_to_map[0][row], result.world_to_map[1][row],
                           result.world_to_map[2][row]};
    sayable = sayable && glm::dot(scale, scale) > 0.0;
  }
  if (!sayable) {
    throw Error{std::format(
        "A shadow map round a ball of radius {} at ({}, {}, {}) cannot be written in floats.",
        radius, centre.x, centre.y, centre.z)};
  }
  return result;
}

glm::vec3 sight_line(const View &view) {
  // The three numbers that multiply a place in the matrix's row for w are
  // the direction the camera looks in (see ball_round). GLM matrices are
  // indexed [column][row].
  const glm::dmat4 matrix{view.view_projection};
  const glm::dvec3 row{matrix[0][3], matrix[1][3], matrix[2][3]};
  const double scale = glm::length(row);
  if (!(scale > 0.0) || !std::isfinite(scale)) {
    throw Error{"A shadow needs a perspective view, in which things further off are drawn "
                "smaller; this view's matrix is not one."};
  }
  return glm::vec3{row / scale};
}

std::vector<float> cascade_ends(const Shadows &shadows) {
  // Each written as "not (valid)", so that a NaN is refused as well.
  if (shadows.maps < 1 || shadows.maps > most_cascades) {
    throw Error{std::format("Shadows are divided among 1 to {} maps; {} were asked for.",
                            most_cascades, shadows.maps)};
  }
  if (!(shadows.nearest > 0.0F && shadows.nearest < shadows.farthest &&
        std::isfinite(shadows.farthest))) {
    throw Error{std::format("Shadows need 0 < nearest < farthest; they were given {} and {}.",
                            shadows.nearest, shadows.farthest)};
  }
  if (!(shadows.overlap >= 0.0F && shadows.overlap < 1.0F)) {
    throw Error{
        std::format("How much one shadow map overlaps the next is from 0 up to 1; it was given {}.",
                    shadows.overlap)};
  }
  if (shadows.maps == 1) {
    return {shadows.farthest};
  }
  if (!(shadows.first_ends > shadows.nearest && shadows.first_ends < shadows.farthest)) {
    throw Error{std::format("The first of several shadow maps must stop between the nearest "
                            "shadow ({}) and the farthest ({}); it was told to stop at {}.",
                            shadows.nearest, shadows.farthest, shadows.first_ends)};
  }
  // From the first end to the last in equal multiples: the multiple is the
  // root of the whole ratio, one root for each step between maps.
  const auto first = static_cast<double>(shadows.first_ends);
  const double whole = static_cast<double>(shadows.farthest) / first;
  const auto steps = static_cast<double>(shadows.maps - 1);
  std::vector<float> ends;
  for (std::uint32_t map = 0; map + 1 < shadows.maps; ++map) {
    ends.push_back(static_cast<float>(first * std::pow(whole, static_cast<double>(map) / steps)));
  }
  // The last is the distance asked for itself, not one that a root and a
  // power have been through.
  ends.push_back(shadows.farthest);
  // The ends were worked out in doubles and are kept as floats. A first end
  // and a last so close that there are not enough floats between them come
  // out as the same number twice, and a map from a distance to itself
  // covers nothing.
  for (std::size_t map = 1; map < ends.size(); ++map) {
    if (!(ends[map] > ends[map - 1])) {
      throw Error{std::format("{} shadow maps cannot be told apart between {} and {}: the "
                              "first of them stops too near where the last does.",
                              shadows.maps, shadows.first_ends, shadows.farthest)};
    }
  }
  return ends;
}

std::uint32_t edge_pixels(float soft, float pixel) {
  // Each written as "not (valid)", so that a NaN is refused as well.
  if (!(soft >= 0.0F && std::isfinite(soft))) {
    throw Error{std::format("A shadow's edge cannot be {} metres wide.", soft)};
  }
  if (!(pixel > 0.0F && std::isfinite(pixel))) {
    throw Error{std::format("A shadow map's pixels cannot be {} metres across.", pixel)};
  }
  for (std::uint32_t edge = narrowest_edge; edge < widest_edge; edge += 2) {
    if (static_cast<float>(edge) * pixel >= soft) {
      return edge;
    }
  }
  return widest_edge;
}

std::vector<Cascade> cascades(const View &view, const Shadows &shadows, glm::vec3 towards_sun,
                              std::uint32_t pixels) {
  std::vector<Cascade> result;
  float from = shadows.nearest;
  for (const float to : cascade_ends(shadows)) {
    const SunView sun = sun_view(ball_round(view, from, to), towards_sun, pixels, shadows.casters);
    result.push_back(
        {.from = from, .to = to, .sun = sun, .edge = edge_pixels(shadows.soft, sun.pixel)});
    // The next starts this much before this one stops, and never nearer
    // than the nearest shadow there is.
    from = std::max(shadows.nearest, to * (1.0F - shadows.overlap));
  }
  return result;
}

FrameConstants shadowed(FrameConstants constants, glm::vec3 ahead, std::span<const Cascade> maps,
                        std::uint32_t pixels) {
  if (maps.empty() || maps.size() > most_cascades) {
    throw Error{std::format("A frame's shadows are in 1 to {} maps; it was given {}.",
                            most_cascades, maps.size())};
  }
  // In doubles: the length of a direction of floats squares them on the
  // way, and the square of a very short or very long one is not a float.
  const glm::dvec3 given{ahead};
  const double length = glm::length(given);
  if (!(length > 0.0) || !std::isfinite(length)) {
    throw Error{"Shadows need to know which way the camera looks."};
  }
  // A place's distance ahead of the eye is how far it is from the eye along
  // the way the camera looks: (place - eye) . ahead, which is place . ahead
  // less a number that is the same for every place.
  const glm::vec3 along{given / length};
  constants.ahead = {along, -glm::dot(along, glm::vec3{constants.eye})};
  for (std::size_t map = 0; map < maps.size(); ++map) {
    const auto which = static_cast<int>(map);
    constants.world_to_map.at(map) = maps[map].sun.world_to_map;
    constants.map_pixel[which] = maps[map].sun.pixel;
    constants.map_from[which] = maps[map].from;
    constants.map_to[which] = maps[map].to;
    const std::uint32_t edge = maps[map].edge;
    if (edge < narrowest_edge || edge > widest_edge || edge % 2 == 0) {
      throw Error{std::format("A shadow's edge is {}, {} or {} of its map's pixels wide; one "
                              "was given {}.",
                              narrowest_edge, narrowest_edge + 2, widest_edge, edge)};
    }
    constants.map_edge[which] = static_cast<float>(edge);
  }
  const float farthest = maps.back().to;
  constants.shadow = {static_cast<float>(maps.size()), static_cast<float>(pixels),
                      shadow_fade_from * farthest, farthest};
  return constants;
}

} // namespace airship::gfx
