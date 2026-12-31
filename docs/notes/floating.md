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

**Deep down the waves are not felt.** The water of a wave goes round in circles, and the circles shrink with depth: a sixth of a wave's length down they are 2.7 times smaller, half a length down a twentieth of the size, a whole length down nothing to speak of. So a box that has sunk is pushed along and carried about less and less by the waves above it, and far enough down it sinks as it would in still water. The sea gives the surface's movement as one sum, not wave by wave, so what is left at a depth is worked out for the sea as a whole (`fade_with_depth` in `src/sim/floating.cpp`): exact for one train of waves, and for several right on the whole and not at each moment.

## Turning

A push through a thing's middle moves it. A push to one side of the middle turns it as well, and how hard it turns is the push times how far to the side it is: a *twist*. (In the code that is a cross product, `glm::cross(from_middle, push)`: a way of multiplying two directions that gives the line to turn about, as long as the turn is strong.)

To know where the water pushes, the box is worked out as 64 smaller boxes, four each way. Each is asked how much of it is under water and pushed for that much, at its own middle. A box with one end deeper than the other is pushed harder at that end, and comes level. How much of a piece is under is measured out of the water as it slopes there, from the piece's deepest corner to the one furthest out, and not straight up: a raft lying along the side of a wave and just clear of it has its lower end below the water's height at its middle, and is still dry.

How fast a twist turns a thing depends on how its weight is spread: weight far from the line it turns about is hard to swing round. For a box that is a twelfth of its weight times the squares of the two sides that swing. The way the box is turned is kept as a quaternion, as the camera's is ([maths.md](maths.md)), and each step turns it a little further about the line it is spinning round.

The sea is asked only once a step, for the water over the box's middle, and taken to be a flat tilted sheet across the box. That is fair for a box small beside the waves, and it matters: finding the water at a place takes a search ([waves.md](waves.md), "Asking about a place").

## Taking a step

The game moves things on a sixtieth of a second at a time. Each step works out the pushes, changes the speeds, and then moves the box by the *new* speeds. That order is what keeps a floating box, which is a weight on a spring, from bobbing a little higher every time.

The water's grip needs one more care. A light box deep under water is gripped so hard that, pushed at the starting rate for a whole step, it would overshoot the water's speed and come out going the other way, faster each time. So the grip is reckoned by the speed the box will have at the *end* of the step (a "backward" step), which comes to making the whole change of speed a little smaller. It can never overshoot, and the speed at which a sinking box stops speeding up comes out exactly as the sums by hand say.

The grip on a *spinning* box gets the same backward step, or a block of foam spinning fast under water would be stopped and set spinning the other way in one step. The sum is the same with one difference. The grip on turning is not one number: a piece far from the line the box spins about is gripped harder for the same spin, so the grip depends on the line. Like how hard the box is to turn, it is a table of nine numbers (a 3 by 3 matrix, `glm::mat3`), and the division of the plain sum becomes `glm::inverse` of a table.

And the lightest, thinnest things need a second. The quicker a thing bobs, the shorter the steps it has to be moved in: a step longer than a third of one bob and it gains height at every bob until it is thrown out of the sea. A crate bobs once or twice a second, and a sixtieth of a second is plenty. A sheet of foam a metre square and 2 cm thick bobs over twenty times a second. So `move` works out the quickest the box could bob (from its weight and the widest slice through it) and, if a sixtieth of a second is more than a twelfth of that, takes the step in several shorter ones through the same water, without asking the sea again. A crate's step is one step; the sheet of foam's is five. Sixty-four is the most, which is enough for anything down to a sheet of paper.

## In a scene

![Four boxes in the sea scene: let go, two seconds on, nine, and twenty-seven](../images/sea-boxes.png)

*The sea scene's four boxes half a second after they are let go, then 2.4, 9 and 27 seconds on, from a camera 3 m over the water (each picture at half size). The crate and the plank go right under and come back up; the crate ends corner up, as a cube of its weight does; the raft lies flat and tilts with the water; the foam sits on top.*

The `sea` scene has four boxes out over the water in front of its camera ([scenes.md](scenes.md)): a crate of a cubic metre and 400 kg let go from 12 m, a plank let go tumbling from 6 m, a block of foam from 8 m, and a raft set down. The scenes made from it, `island` and `all-together`, have them too.

They are the first things in a scene that the simulation moves. Everything else that moves in a scene is put where a sum says it is at that moment; a box is where its last step left it. `demo::Afloat` (`src/demo/afloat.cppm`) keeps them, and three things about it are worth knowing.

