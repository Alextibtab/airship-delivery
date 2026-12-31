// The boxes in a scene's sea: things the simulation moves, which is new.
// Everything else that moves in a scene is put where a sum says it is at
// that moment (Setup::animate); a floating box is where its last step left
// it, and has to be stepped along (docs/notes/floating.md).
export module airship.demo:afloat;

import std;
import glm;
import airship.sim;

export namespace airship::demo {

// How many steps the simulation takes in a second: the game's fixed step is
// a sixtieth of a second, however long a frame takes to draw.
// The app's clock is made from this number (app/main.cpp), so the two
// cannot drift apart.
inline constexpr int steps_a_second = 60;

// How long a box's round is when a scene does not say, and the longest it
// may be, in seconds (Floating::again_every). A jump in time is stepped
// through for at most one round, so the longest round is the most a single
// frame can be made to work through: two minutes is 7,200 steps a box.
inline constexpr float usual_round = 20.0F;
inline constexpr float longest_round = 120.0F;

// A box in a scene's sea, and which of the scene's things is drawn as it.
struct Floating {
  // Which of Setup::content.items it is drawn as: a cube one metre across
  // about its own middle, which is stretched to the box's size and put where
  // the box is.
  std::size_t item = 0;
  // The box as it starts: where, how turned, how fast.
  sim::Box box;
  // After this many seconds the box is put back as it started and let go
  // again, and so on for as long as the scene is shown. Two reasons. A
  // crate's fall into the sea is over in a few seconds, and this lets it be
  // watched again. And it makes where a box is depend on nothing but the
  // time: a note or a recording that says "40 seconds in" gets the same
  // picture every time, for at most one round of steps. From 1 to
  // `longest_round`: a longer one is held to that, and one that is shorter
  // or not a number is `usual_round`.
  float again_every = usual_round;
};

// Where to draw a box: a cube one metre across about its own middle, made
// the box's size, turned as the box is and put where it is.
[[nodiscard]] glm::mat4 placement_of(const sim::Box &box);

// A scene's boxes as they are at one moment.
class Afloat {
public:
  Afloat() = default;
  explicit Afloat(std::span<const Floating> floats);

  // Moves every box to where it is `seconds` after the scene was shown, on
  // a sea of these waves at this level. Called before every frame. The
  // boxes are stepped along from where the last call left them; if time
  // has gone back, or a box's round has ended, that box starts again and is
  // stepped from its start. So where the boxes are depends on `seconds`
  // alone (and on a sea that has not been changed meanwhile), not on how
  // many frames it took to get there.
  void move_to(double seconds, std::span<const sim::Wave> waves, float level);

  [[nodiscard]] std::size_t size() const { return m_boxes.size(); }
  // Which of the scene's things box `which` is drawn as.
  [[nodiscard]] std::size_t item(std::size_t which) const { return m_boxes[which].made.item; }
  // Box `which` as its last step left it.
  [[nodiscard]] const sim::Box &box(std::size_t which) const { return m_boxes[which].now; }
  // Where to draw box `which` (placement_of). A frame rarely falls exactly on a step, so
  // the box is drawn between where its last two steps had it, as far along
  // as the frame's moment is between them. Without that a box stepped sixty
  // times a second and drawn a hundred and forty-four times a second would
  // stand still for one or two frames and then jump, and look jerky. The
  // price is that it is drawn one step, a sixtieth of a second, late.
  [[nodiscard]] glm::mat4 placement(std::size_t which) const;
  // How many steps the last move_to took, over all the boxes.
  [[nodiscard]] std::size_t steps_taken() const { return m_steps_taken; }

private:
  struct One {
    Floating made;
    // As the step before last left it, and the last.
    sim::Box before;
    sim::Box now;
    // When the round it is in began (Floating::again_every), in the
    // scene's seconds, and how many steps of that round it has taken. No
    // round yet: it starts at the first move, which no time before nothing
    // can be.
    double started = -1.0;
    std::int64_t steps = 0;
    // How far the moment last asked for was past the last step, towards
    // the next: 0 to 1.
    float past = 0.0F;
  };
  std::vector<One> m_boxes;
  std::size_t m_steps_taken = 0;
};

} // namespace airship::demo
