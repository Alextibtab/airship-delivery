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

} // namespace airship::gfx
