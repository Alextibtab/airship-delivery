# Waves the game can ask about

`airship.sim` holds the sea's waves as numbers: how high the water is at a place and a time, which way its surface faces there and how it is moving. It draws nothing and imports nothing that does. It is there so that a thing that falls into the sea, or floats on it, meets the same water the picture shows (issues #347 and #348).

The sea's shader works out the same sums from the same list of trains (`wave_slope` in `shaders/sea.slang`), and a test holds the two together: the sea is drawn with three trains crossing, and each pixel must be lit as the way `water_at` says the surface faces there. So far the shader only tilts the surface by them, as it does for ripples ([sea.md](sea.md)), and does not move it; and no scene sends it any yet.

![One wave's shape, and a sea of eight seen from above](../images/waves.png)

*Made by `airship.sim` itself. Top: the surface along 120 m of one train of waves 40 m long, gentle and steep, heights and lengths to the same scale. Bottom: 512 m of a sea of eight trains from straight above, pale for high water and dark for low, calm, breezy and rough.*

## One train of waves (`sim::Wave`)

A sea here is a handful of plain wave trains added up. A train is the same wave over and over, travelling one way across the whole sea, and four numbers say all there is to say about it:

| Number | What it is |
| --- | --- |
| `towards` | The way it travels, east (+X) and south (+Z) |
| `length` | From one crest to the next, in metres |
| `rise` | How far a crest rises above the middle of the wave, in metres |
| `phase` | Where in its cycle it is at the origin at the start, in radians |

Three things follow from those, each with a function:

- **How fast it goes** (`speed_of`, `period_of`). Over deep water a wave's speed is set by its length alone: the square root of gravity times the length over two pi. A 100 m wave does 12.5 m a second, a crest every 8 seconds; a 10 m wave does 4. Long waves outrun short ones, so the trains slide through each other and the sea never looks the same twice.
- **How steep it is** (`steepness_of`): the rise times two pi over the length. At 1 the crests would be points, and past 1 the surface would fold over itself. A sea's steepness is its trains' added up; kept under 1, nothing made of them can fold.
- **Where it puts the water** (`carried`). Water in a wave does not travel with it. Each bit goes round a circle the size of the rise: up and forward on a crest, down and back in a trough. So a wave moves the surface sideways as well as up and down, which crowds the water into the crests. That is why the top picture's steep wave has narrow crests and broad troughs, as real ones do, where a plain sine has both alike. These are Gerstner's waves, of 1802, and what most games that are not after a film's sea use.

One correction is built in. Because the crests are narrow, a surface made this way averages a little below the middle of its circles. The circles are lifted by that much (half the steepness times the rise, for each train), so the sea's level is the average height of its water.

## A sea (`sim::make_waves`)

`make_waves` turns a few dials into a list of trains:

| Dial | What it does |
| --- | --- |
| `seed` | Which sea: the same number gives the same trains on every machine |
| `count` | How many trains. More look less regular and cost more to add up. Eight to begin with |
| `towards`, `spread` | The way the wind drives them, as a bearing clockwise from north, and how far to either side of it a train may travel. The longest keep nearest the wind |
| `longest`, `shorter` | The longest train's length, and each next one's as a share of the one before, give or take a twentieth so that no train is a whole number of another |
| `steepness` | How steep the sea is, shared equally among the trains: 0.1 is a calm day, 0.35 a breezy one, 0.7 rough. No more than `steepest`, 0.9 |

Equal shares of steepness make the long trains the tall ones, which is roughly how a real sea's heights are spread.

The randomness is `std::mt19937`, which the standard pins down number for number. The helpers that turn its numbers into fractions are not pinned down, so that step is done by hand.

## Asking about a place (`sim::water_at`)

`carried` answers "where has the bit of water that rests *here* gone?". The game asks the other way round: "what water is over *this* place now?". Because the surface moves sideways, those are different questions, and the second has no formula.

It is found by trying. Start with the bit that rests at the place, see where the waves have put it, and correct the guess by how far off that is. The correction uses how the answer changes as the guess moves (Newton's method), which roughly doubles the number of right digits each time. Three corrections bring a rough sea within a millimetre; a dozen are allowed.

What comes back (`sim::Water`):

| | |
| --- | --- |
| `height` | Metres above the sea's own level |
| `normal` | The way the surface faces: east, up, south |
| `velocity` | How the water at the surface is moving, in metres a second: what pushes a thing that floats |

For eight trains that is a few dozen sines and cosines an answer, so the game can ask for every crate in the water on every step.

## Staying exact

A wave's place in its cycle is a distance times a few radians a metre, less a time times a few radians a second. A hundred kilometres out, or a week into a game, both are large numbers whose difference is what matters, and a `float` has no digits left for it. So the sums are done in `double`s, whatever the `float`s that go in and come out. A test asks about a place 200 km away and a moment a month on, and gets the same wave to a hundredth of a millimetre.

A shader has no doubles. So it is not sent the time at all: it is sent each train's place in its cycle, worked out here for a point near the camera (`place_in_cycle`, which gives an angle from 0 up to a whole turn), and adds only the little that changes from there to each pixel (`gfx::SeaWave::angle`, `gfx::View::sea_waves_around`). The test above is run 60 km from the middle of the world and a day after the start, and a second one draws the same sea with the angles worked out for a place 70 m to one side and gets the same picture.

## What a frame is sent (`gfx::SeaWave`)

`airship.gfx` does not know about `airship.sim`, so whoever keeps the trains hands a frame its own copy of them (`gfx::View::sea_waves`): each train's way, length and rise, and the angle above. They travel in the frame's values with everything else every draw shares (`FrameConstants::sea_waves`), at most sixteen of them (`gfx::most_sea_waves`). A train that is no wave is left out, as it is here: one with no length, no rise or no direction. That matters for more than tidiness: the shader works through every train it is sent at every pixel of the sea, so a sea of sixteen trains that rise nothing would cost what sixteen waves do.

A train too short for the pixels to show is not drawn, for the reason a ripple is not ([sea.md](sea.md), "Ripples"), but how much of it to leave out is worked out and not guessed. A pixel stands for a patch of sea, and what it should show is the patch's average. A train is one sine, and a sine averaged over a patch is the same sine made smaller, by an amount that depends only on how far through its cycle the train goes from one side of the patch to the other. So each train is drawn at that share of its size. With the patch one pixel in spread that is three quarters when it is eight pixels long, a third at four, nothing at two; the sea comes with four pixels of spread, which makes it three quarters at 32 pixels long ([sea.md](sea.md), "Small on the screen", says why). The measure is taken along the train's own way. Far off, a patch is a sliver many times longer than it is wide, pointing away from the camera, and a train whose crests lie along the sliver is still drawn where one whose crests cross it has long gone.

What is left out makes the sea rougher there instead. A wave's slope is its steepness times a sine, so the mean of its square, which is what roughness is made of, is half the steepness squared.

The same share decides how much of a train moves the surface ([sea.md](sea.md), "Waves"), so that a train stops lifting the water just where it stops being drawn on it. There it is worked out from the camera's height and the distance, for a flat sea, since what moves the surface is a corner of a triangle and has no pixels of its own.

Fading every train by the long side of the patch, as ripples are, was tried first. It was steady too, but with the camera tilting it left the middle distance a little less so: from one frame to the next, with the tilt taken out, the water there changed by 0.08 levels of 255 on average, against 0.05 this way and 0.02 for a sea with no waves.

## What is missing

- **Shores.** The trains do not know about land: they pass through an island as if it were not there, at full height.
- **Weather.** A sea is one list of trains for good. Changing the wind means blending from one list to another, which is not written.
- **Breaking.** The surface never folds or throws spray, however steep.
- **Floating** is its own note ([floating.md](floating.md)): a box that asks `water_at` where the sea is at every step.

## Where it comes from

Gerstner's wave is set out for graphics in Fournier and Reeves, "A Simple Model of Ocean Waves" (SIGGRAPH 1986), and in Tessendorf's course notes, "Simulating Ocean Water" (SIGGRAPH 2001), which also gives deep water's link between length and speed. Summing a few of them, with their steepness kept under 1 so that nothing folds, is Finch's "Effective Water Simulation from Physical Models" (GPU Gems, 2004, chapter 1).
