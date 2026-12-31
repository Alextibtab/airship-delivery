#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.demo;
import airship.sim;

using namespace airship;
using Catch::Approx;

namespace {

// A crate let go from 5 m over the sea and a raft set down on it, each let
// go again every ten seconds.
std::vector<demo::Floating> two_boxes() {
  sim::Box crate{.size = glm::vec3{1.0F}, .mass = 400.0F, .at = {0.0F, 5.0F, 0.0F}};
  crate.turned = glm::angleAxis(glm::radians(20.0F), glm::normalize(glm::vec3{1.0F, 0.2F, 0.5F}));
  crate.spin = {0.3F, 0.0F, 0.8F};
  const sim::Box raft{.size = {2.0F, 0.4F, 2.0F}, .mass = 400.0F, .at = {6.0F, 0.3F, 2.0F}};
  return {{.item = 3, .box = crate, .again_every = 10.0F},
          {.item = 4, .box = raft, .again_every = 10.0F}};
}

// A sea with waves on it.
std::vector<sim::Wave> some_sea() {
  return sim::make_waves({.seed = 3, .count = 6});
}

bool same(const sim::Box &one, const sim::Box &other) {
  return one.at == other.at && one.velocity == other.velocity && one.spin == other.spin &&
         one.turned.w == other.turned.w && one.turned.x == other.turned.x &&
         one.turned.y == other.turned.y && one.turned.z == other.turned.z;
}

glm::vec3 place_in(const glm::mat4 &placement) {
  return glm::vec3{placement[3]};
}

} // namespace

TEST_CASE("Before any time has passed a scene's boxes are as they were made", "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  demo::Afloat afloat{made};
  REQUIRE(afloat.size() == 2);
  CHECK(afloat.item(0) == 3);
  CHECK(afloat.item(1) == 4);
  const std::vector<sim::Wave> sea = some_sea();
  afloat.move_to(0.0, sea, 0.0F);
  CHECK(afloat.steps_taken() == 0);
  for (std::size_t which = 0; which < 2; ++which) {
    CHECK(same(afloat.box(which), made[which].box));
    CHECK(afloat.placement(which) == demo::placement_of(made[which].box));
  }
}

TEST_CASE("A box is drawn its own size, turned as it is, where it is", "[demo][afloat]") {
  sim::Box box{.size = {2.0F, 0.5F, 4.0F}, .mass = 1.0F, .at = {10.0F, 20.0F, 30.0F}};
  // A quarter turn about the upright: its long side, which lay north and
  // south, lies east and west.
  box.turned = glm::angleAxis(glm::radians(90.0F), glm::vec3{0.0F, 1.0F, 0.0F});
  const glm::mat4 placement = demo::placement_of(box);
  // The cube it is drawn as is a metre across about its middle: its
  // corners are half a metre out each way.
  const glm::vec3 corner{placement * glm::vec4{0.5F, 0.5F, 0.5F, 1.0F}};
  CHECK(corner.x == Approx(10.0 + 2.0));
  CHECK(corner.y == Approx(20.0 + 0.25));
  CHECK(corner.z == Approx(30.0 - 1.0));
}

TEST_CASE("Where a scene's boxes are depends on the time alone, not on the frames that got there",
          "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  const std::vector<sim::Wave> sea = some_sea();
  // In one go.
  demo::Afloat at_once{made};
  at_once.move_to(7.3, sea, -1.0F);
  // By frames of uneven lengths, some shorter than a step and some several
  // steps long.
  demo::Afloat by_frames{made};
  double now = 0.0;
  for (int frame = 0; now < 7.3; ++frame) {
    by_frames.move_to(now, sea, -1.0F);
    now += 0.003 + 0.011 * static_cast<double>(frame % 7);
  }
  by_frames.move_to(7.3, sea, -1.0F);
  // The same steps were taken, so the answer is the same to the last digit.
  for (std::size_t which = 0; which < 2; ++which) {
    CHECK(same(by_frames.box(which), at_once.box(which)));
    CHECK(by_frames.placement(which) == at_once.placement(which));
  }
  // And it is the simulation's own answer: 438 steps of a sixtieth of a
  // second, each at its own moment of the sea.
  sim::Box crate = made[0].box;
  for (int taken = 0; taken < 438; ++taken) {
    sim::move(crate, sea, -1.0F, static_cast<double>(taken) / 60.0, 1.0F / 60.0F);
  }
  CHECK(same(at_once.box(0), crate));
  // Two boxes, 438 steps each.
  CHECK(at_once.steps_taken() == std::size_t{876});
}

TEST_CASE("When time goes back a scene's boxes start again", "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  const std::vector<sim::Wave> sea = some_sea();
  demo::Afloat fresh{made};
  fresh.move_to(2.5, sea, 0.0F);
  demo::Afloat gone_back{made};
  gone_back.move_to(8.0, sea, 0.0F);
  gone_back.move_to(2.5, sea, 0.0F);
  for (std::size_t which = 0; which < 2; ++which) {
    CHECK(same(gone_back.box(which), fresh.box(which)));
  }
  // A time that is not one counts as the start.
  gone_back.move_to(std::numeric_limits<double>::quiet_NaN(), sea, 0.0F);
  CHECK(same(gone_back.box(0), made[0].box));
  gone_back.move_to(-4.0, sea, 0.0F);
  CHECK(same(gone_back.box(0), made[0].box));
}

