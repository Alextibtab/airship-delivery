#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

import std;
import glm;
import airship.sim;

using namespace airship;
using Catch::Approx;

namespace {

// The flight after `seconds` of the controls held, a sixtieth at a time.
sim::Flight flown(sim::Flight flight, const sim::FlightControls &controls, float seconds,
                  const sim::FlightSettings &settings = {}) {
  const int steps = static_cast<int>(std::round(seconds * 60.0F));
  for (int step = 0; step < steps; ++step) {
    sim::fly(flight, controls, 1.0F / 60.0F, settings);
  }
  return flight;
}

} // namespace

TEST_CASE("A bearing is clockwise from north, and north is -Z", "[sim][flight]") {
  CHECK(glm::distance(sim::ahead_of({.heading = 0.0F}), glm::vec3{0.0F, 0.0F, -1.0F}) < 1e-6F);
  CHECK(glm::distance(sim::ahead_of({.heading = glm::half_pi<float>()}),
                      glm::vec3{1.0F, 0.0F, 0.0F}) < 1e-6F);
  CHECK(glm::distance(sim::ahead_of({.heading = glm::pi<float>()}), glm::vec3{0.0F, 0.0F, 1.0F}) <
        1e-6F);
}

TEST_CASE("With the throttle open an airship gathers way to its top speed", "[sim][flight]") {
  const sim::FlightSettings settings;
  const sim::Flight start{.at = {0.0F, 100.0F, 0.0F}};
  // After the time its speed takes, all but 1/e of the way there.
  const sim::Flight soon = flown(start, {.throttle = 1.0F}, settings.speed_takes);
  CHECK(soon.speed == Approx(settings.top_speed * (1.0F - std::exp(-1.0F))).epsilon(0.01));
  // After a minute, there, and it has gone north and nowhere else.
  const sim::Flight later = flown(start, {.throttle = 1.0F}, 60.0F);
  CHECK(later.speed == Approx(settings.top_speed).epsilon(0.001));
  CHECK(later.at.z < -2000.0F);
  CHECK(later.at.x == Approx(0.0F).margin(1e-3));
  CHECK(later.at.y == 100.0F);
  CHECK(later.heading == 0.0F);
  // Half throttle is half the speed; astern is slower, and backwards.
  CHECK(flown(start, {.throttle = 0.5F}, 60.0F).speed ==
        Approx(0.5F * settings.top_speed).epsilon(0.001));
  const sim::Flight astern = flown(start, {.throttle = -1.0F}, 60.0F);
  CHECK(astern.speed == Approx(-settings.astern).epsilon(0.001));
  CHECK(astern.at.z > 0.0F);
  // A throttle past its stop is at its stop.
  CHECK(flown(start, {.throttle = 5.0F}, 60.0F).speed == Approx(later.speed));
}

TEST_CASE("Left alone an airship loses its way and stops", "[sim][flight]") {
  const sim::Flight going{
      .at = {0.0F, 100.0F, 0.0F}, .speed = 40.0F, .turning = 0.2F, .climbing = 5.0F};
  const sim::Flight left = flown(going, {}, 60.0F);
  CHECK(left.speed == Approx(0.0F).margin(0.01));
  CHECK(left.turning == Approx(0.0F).margin(1e-4));
  CHECK(left.climbing == Approx(0.0F).margin(1e-4));
  // Nothing happens in no time, or in less.
  sim::Flight still = going;
  sim::fly(still, {.throttle = 1.0F}, 0.0F);
  sim::fly(still, {.throttle = 1.0F}, -1.0F);
  CHECK(still.at == going.at);
  CHECK(still.speed == going.speed);
}

TEST_CASE("The helm turns an airship to starboard, harder the faster it goes", "[sim][flight]") {
  const sim::FlightSettings settings;
  const sim::Flight start{.at = {0.0F, 100.0F, 0.0F}};
  // At rest it turns at the share it keeps there, clockwise.
  const sim::Flight at_rest = flown(start, {.helm = 1.0F}, 20.0F);
  CHECK(at_rest.turning == Approx(settings.turn * settings.turn_at_rest).epsilon(0.001));
  CHECK(at_rest.heading > 0.0F);
  CHECK(at_rest.at == start.at);
  // At top speed, at its full rate; and to port the other way.
  const sim::Flight fast = flown(start, {.throttle = 1.0F, .helm = 1.0F}, 60.0F);
  CHECK(fast.turning == Approx(settings.turn).epsilon(0.001));
  CHECK(flown(start, {.throttle = 1.0F, .helm = -1.0F}, 60.0F).turning ==
        Approx(-settings.turn).epsilon(0.001));
  // A bearing stays within half a turn of north however long it turns.
  CHECK(std::abs(fast.heading) <= glm::pi<float>());
  // It goes round a circle: after a whole turn at a steady rate it is back
  // where it was a whole turn before.
  const float round = glm::two_pi<float>() / settings.turn;
  const sim::Flight once_more = flown(fast, {.throttle = 1.0F, .helm = 1.0F}, round);
  CHECK(glm::distance(once_more.at, fast.at) < 5.0F);
}

