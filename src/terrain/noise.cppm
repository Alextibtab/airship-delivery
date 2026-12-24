export module airship.terrain:noise;

import std;
import glm;

export namespace airship::terrain {

// Two whole numbers and a seed scrambled into one: the same answer on every
// machine and in every run, and nothing alike for neighbouring numbers. It
// is where all the randomness of the ground comes from, so that a seed
// always gives the same ground.
[[nodiscard]] std::uint32_t scrambled(std::int32_t x, std::int32_t y, std::uint32_t seed);

// Smooth noise: a number from -1 to 1 for every place, which changes
// gently from place to place, with one bump or hollow about every unit
// along each way. It is 0 at every place whose numbers are whole.
//
// This is gradient noise (Perlin's): each whole-numbered corner is given a
// direction at random, a place takes from each of the four corners round it
// how far along that corner's direction it lies, and the four are blended.
//
// Any place may be asked for, but far out there is little to be had. Past
// about eight million a float has no fraction left, so a coordinate there is
// always a whole number, and where both are the noise is 0. The corners are
// numbered with 32 bits, so further out the numbers wrap round and the
// corners repeat. A place with a coordinate that is infinite or not a number
// gives 0.
[[nodiscard]] float noise_at(glm::vec2 place, std::uint32_t seed);

// How several noises are laid over each other (layered_noise).
struct Layers {
  // How many. Each is finer than the last. Each layer multiplies the place
  // by `finer` once more, so with 2 a place about one unit out is past the
  // last fraction a float has (noise_at) after about two dozen layers, and
  // more add nothing new.
  int count = 5;
  // How many times finer each is than the one before,
  float finer = 2.0F;
  // and how many times as strong: less than 1, so that the fine ones only
  // roughen what the coarse ones shape.
  float weaker = 0.5F;
};

// Several noises added up, each finer and weaker than the last ("fractal
// Brownian motion"): big shapes with smaller shapes on them, as ground has.
// From -1 to 1, whatever the layers. Throws std::invalid_argument if there
// is no layer, or `finer` or `weaker` is not more than nothing.
[[nodiscard]] float layered_noise(glm::vec2 place, std::uint32_t seed, const Layers &layers = {});

// The same, with each layer folded at its middle before it is added, so
// that where a layer crosses nothing there is a sharp crest: lines of
// ridges with smooth hollows between, as hills have. From 0 (the hollows)
// to 1 (a crest of every layer at once).
[[nodiscard]] float ridged_noise(glm::vec2 place, std::uint32_t seed, const Layers &layers = {});

} // namespace airship::terrain
