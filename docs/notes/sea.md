# The sea

The sea comes in steps, each a picture that can be judged before the next (issue #324 and those after it, and `docs/PLAN.md`, M3b). The first is a flat surface that reaches the horizon and is lit like everything else. The second is ripples on it, which tilt the way it faces and do not move it. The third is the game's own waves, drawn the same way: tilted, not yet moved. Waves that move the surface, shallows and foam come later, and are listed at the end (issue #347 keeps the order).

What it is built from: the order of work is the one Crest (Bowles, SIGGRAPH 2017 and 2019) and the sea of Atlas (GDC 2019) arrive at, simplest first; the lighting is the renderer's own ([materials.md](materials.md)).

![The sea in the sea scene](../images/sea.png)

*The `sea` scene on an RTX 4090 at 2560 by 1440, a part of each picture at its own size, as it was with no ripples: as the scene opens, with the sun low and ahead, and from 3 km up.*

That first step shows what a flat surface cannot do: the water is as smooth as glass, so the sun's highlight is one soft column where a real sea glitters, and the far sea mirrors the sky like a lake. "Ripples", below, is the cure for both.

## A surface with no edge (`gfx::SeaSurface`, `shaders/sea.slang`)

The sea has no mesh. A mesh has a size, and whatever size is chosen there is a height from which its edge shows below the horizon. The sea's shader makes four triangles instead, which meet at the place on the sea under the camera, and whose other corners are *endlessly far away*.

- **A corner endlessly far away.** A place in the world is handed to the GPU as four numbers, the last of them 1; the camera's matrix turns them into four more, and the GPU divides by the last to find the pixel ([maths.md](maths.md), "From the world to the window"). Put 0 where the 1 was and the first three stop being a place and become a direction: "as far as you like, this way". The matrix and the GPU treat such a corner like any other, and it lands on the screen where things going that way vanish to, which for a direction along the ground is a point on the horizon. Its depth is 0, the depth of nothing at all ([maths.md](maths.md), "Depth is reversed, and there is no far plane"), so the sea's last row of pixels is as far off as depths can say.
- **Four triangles cover everything.** Each has the place under the camera and two of four ways along the ground, a quarter turn apart. Whichever way the camera looks, the sea fills the picture up to the horizon and stops there.
- **The four ways are the camera's, not the compass's:** half way between ahead and right, between right and behind, and so on. They were east, south, west and north at first, and a camera facing due north and looking two degrees down or more had the west half of its sea drawn flat, dark and short of the horizon. A corner endlessly far away straight across the view is one the camera can neither see nor call behind it, and a GPU asked to cut a triangle off at the edge of the picture there gets it wrong. Set by the camera's own heading, no corner is ever across the view.
- **Each pixel's place.** The four numbers are blended across the triangle as they are and divided in the fragment shader, once a pixel: that gives the pixel's own place on the sea exactly. Dividing first and blending after would not, and could not be done at all for a corner that has no place.
- **It lies level, on a flat world.** The sky's air is worked out for a round planet ([sky.md](sky.md)), on which the horizon from 300 m up is half a degree below level. Everything in the scene stands on a flat world, though, and a sea that curved away would leave a far island hanging above the water. So the sea is flat too, its horizon is exactly level, and it covers the thin strip of the sky's own ground below that.
- **It is drawn in the scene's pass, after the scene,** with the same depth test as a mesh. An island hides the sea behind it and the sea hides what is under it, and the sea's shader runs only where nothing nearer was drawn. Its depths are kept like any others, so the clouds stop at it and smooth edges follow it as the camera moves.
- **From underneath** it is drawn as a surface facing down, lit from below. What the sea looks like from inside is not started.

## How it is lit

Like a mesh, by the same functions (`shaders/lighting.slang`), with these numbers of its own (`gfx::Sea`):

| Number | What it does |
| --- | --- |
| `level` | How high the sea lies, in metres. |
| `colour` | The colour of the water itself: of the light that goes into it, the share that comes back out. Deep sea gives back a few hundredths, most of that blue. It is what the sea looks like from straight above. |
| `roughness` | How rough the water is between its ripples. The rougher, the broader each glint of the sun and the more blurred the sky seen in it. |
| `ripples` | How steep the ripples are, as a slope: 0 is glass, 0.1 a light breeze, 0.2 a fresh one. |
| `ripple_size` | How long the largest ripple is, in metres. There are five sizes, each half the one before. |
| `ripple_towards`, `ripple_speed` | The way the ripples drift, as a bearing clockwise from north, and how fast the largest does, in metres a second. |

- **The sky in it.** Every surface mirrors more the flatter it is looked along. Water bounces a fiftieth of the light off its top seen from straight above (most things bounce a twenty-fifth, which is the lighting's `ordinary_head_on`; the sea is sent `water_head_on`) and nearly all of it at the horizon. So from an airship the sea underneath is the colour of its water, and towards the horizon it turns to the colour of the sky above the horizon. What is mirrored is the picture of the sky that lights the scene ([sky.md](sky.md), "The sky lights the scene"), blurred by the roughness.
- **The sun's highlight** is the one any shiny surface gets, where a mirror would show the sun, as broad as the roughness makes it. The picture of the sky leaves the sun's disc out, so it is not counted twice.
- **Shadows fall on it** from the sun's maps, as on the ground. The sea is not drawn into those maps: it is flat, and has nothing to shade.
- **The air in front of it** dims it and adds its own light with distance, as for everything else. The table of the air stops at its reach, so the sea beyond that is hazed as if it were that far away and no further.

## Ripples

![Ripples on the sea](../images/sea-ripples.png)

*The `sea` scene on an RTX 4090 at 2560 by 1440, a part of each picture at its own size. Top: the sun's path from the deck with no ripples and with them. Middle: from 300 m up. Bottom: from 3 km up, where no ripple is big enough to draw and all of them have become roughness.*

Ripples are small waves, too small to be worth moving the surface for. They are drawn by tilting the way the flat surface faces, pixel by pixel, which changes what each pixel mirrors: here the sun, there the sky, there the dark water. That is all the glitter of a real sea is.

- **What they are made of.** Smooth noise: a random height at every point of a grid, blended between the points, like the noise the islands are made from ([terrain.md](terrain.md)). The sea never needs the height, only the slope, and the slope of that blend has a formula, so the shader works it out in one go (`noise_slope`). Five sizes are added up, each half the length of the one before, each turned a little under a radian from the last so that the grids do not line up. All are equally steep, which makes the long ones the tall ones.
- **How they move.** Each size slides along the drift, the smaller ones slower (by the square root of their length, as short waves on real water are) and a little to one side or the other. Sizes passing through each other at different speeds is what makes the surface look alive and not like one picture being dragged.
- **Far off they become roughness.** A ripple shorter than a pixel cannot be drawn: tried, it comes out as sparkle that changes with every frame. So each size fades out as it gets small on the screen, all there at eight pixels a ripple and gone at two (how much sea a pixel covers is found from the GPU's own measure of how far the place moves between neighbouring pixels). Looked along, a pixel covers a long thin patch of sea, from 60 m up and 1 km out under a metre from side to side and 12 m from near to far, and it is the long side that counts: a ripple shorter than that is crossed in under a pixel from one row of the picture to the next. Measured by the patch's area instead, as it first was, such ripples were still drawn, as thin streaks on the far water that jumped about whenever the camera climbed, sank or tilted: compared with the settled picture of the very same view, a frame taken in the middle of a tilt differed by 1.6 levels of 255 on average over the far water and 11 at worst; by the long side it is 0.2 and 1.4. What is faded is not lost. Ripples too small to see are exactly what roughness is: a spread of tilts within one pixel. The slope that was left out is added to the roughness, squared and summed as the lighting's own formula has it, so the far sea turns from glittering to evenly rough, with a broad soft path under the sun. This is what stops it mirroring the sky like a lake: a rough surface looked along mirrors much less than a smooth one, which is why a real sea is darker than the sky it meets.
- **Tilted too far.** A ripple tilted away from a low camera would mirror the eye to a place under the sea. The sea uses the rules a mesh's bumps follow for that ([materials.md](materials.md)): the tilt is turned back until the mirrored direction just clears the surface, and a rough reflection that would dip below it is dimmed.

What they are not: waves. They are noise with no height anyone can ask for, the largest size is 14 m by default, and they pass through a shore as if it were not there.

## Waves

![The sea scene with and without waves](../images/sea-waves.png)

*The `sea` scene on an RTX 4090 at 2560 by 1440, a part of each picture at its own size: without waves on the left and with them on the right, as the scene opens above and from 300 m up below.*

The waves are the simulation's ([waves.md](waves.md)): a few plain trains added up, each the same wave over and over travelling one way, whose height at any place and moment is one function. That function is what the game will ask when a crate goes over the side, so the sea that is drawn has to be the same sea, and it is: the shader is sent the list of trains every frame and works out the same sums (`wave_slope` in `shaders/sea.slang`), and a test draws the sea and checks each pixel against the simulation's answer.

- **What is drawn.** The way the surface faces, and nothing else. Like the ripples, the waves tilt the flat surface pixel by pixel, and their slope is added to the ripples'. The surface itself stays where it is: the horizon is still a ruled line, no crest hides the trough behind it, and a thing floating at the height the simulation gives would be seen above or below the water that is drawn. Moving the surface is the next step, and it is why this one came first: the mesh that moves will be lit by exactly this.
- **Which waves.** A scene says what its sea is made from (`demo::Setup::waves`, a `sim::WaveSettings`), and the game makes the trains from that once and again whenever a dial changes. The `sea` scene has sixteen, the most a frame has room for (`gfx::most_sea_waves`), the longest 60 m, straying up to a radian either side of the way the ripples drift. With eight keeping close to the wind, as the settings begin, the sea seen from the air looked woven: the same few crossings again and again.
- **Far off.** A train too small on the screen to draw is left out and made into roughness, as a ripple is, but measured along its own way and by how much of a sine survives being averaged over a pixel ([waves.md](waves.md), "What a frame is sent"). With the camera tilting two pixels a frame from 90 m up, the open water 100 to 160 pixels under the horizon changed from one frame to the next, the tilt taken out, by 0.05 levels of 255 on average, against 0.02 with no waves.
- **Dials.** The Sea page of the debug panel has a Waves group for a scene that has them: how steep, the longest, how much shorter each next one is, how many trains, the way they are driven, how far they stray from it, and which sea of the many the same settings can make. A note keeps them (`waves.seed`, `waves.count`, `waves.towards`, `waves.spread`, `waves.longest`, `waves.shorter`, `waves.steepness`). A steepness of nothing is a sea with no waves, and costs nothing.

## In a frame

A scene with a sea (`Sun::sea`) has it drawn at the end of the scene's pass. "Sea" is its row in the debug panel's times. At 2560 by 1440 on an RTX 4090 it is 0.13 ms as the scene opens, where the sea is half the picture, and 0.25 ms looking down from 25 m, where it is all of it and all five sizes of ripple are drawn; with no ripples those are 0.07 and 0.13 ms. From 3 km up, where every ripple has faded, it is 0.05 ms. Each pixel is lit once and nothing is walked through; the ripples are sums and no pictures are read for them. Waves are a sum too, of every train at every pixel: sixteen trains add about 0.2 ms as the scene opens (four runs with and four without, taken in turn, 0.45 to 0.57 ms against 0.29 to 0.36), and four add about 0.06. The Sea page of the debug panel has the numbers, and a note keeps them (`sea.level`, `sea.colour`, `sea.roughness`, `sea.ripples`, `sea.ripple_size`, `sea.ripple_towards`, `sea.ripple_speed`).

The `sea` scene ([scenes.md](scenes.md)) is where to look at it.

## What is missing

In the order they are planned (issue #347):

1. Waves that move the surface: a mesh that follows the camera, moved by the trains that so far only tilt it ("Waves", above).
2. Something that asks: the simulation can say how high the water is at a place (`sim::water_at`), and nothing falls into it or floats on it yet.
3. Where the sea meets an island: paler water over the shallows, waves that calm and foam at the shore, from a picture of the sea bed's depth.
4. Seeing into the water near the surface.
5. Finer waves on top of the simple ones, if those look too regular, as detail only: what the simulation asks about stays the simple ones.
6. Things in the water: a splash where something lands, and floating.

Not planned yet: the scene mirrored in the sea (only the sky is), and the view from under the surface.
