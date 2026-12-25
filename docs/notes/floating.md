# Things that float

The sea is something the game can ask about ([waves.md](waves.md)). This is the first thing that asks: a box that falls, hits the water, goes under, comes back up and rides the waves (`sim::Box`, `sim::move` and `sim::share_under` in `src/sim/floating.cppm`). Nothing draws one yet; this note is about the sums.

It is a plain box, the same stuff all through, because what the game's cargo is has not been decided. Lengths are metres, weights kilograms, and a cubic metre of water weighs a thousand of them.

## What pushes a box

Four things, added up at every step.

- **Its weight**, straight down, 9.81 newtons for every kilogram.
- **The water holding it up.** Whatever is under water is pushed up with the weight of the water it has pushed aside (Archimedes' rule). A box of 400 kg sinks until it has pushed aside 400 kg of water, 0.4 cubic metres, and stops there.
- **The water pushing it along.** The water of a wave is not still: it is being pushed, down the slope of its own surface, and that push is what makes it go round as the wave passes. Whatever has taken some water's place gets exactly the push that water would have had. So on sloping water a box is pushed sideways as well as up, by its upward push times the slope. Without this a box would only be dragged round after the water, and always be late; with it a raft on a long swell stays within 15 cm a second of the water's own speed.
- **The water slowing it.** Two parts. Moving fast, a thing has to shove the water in front of it aside, which takes a push that grows with the *square* of its speed: half the water's weight, times the area of its front, times the speed squared, times a number for its shape (`bluntness`, 1 for a box). This is what stops a crate that hits the sea. Moving slowly that push all but vanishes, and a real thing's bobbing is settled mostly by the rings of waves it sends out. A sea made of a few set trains has no rings, so in their place there is a steady grip: a thing as heavy as the water it has pushed aside loses about two thirds of its speed through the water in `water_slows_in` seconds, 0.6.

Both kinds of slowing work on how fast the box moves *through the water*, not over the ground, and that is what carries a floating thing along with a wave.

## Turning

A push through a thing's middle moves it. A push to one side of the middle turns it as well, and how hard it turns is the push times how far to the side it is: a *twist*. (In the code that is a cross product, `glm::cross(from_middle, push)`: a way of multiplying two directions that gives the line to turn about, as long as the turn is strong.)

To know where the water pushes, the box is worked out as 64 smaller boxes, four each way. Each is asked how much of it is under water and pushed for that much, at its own middle. A box with one end deeper than the other is pushed harder at that end, and comes level.

How fast a twist turns a thing depends on how its weight is spread: weight far from the line it turns about is hard to swing round. For a box that is a twelfth of its weight times the squares of the two sides that swing. The way the box is turned is kept as a quaternion, as the camera's is ([maths.md](maths.md)), and each step turns it a little further about the line it is spinning round.

The sea is asked only once a step, for the water over the box's middle, and taken to be a flat tilted sheet across the box. That is fair for a box small beside the waves, and it matters: finding the water at a place takes a search ([waves.md](waves.md), "Asking about a place").

## Taking a step

The game moves things on a sixtieth of a second at a time. Each step works out the pushes, changes the speeds, and then moves the box by the *new* speeds. That order is what keeps a floating box, which is a weight on a spring, from bobbing a little higher every time.

The water's grip needs one more care. A light box deep under water is gripped so hard that, pushed at the starting rate for a whole step, it would overshoot the water's speed and come out going the other way, faster each time. So the grip is reckoned by the speed the box will have at the *end* of the step (a "backward" step), which comes to making the whole change of speed a little smaller. It can never overshoot, and the speed at which a sinking box stops speeding up comes out exactly as the sums by hand say.

## What it gets right

Tests in `tests/sim/floating.test.cpp` hold it to these, worked out by hand and not read off the code:

- Clear of the sea a box falls as anything does.
- At rest on a calm sea a raft 2 m square weighing 400 kg sits 10 cm deep, at any sea level.
- A cubic metre weighing a tonne and a half sinks at 1.88 m a second, where the water's two kinds of slowing are even with the half tonne pulling it down.
- A tipped raft comes level, and rocks once in about two thirds of a second, within a tenth of what a raft that size should.
- On a swell 60 m long and 3 m high a raft stays at the water's own height to 5 cm, faces the way the water faces, moves as the water moves, and is not swept away.
- A block of foam a fiftieth of water's weight does not bounce out of the sea, which is what a step this long is worst at.

And measured, not tested: a cubic metre crate of 400 kg dropped from 30 m hits the sea 2.5 seconds later at 24 m a second, goes 1.2 m under, comes back 0.3 m out, and ends floating with a corner up. That last is real: a cube between about a fifth and four fifths of water's weight does not float flat. One of 150 kg does.

A step for one box costs about 44 millionths of a second on a sea of sixteen trains, in a build with no optimising; nearly all of it is asking the sea.

## What is missing

- **Anything to look at.** No scene has a box yet. That is the next step, and it needs the game's fixed steps to drive something in a scene for the first time.
- **A splash.** The box goes into the sea and the sea does not notice.
- **Touching anything else.** Boxes pass through each other, through islands and through the sea bed.
- **Air.** Nothing slows a box that is falling, and the wind does not push one that floats.
- **Big things.** A thing as long as the waves, such as a hull, would need the sea asked at several places and not one.
- **Other shapes, and weight that is not even.** A crate with its load at the bottom would float the right way up; these float as solid blocks do.
- **Far from the middle of the world.** A box's place is kept as the world's places are, in numbers that are good to a few millimetres 50 km out. A slow drift there would be lost.

## Where it comes from

The push of a wave on a thing floating in it, as the push the water it replaces would have had, is the Froude–Krylov force of ship theory; it and the sums for a floating body's steadiness are in Newman, "Marine Hydrodynamics" (MIT Press, 1977). The backward step is the backward Euler method of any book on solving equations of motion by steps.
