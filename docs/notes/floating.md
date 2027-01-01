# Things that float

A box that falls, hits the water, goes under, comes back up and rides the waves: `sim::Box`, `sim::move` and `sim::share_under` in `src/sim/floating.cppm`. It is a plain box of one stuff all through, because what the game's cargo is has not been decided. Metres and kilograms.

## What pushes a box

- **Its weight.**
- **The water holding it up**: the weight of the water it has pushed aside (Archimedes).
- **The water pushing it along.** The water of a wave is itself pushed down the slope of its surface, and whatever takes its place gets the same push: the upward push times the slope. Without this a box is only dragged after the water and is always late.
- **The water slowing it.** Fast, a thing shoves water aside with a push that grows with the square of its speed (`bluntness`): this stops a crate that hits the sea. Slow, that all but vanishes, and a real thing's bobbing is settled by the waves it sends out, which a sea of set trains does not have. In their place is a steady grip (`water_slows_in`, 0.6 s).

Both kinds of slowing work on the speed *through the water*, which is what carries a floating thing along with a wave. The waves' movement fades with depth (`fade_with_depth`), so a sunk box sinks as in still water.

## Turning

The box is worked out as 64 smaller boxes, four each way. Each is asked how much of it is under water and pushed for that much at its own middle, so a box with one end deeper comes level. How much of a piece is under is measured out of the water as it slopes there, not straight up.

The sea is asked once a step, for the water over the box's middle, and taken as a flat tilted sheet across the box. That is fair for a box small beside the waves, and finding the water at a place takes a search ([waves.md](waves.md)).

## Taking a step

- **Speeds first, then places by the new speeds.** That order keeps a floating box, which is a weight on a spring, from bobbing higher every time.
- **The water's grip is reckoned by the speed at the end of the step** (a backward step). Pushed at the starting rate for a whole step, a light box deep under water would overshoot the water's speed and come out going the other way, faster each time. The grip on spinning gets the same, as a 3 by 3 matrix, because a piece far from the line of spin is gripped harder.
- **Thin, light things take shorter steps.** A step longer than a third of one bob and a thing gains height at every bob until it is thrown out of the sea. A crate bobs once or twice a second; a sheet of foam 2 cm thick over twenty times. `move` works out the quickest the box could bob and splits the step if it must, through the same water: one step for a crate, five for the foam, sixty-four at most.

## In a scene

![Four boxes: let go, two seconds on, nine, and twenty-seven](../images/sea-boxes.png)

A scene's boxes (`Setup::floats`) are kept by `demo::Afloat` (`src/demo/afloat.cppm`). No scene has any to begin with now; the picture is from when `all-together` had four.

- **Stepped by the scene's time**, a sixtieth of a second at a time, through the scene's own sea, so the Sea page's dials move the boxes too. "Move the surface" is the exception: it changes only how the sea is drawn.
- **Let go again every half minute**, which makes where a box is depend on the time and nothing else, so a note or a recording gets the same picture every time.
- **Drawn between its last two steps**, or a box stepped sixty times a second and drawn 144 times would stand and jump. That costs being one step late.

A cube between about a fifth and four fifths of water's weight floats corner up. That is real.

## What is missing

- Letting one go by hand, or from the airship.
- A splash.
- Touching anything: boxes pass through each other, the deck, islands and the sea bed.
- Air: nothing slows a falling box, and wind does not push a floating one.
- Big things. A hull as long as the waves would need the sea asked at several places.
- A spinning box's own wobble is left out on purpose: added the plain way it makes a fast spin gain speed out of nothing.
- Other shapes, and weight that is not even.

## Where it comes from

The push of a wave on a floating thing is the Froude–Krylov force; see Newman, "Marine Hydrodynamics" (MIT Press, 1977). The backward step is the backward Euler method.