TEST_CASE("An airship climbs and sinks between its floor and its ceiling", "[sim][flight]") {
  const sim::FlightSettings settings{.lowest = 50.0F, .highest = 200.0F};
  const sim::Flight start{.at = {0.0F, 100.0F, 0.0F}};
  const sim::Flight up = flown(start, {.lift = 1.0F}, 5.0F, settings);
  CHECK(up.at.y > 120.0F);
  CHECK(up.climbing == Approx(settings.climb).epsilon(0.05));
  // Held up for a minute it is at its ceiling and no longer climbing, and
  // comes down from there at once when asked.
  const sim::Flight top = flown(start, {.lift = 1.0F}, 60.0F, settings);
  CHECK(top.at.y == 200.0F);
  CHECK(top.climbing == 0.0F);
  CHECK(flown(top, {.lift = -1.0F}, 1.0F, settings).at.y < 200.0F);
  const sim::Flight bottom = flown(start, {.lift = -1.0F}, 60.0F, settings);
  CHECK(bottom.at.y == 50.0F);
  CHECK(bottom.climbing == 0.0F);
}

TEST_CASE("A flight comes out the same in long steps as in short ones", "[sim][flight]") {
  const sim::Flight start{.at = {0.0F, 100.0F, 0.0F}};
  const sim::FlightControls controls{.throttle = 1.0F, .helm = 0.4F, .lift = 0.3F};
  sim::Flight coarse = start;
  for (int step = 0; step < 300; ++step) {
    sim::fly(coarse, controls, 1.0F / 30.0F);
  }
  const sim::Flight fine = flown(start, controls, 10.0F);
  // The speed and the climb are exactly what the time makes them, whatever
  // the steps. The turning goes by the speed at each step, and the place is
  // a sum of steps, so those differ a little.
  CHECK(coarse.speed == Approx(fine.speed).epsilon(1e-4));
  CHECK(coarse.climbing == Approx(fine.climbing).epsilon(1e-4));
  CHECK(coarse.turning == Approx(fine.turning).epsilon(1e-3));
  CHECK(glm::distance(coarse.at, fine.at) < 1.0F);
  CHECK(coarse.heading == Approx(fine.heading).margin(0.005));
}

TEST_CASE("A model is put where the flight is, nose to its heading", "[sim][flight]") {
  const sim::Flight flight{.at = {10.0F, 200.0F, -30.0F}, .heading = glm::half_pi<float>()};
  const glm::mat4 placement = sim::placement_of(flight);
  // Its origin is the flight's place, and its nose (-Z) points east.
  CHECK(glm::distance(glm::vec3{placement[3]}, flight.at) < 1e-5F);
  const glm::vec3 nose{placement * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}};
  CHECK(glm::distance(nose, sim::ahead_of(flight)) < 1e-5F);
  // Level and steady, it is upright.
  CHECK(glm::distance(glm::vec3{placement[1]}, glm::vec3{0.0F, 1.0F, 0.0F}) < 1e-6F);

  // Turning to starboard it leans that way: its starboard side (+X) drops.
  sim::Flight turning = flight;
  turning.heading = 0.0F;
  turning.turning = sim::FlightSettings{}.turn;
  const glm::vec3 starboard{sim::placement_of(turning) * glm::vec4{1.0F, 0.0F, 0.0F, 0.0F}};
  CHECK(starboard.y < -0.1F);
  // Climbing, its nose lifts.
  sim::Flight climbing = flight;
  climbing.climbing = sim::FlightSettings{}.climb;
  const glm::vec3 lifted{sim::placement_of(climbing) * glm::vec4{0.0F, 0.0F, -1.0F, 0.0F}};
  CHECK(lifted.y > 0.1F);
}

TEST_CASE("Asked for more than its top speed an airship goes faster and steers no worse",
          "[sim][flight]") {
  const sim::FlightSettings settings;
  // At its top speed, helm hard over, with and without four times the
  // speed asked for: a moment later it is turning at least as fast with.
  sim::Flight plain{.speed = settings.top_speed};
  sim::Flight boosted = plain;
  for (int step = 0; step < 30; ++step) {
    sim::fly(plain, {.throttle = 1.0F, .helm = 1.0F}, 1.0F / 60.0F, settings);
    sim::fly(boosted, {.throttle = 1.0F, .helm = 1.0F, .boost = 4.0F}, 1.0F / 60.0F, settings);
  }
  CHECK(boosted.turning >= plain.turning);
  CHECK(boosted.speed > plain.speed);
  // Given time it makes four times its top speed, and no more astern than
  // before.
  for (int step = 0; step < 60 * 60; ++step) {
    sim::fly(boosted, {.throttle = 1.0F, .boost = 4.0F}, 1.0F / 60.0F, settings);
  }
  CHECK(boosted.speed == Approx(4.0F * settings.top_speed).epsilon(0.01));
  sim::Flight astern;
  for (int step = 0; step < 60 * 60; ++step) {
    sim::fly(astern, {.throttle = -1.0F, .boost = 4.0F}, 1.0F / 60.0F, settings);
  }
  CHECK(astern.speed == Approx(-settings.astern).epsilon(0.01));
}