- **Steps by the scene's time.** Before each frame the boxes are stepped along, a sixtieth of a second at a time, until they have caught up with the scene's clock: no steps in a short frame, several in a long one. The sea they are stepped through is the scene's sea, waves and level, so the dials on the Sea page move the boxes too. One dial is the exception: "Move the surface" changes only how the sea is drawn ([sea.md](sea.md), "Waves"). Unticked, the sea is a flat sheet and the boxes still rise and sink with the waves, over it and into it, because the water the simulation knows of has not changed.
- **Let go again every half minute.** A fall into the sea is over in seconds, and this lets it be watched again. It also makes where a box is depend on the time and nothing else: a note or a recording that says "40 seconds in" gets the same picture every time, and a jump in time costs at most one round of steps. If time goes back, the boxes start their round again.
- **Drawn between steps.** A frame rarely falls on a step. A box stepped sixty times a second and drawn a hundred and forty-four times would stand still for a frame or two and then jump. So it is drawn between where its last two steps had it, as far along as the frame's moment is between them, which costs being one step late.

The boxes fall through the deck and through each other, and the sea does not splash: see below.

## What it gets right

Tests in `tests/sim/floating.test.cpp` hold it to these, worked out by hand and not read off the code:

- Clear of the sea a box falls as anything does.
- At rest on a calm sea a raft 2 m square weighing 400 kg sits 10 cm deep, at any sea level.
- A cubic metre weighing a tonne and a half sinks at 1.88 m a second, where the water's two kinds of slowing are even with the half tonne pulling it down.
- A tipped raft comes level, and rocks once in about two thirds of a second, within a tenth of what a raft that size should.
- On a swell 60 m long and 3 m high a raft stays at the water's own height to 5 cm, faces the way the water faces, moves as the water moves, and is not swept away.
- A block of foam a fiftieth of water's weight, dropped from 2 m, hops back out by less than its own height and settles.
- A sheet of foam a metre square and 2 cm thick floats as a crate does. Moved a sixtieth of a second at a time and no shorter, it would be thrown out of the sea.
- A cube sunk 35 m under a swell 60 m long sinks at its still-water 1.88 m a second, where near the surface the swell carried it up and down.
- A sea that cannot be (a level, a moment or a wave that is not a number) leaves a box as it was.
- A raft lying along the steepest slope of a swell is none of it under when 2 cm clear, three tenths under when pushed 3 cm in.
- A block of foam spinning sixteen times a second under water slows at every step and never spins back.
- A plank deep under water and turning slowly loses its spin at the rate the water's steady grip gives (to 0.214 of it in a second), and keeps the line it spins about, however askew to that line it lies.
- A box so big, so small or so heavy that the sums cannot hold it is left as it was.

And measured, not tested: a cubic metre crate of 400 kg dropped from 30 m hits the sea 2.5 seconds later at 24 m a second, goes 1.2 m under, comes back 0.3 m out, and ends floating with a corner up. That last is real: a cube between about a fifth and four fifths of water's weight does not float flat. One of 150 kg does.

A step for a crate costs about 52 millionths of a second on a sea of eight trains, in a build with no optimising: about 8 to ask the sea and the rest the sums for the 64 pieces. The sheet of foam, with its five shorter steps, costs about 200.

## What is missing

- **Letting one go by hand.** The sea scene's boxes are let go by the clock. Nothing yet drops one when a key is pressed, or from the airship.
- **A splash.** The box goes into the sea and the sea does not notice.
- **Touching anything else.** Boxes pass through each other, through islands and through the sea bed.
- **Air.** Nothing slows a box that is falling, and the wind does not push one that floats.
- **Big things.** A thing as long as the waves, such as a hull, would need the sea asked at several places and not one.
- **The water's own speeding up and slowing down, in the push that holds a box up.** On a wave's crest water weighs a little less and in its trough a little more. The sideways push allows for that; the upward one does not.
- **A spinning box's own wobble.** A thing spinning about a line that is not one of its own (a plank tumbling end over end and askew) is turned by its own spin as well as by what pushes it: its weight is spread differently round that line from moment to moment. That turn is left out here, so such a box keeps the line it spins about where a real one would wander. It is left out on purpose: added the plain way it makes a fast spin gain speed out of nothing, step by step, and the careful way is a sum of its own each step. It would show most on a box tumbling through the air, where nothing grips it; the sea scene's boxes are in the air for a second or two.
- **Other shapes, and weight that is not even.** A crate with its load at the bottom would float the right way up; these float as solid blocks do.
- **Far from the middle of the world.** A box's place is kept as the world's places are, in numbers that are good to a few millimetres 50 km out. A slow drift there would be lost.

## Where it comes from

The push of a wave on a thing floating in it, as the push the water it replaces would have had, is the Froude–Krylov force of ship theory; it and the sums for a floating body's steadiness are in Newman, "Marine Hydrodynamics" (MIT Press, 1977). The backward step is the backward Euler method of any book on solving equations of motion by steps.
