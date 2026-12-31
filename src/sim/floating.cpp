module airship.sim;

import std;
import glm;

namespace airship::sim {

namespace {

// The box is worked out as this many smaller boxes a side, 64 in all, each
// asked how much of it is under water. That is what lets one end of a box
// be deeper than the other, and so lets the water turn it. It is a rough
// picture of the box all the same: each piece is pushed at its middle, and
// a piece is reckoned to fill evenly from the corner of it deepest in the
// water to the one furthest out. With four a side a raft rocks within a tenth of the rate worked
// out by hand for one its size (a test holds it to that); with three it was
// over a tenth slow.
constexpr int pieces_a_side = 4;
constexpr int pieces = pieces_a_side * pieces_a_side * pieces_a_side;

// The most shorter steps one step is ever taken in (`move`). Enough for a
// box whose height times its share of water's weight is a hundredth of a
// millimetre, which is thinner than a sheet of paper; anything flimsier is
// not a box.
constexpr int most_shorter_steps = 64;

// A box that can be: it weighs something, has a size each way, is turned
// some way (a turn of four noughts is no turn at all, and making it one unit
// long would give numbers that are not numbers), and every number of it is
// one.
bool can_be(const Box &box) {
  const auto finite = [](glm::vec3 numbers) {
    return std::isfinite(numbers.x) && std::isfinite(numbers.y) && std::isfinite(numbers.z);
  };
  return std::isfinite(box.mass) && box.mass > 0.0F && finite(box.size) && box.size.x > 0.0F &&
         box.size.y > 0.0F && box.size.z > 0.0F && finite(box.at) && finite(box.velocity) &&
         finite(box.spin) && std::isfinite(box.turned.w) &&
         finite({box.turned.x, box.turned.y, box.turned.z}) &&
         glm::dot(box.turned, box.turned) > 0.0F;
}

// The sea round the box at one moment, as a tilted flat sheet through the
// water over the box's middle. A box is small beside the waves it rides (the
// shortest train a sea is made from is metres long), so over the box the
// water's surface is as good as flat. Asking the sea once, and not once for
// every piece, is what this saves: `water_at` has to search for its answer.
struct Sheet {
  // The water's height over the box's middle, in the world.
  float height = 0.0F;
  // How much higher the water is a metre east, and a metre south.
  glm::vec2 climbs{0.0F};
  // How the water there is moving.
  glm::vec3 velocity{0.0F};
  // Where the box's middle is over the sea: east and south.
  glm::vec2 over{0.0F};
  // How much of the water's movement, and of its push down its own slope,
  // is left as far under the surface as the box's middle is: 1 at the
  // surface, and next to nothing a wave's length down.
  float moving = 1.0F;
  float sloping = 1.0F;

