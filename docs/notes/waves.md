# Waves the game can ask about

`airship.sim` holds the sea's waves as numbers: how high the water is at a place and a time, which way its surface faces and how it is moving. It is there so that a thing that falls into the sea meets the same water the picture shows.

The sea's shader works out the same sums from the same list of trains (`wave_slope` in `shaders/sea.slang`), and a test holds the two together.

![One wave's shape, and a sea of eight seen from above](../images/waves.png)

## One train (`sim::Wave`)

A sea is a handful of wave trains added up. A train is the same wave over and over, travelling one way: `towards`, `length` (crest to crest), `rise` (crest above the middle) and `phase`.

- **Speed** (`speed_of`, `period_of`): over deep water it is set by the length alone. A 100 m wave does 12.5 m a second. Long waves outrun short ones, so the sea never looks the same twice.
- **Steepness** (`steepness_of`): the rise times two pi over the length. Past 1 the surface would fold over itself. A sea's steepness is its trains' added up, and is kept under 1.
- **Where it puts the water** (`carried`): each bit of water goes round a circle the size of the rise, so a wave moves the surface sideways as well as up and down, which crowds water into the crests. These are Gerstner's waves: narrow crests, broad troughs.

Because the crests are narrow, such a surface averages a little below the middle of its circles. The circles are lifted by that much, so the sea's level is the average height of its water.

## A sea (`sim::make_waves`)

| Dial | What it does |
| --- | --- |
| `seed` | Which sea: the same trains on every machine |
| `count` | How many trains. Eight to begin with; the scenes ask for sixteen, the most a frame has room for |
| `towards`, `spread` | The way the wind drives them, and how far to either side a train may travel. The longest keep nearest the wind |
| `longest`, `shorter` | The longest train's length, and each next one's as a share of the one before |
| `steepness` | Shared equally among the trains: 0.1 calm, 0.35 breezy, 0.7 rough. At most `steepest`, 0.9 |

The randomness is `std::mt19937`, which the standard pins down number for number. The helpers that turn its numbers into fractions are not pinned down, so that step is done by hand.

## Asking about a place (`sim::water_at`)

`carried` answers "where has the water that rests *here* gone?". The game asks the other way round, "what water is over *this* place now?", and because the surface moves sideways that has no formula. It is found by Newton's method: three corrections bring a rough sea within a millimetre, and a dozen are allowed. What comes back (`sim::Water`) is the `height`, the `normal` and the `velocity` of the water at the surface.

## Staying exact

A wave's place in its cycle is the difference of two large numbers far from the origin or long into a game, and a `float` has no digits left for it. So the sums are done in `double`s.

A shader has no doubles, so it is not sent the time. It is sent each train's place in its cycle at a point near the camera (`place_in_cycle`, `gfx::SeaWave::angle`, `gfx::View::sea_waves_around`) and adds only what changes from there to each pixel.

## What a frame is sent (`gfx::SeaWave`)

`airship.gfx` does not know `airship.sim`, so whoever keeps the trains hands a frame its own copy (`gfx::View::sea_waves`, `demo::waves_drawn`), at most sixteen (`gfx::most_sea_waves`). A train with no length, rise or direction is left out, because the shader works through every train at every pixel of the sea.

**A train too short for the pixels is faded by a sum, not a guess.** A pixel stands for a patch of sea and should show its average, and a sine averaged over a patch is the same sine made smaller, by an amount that depends only on how far through its cycle the train goes across the patch. So each train is drawn at that share: three quarters when it is eight pixels long, nothing at two. The measure is taken along the train's own way, since far off a patch is a sliver pointing away from the camera. What is left out makes the sea rougher there instead. The same share decides how much of a train moves the surface.

Fading every train by the long side of the patch, as ripples are, was tried first and was less steady under a tilting camera.

## What is missing

- **Shores.** The trains pass through an island as if it were not there.
- **Weather.** A sea is one list of trains for good.
- **Breaking.** The surface never folds or throws spray.

## Where it comes from

Fournier and Reeves, "A Simple Model of Ocean Waves" (SIGGRAPH 1986); Tessendorf, "Simulating Ocean Water" (SIGGRAPH 2001); Finch, "Effective Water Simulation from Physical Models" (GPU Gems, 2004).