TEST_CASE("A box is let go again when its time is up, on the sea as it is by then",
          "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  const std::vector<sim::Wave> sea = some_sea();
  demo::Afloat afloat{made};
  // Just before its ten seconds are up the crate is in the water.
  afloat.move_to(9.9, sea, 0.0F);
  CHECK(afloat.box(0).at.y < 1.0F);
  // At ten seconds it is back where it was made.
  afloat.move_to(10.0, sea, 0.0F);
  CHECK(same(afloat.box(0), made[0].box));
  // Two seconds on it has fallen for two seconds, through the sea of twelve
  // seconds in and not the sea of two.
  afloat.move_to(12.0, sea, 0.0F);
  sim::Box crate = made[0].box;
  for (int taken = 0; taken < 120; ++taken) {
    sim::move(crate, sea, 0.0F, 10.0 + static_cast<double>(taken) / 60.0, 1.0F / 60.0F);
  }
  CHECK(same(afloat.box(0), crate));
  // And a jump from early in one round to later in the next ends where
  // going there frame by frame does: the box was let go again on the way.
  demo::Afloat jumped{made};
  jumped.move_to(1.0, sea, 0.0F);
  jumped.move_to(12.0, sea, 0.0F);
  CHECK(same(jumped.box(0), crate));
}

TEST_CASE("A jump far ahead in time costs no more than one round of steps", "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  const std::vector<sim::Wave> sea = some_sea();
  demo::Afloat afloat{made};
  // A day in.
  afloat.move_to(86400.0 + 4.0, sea, 0.0F);
  // Four seconds into a round: two boxes, 240 steps each.
  CHECK(afloat.steps_taken() == std::size_t{480});
  // A box given no time to be let go again, or one that is not a time, is
  // given the ordinary twenty seconds.
  std::vector<demo::Floating> never = two_boxes();
  never[0].again_every = 0.0F;
  never[1].again_every = std::numeric_limits<float>::quiet_NaN();
  demo::Afloat held{never};
  held.move_to(86400.0 + 4.0, sea, 0.0F);
  // Two boxes, 1200 steps each at most.
  CHECK(held.steps_taken() <= std::size_t{2400});
  // And one given an hour, or longer than any clock runs, is given the
  // longest round there is: a jump of two hours is stepped through for at
  // most that round, and not for the 216,000 steps an hour would be.
  std::vector<demo::Floating> seldom = two_boxes();
  seldom[0].again_every = 3600.0F;
  seldom[1].again_every = 1e12F;
  demo::Afloat slow{seldom};
  slow.move_to(7200.0 - 0.5, sea, 0.0F);
  const auto most = static_cast<std::size_t>(demo::longest_round) * demo::steps_a_second;
  CHECK(slow.steps_taken() > std::size_t{0});
  CHECK(slow.steps_taken() <= 2 * most);
  // Nor does a moment further off than any clock runs, which a note may
  // hold: so far that a second is less than the numbers can tell apart.
  // Each is still some way into a round, and no more than that is stepped.
  for (const double far : {1e17, 1e20, 1e30, 3.0e38, 1e300}) {
    CAPTURE(far);
    demo::Afloat late{made};
    late.move_to(far, sea, 0.0F);
    // Two boxes, a round of ten seconds each at most.
    CHECK(late.steps_taken() <= std::size_t{1200});
    // And asked again for the same moment, nothing more.
    late.move_to(far, sea, 0.0F);
    CHECK(late.steps_taken() == std::size_t{0});
  }
}

TEST_CASE("Between two steps a box is drawn between where they had it", "[demo][afloat]") {
  const std::vector<demo::Floating> made = two_boxes();
  // No sea to speak of: the crate falls freely, a little further at every
  // step.
  constexpr std::span<const sim::Wave> calm{};
  demo::Afloat afloat{made};
  afloat.move_to(30.0 / 60.0, calm, -100.0F);
  const glm::vec3 at_thirty = afloat.box(0).at;
  const glm::vec3 east_at_thirty = afloat.box(0).turned * glm::vec3{1.0F, 0.0F, 0.0F};
  afloat.move_to(31.0 / 60.0, calm, -100.0F);
  const glm::vec3 at_thirty_one = afloat.box(0).at;
  const glm::vec3 east_at_thirty_one = afloat.box(0).turned * glm::vec3{1.0F, 0.0F, 0.0F};
  REQUIRE(at_thirty.y - at_thirty_one.y > 0.05F);
  // On a step it is drawn where the step before had it: one step late.
  CHECK(glm::length(place_in(afloat.placement(0)) - at_thirty) < 1e-4F);
  // A quarter of the way to the next step, a quarter of the way along.
  afloat.move_to(31.25 / 60.0, calm, -100.0F);
  CHECK(afloat.steps_taken() == 0);
  CHECK(glm::length(place_in(afloat.placement(0)) - glm::mix(at_thirty, at_thirty_one, 0.25F)) <
        1e-4F);
  // And turned a quarter of the way from the one turn to the other: the
  // way its own east side points has gone a quarter as far.
  const glm::vec3 east_now = glm::normalize(glm::vec3{afloat.placement(0)[0]});
  const float turned_so_far = glm::length(east_now - east_at_thirty);
  const float turned_in_a_step = glm::length(east_at_thirty_one - east_at_thirty);
  REQUIRE(turned_in_a_step > 1e-3F);
  CHECK(turned_so_far == Approx(0.25 * static_cast<double>(turned_in_a_step)).epsilon(0.05));
  // Frame by frame at 144 a second it never stands still and never jumps:
  // each frame it is further down, by about a frame's worth.
  float before = place_in(afloat.placement(0)).y;
  for (int frame = 1; frame <= 60; ++frame) {
    afloat.move_to(31.25 / 60.0 + static_cast<double>(frame) / 144.0, calm, -100.0F);
    const float now = place_in(afloat.placement(0)).y;
    // It is falling at 5 to 9 m a second here: 3.5 to 6.5 cm a frame.
    CAPTURE(frame, before - now);
    CHECK(before - now > 0.03F);
    CHECK(before - now < 0.07F);
    before = now;
  }
}