  [[nodiscard]] float height_over(glm::vec3 place) const {
    return height + glm::dot(climbs, glm::vec2{place.x, place.z} - over);
  }
  // A sheet whose every number is one: a sea level, a moment or a train of
  // waves that is not a number gives one that is not, and a box moved by it
  // would be spoilt for good.
  [[nodiscard]] bool sound() const {
    return std::isfinite(height) && std::isfinite(climbs.x) && std::isfinite(climbs.y) &&
           std::isfinite(velocity.x) && std::isfinite(velocity.y) && std::isfinite(velocity.z) &&
           std::isfinite(moving) && std::isfinite(sloping);
  }
};

// A wave is the water going round in circles, and the circles shrink with
// depth: a train's are e (2.7) times smaller for every sixth of its length
// further down, so that half a length under the surface there is a
// twentieth of the movement left, and a whole length down nothing to speak
// of. This is how much is left `depth` metres down, of the water's speed
// and of its push down its own slope.
//
// `water_at` gives the surface's movement as one sum and not train by
// train, so what is left is worked out for the sea as a whole: each train's
// share that is left, weighed by how much of the surface's speed (or push)
// that train makes. For one train that is exact. For several it is right
// on the whole and not at each moment, which is near enough for a thing
// that has sunk out of sight.
void fade_with_depth(Sheet &sheet, std::span<const Wave> waves, float depth) {
  double speeds = 0.0;
  double speeds_left = 0.0;
  double pushes = 0.0;
  double pushes_left = 0.0;
  for (const Wave &wave : waves) {
    if (!std::isfinite(wave.length) || wave.length <= 0.0F || !std::isfinite(wave.rise)) {
      continue;
    }
    // How many radians of the wave there are in a metre.
    const double tightness = 2.0 * std::numbers::pi / static_cast<double>(wave.length);
    const double left = std::exp(-tightness * static_cast<double>(std::max(depth, 0.0F)));
    const double rise = std::abs(static_cast<double>(wave.rise));
    // The water of a train moves at its rise times the square root of
    // (gravity times its tightness), and is pushed by gravity times its
    // rise times its tightness. Gravity is the same for every train.
    const double speed = rise * std::sqrt(tightness);
    const double push = rise * tightness;
    speeds += speed;
    speeds_left += speed * left;
    pushes += push;
    pushes_left += push * left;
  }
  sheet.moving = speeds > 0.0 ? static_cast<float>(speeds_left / speeds) : 1.0F;
  sheet.sloping = pushes > 0.0 ? static_cast<float>(pushes_left / pushes) : 1.0F;
}

Sheet sheet_under(const Box &box, std::span<const Wave> waves, float level, double seconds) {
  const glm::vec2 over{box.at.x, box.at.z};
  const Water water = water_at(waves, over, seconds);
  // A surface that faces `normal` drops by normal.x / normal.y for every
  // metre east. A sea too steep to be one could face sideways; it is held
  // to a slope a box could still be said to float on.
  const float upward = std::max(water.normal.y, 0.2F);
  Sheet sheet{.height = level + water.height,
              .climbs = -glm::vec2{water.normal.x, water.normal.z} / upward,
              .velocity = water.velocity,
              .over = over};
  fade_with_depth(sheet, waves, sheet.height - box.at.y);
  return sheet;
}

// One of the smaller boxes: where its middle is, measured from the box's
// own middle but along the world's directions, and how much of it is under
// the water, 0 to 1.
struct Piece {
  glm::vec3 from_middle{0.0F};
  float under = 0.0F;
};

std::array<Piece, pieces> pieces_of(const Box &box, const Sheet &sheet) {
  // The box's three sides as directions in the world. (The way a box is
  // turned is four numbers that should be one long together; made one long
  // here, a box handed over with them a little off is still a box.)
  const glm::mat3 sides = glm::mat3_cast(glm::normalize(box.turned));
  const glm::vec3 piece_size = box.size / static_cast<float>(pieces_a_side);
  // How far a piece reaches out of the water, from its deepest corner to
  // the one furthest out, however it is turned and however the water
  // slopes. A step along `out` is a step further out of the water by its
  // length: straight up on a level sea, and leaning downhill on a sloping
  // one, since a metre downhill is as good as some height. Each side of
  // the piece adds as much as it points along that. (Measured straight up
  // instead, a raft lying along the slope of a wave and wholly clear of it
  // would be reckoned a third under.)
  const glm::vec3 out{-sheet.climbs.x, 1.0F, -sheet.climbs.y};
  const float tall = std::abs(glm::dot(sides[0], out)) * piece_size.x +
                     std::abs(glm::dot(sides[1], out)) * piece_size.y +
                     std::abs(glm::dot(sides[2], out)) * piece_size.z;
  std::array<Piece, pieces> made;
  std::size_t next = 0;
  for (int x = 0; x < pieces_a_side; ++x) {
    for (int y = 0; y < pieces_a_side; ++y) {
      for (int z = 0; z < pieces_a_side; ++z) {
        // How many pieces from the box's middle this one's middle is: with
        // four a side, one and a half or half a piece either way.
        const float middle = 0.5F * static_cast<float>(pieces_a_side - 1);
        const glm::vec3 steps{static_cast<float>(x) - middle, static_cast<float>(y) - middle,
                              static_cast<float>(z) - middle};
        const glm::vec3 from_middle = sides * (steps * piece_size);
        const glm::vec3 place = box.at + from_middle;
        // From its deepest corner at the water (none of it under) to its
        // furthest out at the water (all of it): its middle is half of
        // `tall` from either.
        const float middle_under = sheet.height_over(place) - place.y;
        const float under = std::clamp((middle_under + 0.5F * tall) / tall, 0.0F, 1.0F);
        made[next++] = {.from_middle = from_middle, .under = under};
      }
    }
  }
  return made;
}

// Moves a box on by `step` seconds through water that lies as `sheet` says.
void move_through(Box &box, const Sheet &sheet, float step) {
  const std::array<Piece, pieces> made = pieces_of(box, sheet);
  const float piece_volume = box.size.x * box.size.y * box.size.z / static_cast<float>(pieces);
  const auto pull = static_cast<float>(gravity);

  // How fast each piece under water is moving through that water, and how
  // hard the water grips it for that: a push of `grip` for every metre a
  // second. The steady share (water_slows_in) and the share that grows with
  // speed (bluntness), which is worked out for the whole box's front and
  // shared among the pieces, since a piece in the middle has no front of its
  // own. A box's front is taken as a face of the cube of its volume.
  const float front =
      std::pow(piece_volume * static_cast<float>(pieces), 2.0F / 3.0F) / static_cast<float>(pieces);
  std::array<glm::vec3, pieces> through{};
  std::array<float, pieces> grips{};
  float grip = 0.0F;
  for (std::size_t which = 0; which < made.size(); ++which) {
    const Piece &piece = made[which];
    // A piece away from the middle of a spinning box moves with the spin as
    // well.
    const glm::vec3 moving = box.velocity + glm::cross(box.spin, piece.from_middle);
    through[which] = sheet.moving * sheet.velocity - moving;
    grips[which] =
        piece.under * (water_weight * piece_volume / water_slows_in +
                       0.5F * water_weight * bluntness * front * glm::length(through[which]));
    grip += grips[which];
  }
  // A light box deep in the water, or any box going fast, is gripped so
  // hard that pushed at this rate for a whole step it would overshoot the
  // water's own speed and come out going the other way, faster each time.
  // The cure is to reckon the grip by the speed the box will have at the
  // end of the step and not the one it has at the start (a "backward" step).
  // For a grip that would close a share x of the gap in one step that comes
  // to making the whole change of speed 1 / (1 + x) of what it was: never an
  // overshoot however hard the grip, and, unlike other ways of taming it,
  // the speed at which the pushes are even comes out exactly right.
  const float eased = 1.0F / (1.0F + grip / box.mass * step);

  // Its weight pulls at its middle and turns nothing.
  glm::vec3 force{0.0F, -box.mass * pull, 0.0F};
  // What turns it: each push, times how far to the side of the middle it is
  // made (a cross product: docs/notes/floating.md).
  glm::vec3 twist{0.0F};
  for (std::size_t which = 0; which < made.size(); ++which) {
    const Piece &piece = made[which];
    if (piece.under <= 0.0F) {
      continue;
    }
    const float pushed_aside = water_weight * piece_volume * piece.under;
    // The water holds a piece up with the weight of the water it has pushed
    // aside (Archimedes' rule). On a wave it pushes sideways as well: the
    // water of a wave is itself being pushed along, down the slope of its
    // own surface, and whatever has taken some water's place is pushed
    // exactly as that water was. Without this a box would be dragged round
    // after the water and always be late; with it, it goes round with it.
    // (Less so the deeper the box is: `fade_with_depth`.)
    glm::vec3 push =
        pushed_aside * pull *
        glm::vec3{-sheet.sloping * sheet.climbs.x, 1.0F, -sheet.sloping * sheet.climbs.y};
    // And the water pushes it towards moving as the water moves.
    push += grips[which] * through[which];
    force += push;
    twist += glm::cross(piece.from_middle, push);
  }

  // A push changes speed by the push over the weight. A twist changes spin
  // by the twist over how hard the box is to turn about that line, which
  // for a box is a twelfth of its weight times the squares of the two sides
  // that swing round. Those are the box's own lines, so the twist is turned
  // into the box's own directions, divided, and turned back.
  // Written as one table of nine numbers that turns a spin into the twist
  // it takes: the box's own three lines, each with how hard it is to turn
  // about, set in the world's directions.
  const glm::mat3 sides = glm::mat3_cast(box.turned);
  const glm::vec3 squares = box.size * box.size;
  const glm::vec3 hard_to_turn =
      box.mass / 12.0F *
      glm::vec3{squares.y + squares.z, squares.x + squares.z, squares.x + squares.y};
  const glm::mat3 own{glm::vec3{hard_to_turn.x, 0.0F, 0.0F}, glm::vec3{0.0F, hard_to_turn.y, 0.0F},
                      glm::vec3{0.0F, 0.0F, hard_to_turn.z}};
  const glm::mat3 turning_takes = sides * own * glm::transpose(sides);

  // The water's grip on a spinning box wants the same care as its grip on a
  // moving one: reckoned by the spin at the start of the step, a light box
  // spinning fast under water would be stopped and set spinning the other
  // way. The grip on turning is not one number, though: a piece far from
  // the line the box spins about is gripped harder for the same spin, so
  // the grip differs with the line. It is a table of nine numbers too (for
  // each piece, its grip times the square of how far it is from the middle,
  // less the part along the line to it), and the backward step is the same
  // sum as before with tables for numbers: the change of spin is the twist
  // over (how hard the box is to turn, and the grip for one step).
  //
  // The table is the same either side of its slant, so six sums make it:
  // three down the slant and three beside it.
  glm::vec3 down_slant{0.0F};
  glm::vec3 beside{0.0F};
  for (std::size_t which = 0; which < made.size(); ++which) {
    if (grips[which] <= 0.0F) {
      continue;
    }
    const glm::vec3 from = made[which].from_middle;
    const glm::vec3 squared = from * from;
    down_slant += grips[which] *
                  glm::vec3{squared.y + squared.z, squared.x + squared.z, squared.x + squared.y};
    beside -= grips[which] * glm::vec3{from.x * from.y, from.x * from.z, from.y * from.z};
  }
  const glm::mat3 grip_on_turning{glm::vec3{down_slant.x, beside.x, beside.y},
                                  glm::vec3{beside.x, down_slant.y, beside.z},
                                  glm::vec3{beside.y, beside.z, down_slant.z}};
  const glm::vec3 spin_change =
      glm::inverse(turning_takes + step * grip_on_turning) * (step * twist);

  // Speeds first, then places from the new speeds: the order that keeps a
  // thing on a spring (which a floating box is) from gaining height at
  // every bob.
  box.velocity += step * eased * force / box.mass;
  box.spin += spin_change;
  box.at += step * box.velocity;
  const float turning = glm::length(box.spin);
  if (turning > 1e-8F) {
    box.turned = glm::normalize(glm::angleAxis(turning * step, box.spin / turning) * box.turned);
  }
}

} // namespace

float share_under(const Box &box, std::span<const Wave> waves, float level, double seconds) {
  if (!can_be(box) || !std::isfinite(level) || !std::isfinite(seconds)) {
    return 0.0F;
  }
  const Sheet sheet = sheet_under(box, waves, level, seconds);
  if (!sheet.sound()) {
    return 0.0F;
  }
  float under = 0.0F;
  for (const Piece &piece : pieces_of(box, sheet)) {
    under += piece.under;
  }
  return under / static_cast<float>(pieces);
}

void move(Box &box, std::span<const Wave> waves, float level, double seconds, float step) {
  if (!can_be(box) || !std::isfinite(step) || step <= 0.0F || !std::isfinite(level) ||
      !std::isfinite(seconds)) {
    return;
  }
  const Sheet sheet = sheet_under(box, waves, level, seconds);
  if (!sheet.sound()) {
    return;
  }
  // A floating box is a weight on a spring: pushed under, the water pushes
  // it back. The lighter the box and the wider its bottom, the quicker it
  // bobs, and a thing stepped along in steps longer than a third of one of
  // its bobs gains height at every bob and is thrown out of the sea. A
  // crate bobs once or twice a second, and a sixtieth of a second is
  // plenty. A sheet of foam bobs twenty times a second, so its step is
  // taken in several shorter ones, each under a twelfth of a bob, through
  // the same water: the sea does not change in a sixtieth of a second, and
  // is not asked again.
  //
  // The quickest a box can bob is with its widest slice at the water. No
  // flat slice through a box is wider than this (the three faces' areas
  // squared, added, and the square root taken).
  const glm::vec3 faces{box.size.y * box.size.z, box.size.x * box.size.z, box.size.x * box.size.y};
  const float widest = glm::length(faces);
  // In radians a second: the square root of the spring's stiffness (the
  // weight of water that a metre's sinking pushes aside) over the box's
  // weight.
  const float bobs = std::sqrt(water_weight * static_cast<float>(gravity) * widest / box.mass);
  const int shorter = static_cast<int>(
      std::clamp(std::ceil(2.0F * step * bobs), 1.0F, static_cast<float>(most_shorter_steps)));
  // Worked out on a copy, and kept only if every number of it is still
  // one. A box that can be by its own numbers can still be too much for the
  // sums (sides of ten million million metres, whose volume no number here
  // can hold): that one is left as it is too, and not spoilt.
  Box moved = box;
  moved.turned = glm::normalize(moved.turned);
  for (int taken = 0; taken < shorter; ++taken) {
    move_through(moved, sheet, step / static_cast<float>(shorter));
  }
  if (can_be(moved)) {
    box = moved;
  }
}

} // namespace airship::sim
