# The sky

The sky is sunlight scattered by the air on its way to the eye. M3 draws it the way Sébastien Hillaire describes in "A Scalable and Production Ready Sky and Atmosphere Rendering Technique" (EGSR 2020), which is what Unreal Engine ships. The tables it reads are laid out as in Eric Bruneton's "Precomputed Atmospheric Scattering" (2008, and his 2017 code).

It comes in pieces, each its own pull request (issues #247 to #253):

1. the air described, and how much light gets through it, worked out on the CPU (`src/gfx/atmosphere.cpp`);
2. the same into a table on the GPU, the transmittance table;
3. a table of light scattered more than once;
4. a table of the sky's light from every direction round the camera, and a pass drawing it behind the scene;
5. the sun's light at the ground, coloured by the air it came through;
6. the sky lighting the scene, in place of the grey stand-in surroundings;
7. aerial perspective: distant things taking on the colour of the air in front of them.

## The air (`gfx::Atmosphere`)

Light going through air is taken out of its ray in two ways: **scattered**, sent off in another direction, or **absorbed**, turned to heat. Both together are its **extinction**. Over a short distance `dx` a fraction `extinction × dx` is taken out, so over a long ray what is left is

```text
transmittance = e^(-optical depth),    optical depth = the sum of extinction × dx along the ray
```

which is the Beer–Lambert law. Extinction is given "per kilometre", and all lengths in kilometres, as Hillaire and Bruneton give them.

The air is three layers, each with its own colour and its own way of thinning out with height:

| Layer | What it is | What it does | Density at height `h` |
| --- | --- | --- | --- |
| Rayleigh | the air's molecules | scatters blue about five times as much as red: the blue sky, the red sunset | `e^(-h / 8 km)` |
| Mie | dust and droplets, haze | scatters all colours alike, mostly forwards (the bright glow round the sun), and absorbs a little | `e^(-h / 1.2 km)` |
| Ozone | ozone | absorbs orange and red, scatters nothing: keeps the sky overhead blue at sunset | a tent, from none at 10 km to its most at 25 km and none again at 40 km |

The numbers are the Earth's as Hillaire gives them, and are `Atmosphere`'s defaults. The ground is a sphere of 6360 km and the air ends at 6460 km.

## How much gets through (`transmittance_to_top`)

On the CPU the optical depth is added up along the ray in 2000 small steps, in doubles: a place is about 6400 km from the planet's centre, and a float keeps that only to about half a metre. The tests check it against cases that can be worked out exactly:

- straight up from the ground, each layer's thickness is an integral of its density with a closed form, `8 km × (1 − e^(−100/8))` for the Rayleigh layer, and the ozone tent's area is its half width, 15 km. 94% of red light gets through and 76% of blue;
- in air that does not thin out, a level ray from the ground is as long as the line from there to the top's sphere, `√(6460² − 6360²)` km;
- from the top of the air going up, all of it; into the ground, none.

The GPU's tables use far fewer steps (Hillaire's 40) and are checked against this one.

## The transmittance table

Every pass that draws the sky needs the transmittance from many places towards the sun, and adding it up each time would be slow. So it is worked out once into a table, 256 × 64, that the passes read, and remade only when the air changes.

A place and a direction are two numbers: the height, and the cosine of the direction's angle from straight up. The table does not hold them evenly, which would waste most of it on directions that differ little. Bruneton's layout instead uses two distances:

- **down** is the distance from the place to its horizon, from none at the ground to the most at the top;
- **across** is the distance along the ray to the top of the air, from the shortest (straight up) to the longest (the ray that grazes the ground).

That gives more of the table to what changes most: the ground, where the haze is, and the horizon, where the ray goes through the most air. Rays that meet the ground get no light from beyond it, so they are not in the table. `transmittance_table_spot` and `transmittance_table_place` go from one to the other; the corners are the ground looking up and level, and the top looking up and grazing the ground.

The GPU fills it (`gfx::SkyTables`, `shaders/transmittance.slang`) with a full-screen pass, as the frame's later passes are drawn, except that this one reads no picture: each pixel works out its place and direction from where it is in the table and adds up the air along that ray in Hillaire's 40 steps. The air is sent as push constants (`gfx::AtmosphereConstants`), the same numbers as `Atmosphere`. The pixels are half floats, red, green and blue. Each pixel's middle stands for a spot from 0 to 1, the first and last pixels' middles being 0 and 1 exactly (Bruneton's `GetUnitRangeFromTextureCoord`), so the edges of the range, straight up and the grazing ray, are in the table and not half a pixel short of it.

For the Earth's air, every pixel of the table is within 0.003 of the CPU's working-out (measured on an RTX 4090), and the test holds it to 0.005.

That is a measurement for air like the Earth's, not a promise for every atmosphere `check` accepts. Forty even steps over a 100 km ray are 2.5 km long, which is enough for the Earth's thinnest layer, the 1.2 km of haze, and not for layers much thinner: a 10 m layer of thick haze, which the CPU adds up correctly, falls between the steps and is missed. Hillaire's method rests on a fixed number of steps in every pass, and the passes drawn each frame (the sky's own, and aerial perspective) cannot afford more. So the tables are for Earth-like air, with no layer much thinner than a kilometre.

## Light scattered more than once

Light that is scattered once comes straight from the sun, and the passes that draw the sky add it up along each view ray themselves. But scattered light is scattered again, and again: that light keeps the sky bright and blue when the sun is low, and without it a sunset sky is far too dark. Following every bounce would need a ray per bounce.

Hillaire's way round it (2020, section 5.5) rests on one observation: after the first bounce the light has been mixed so thoroughly that it arrives at a place from every direction about equally. If so, each further bounce passes on the same share `f` of what reached it, and all the bounces after the first add up as a geometric series:

```text
second order × (1 + f + f² + …) = second order / (1 − f)
```

So for each place `shaders/multiple-scattering.slang` adds up two things over 64 directions spread evenly over the sphere round it, 20 steps along each, out to the ground or to the top:

- the **second order**: sunlight scattered once somewhere along that direction, as if alike in every direction, and coming back towards the place, plus the sunlight the ground sends back (its albedo over π, `Atmosphere::ground_albedo`);
- **`f`**: how much of light arriving from everywhere alike the air round the place would send back to it.

The table holds `second order / (1 − f)` (with `1 − f` held to at least 0.01, so that air far thicker than the Earth's, where `f` nears 1, gives a large number rather than an endless one; in the Earth's air `f` is a few hundredths), for 32 heights of the sun (across, the cosine from −1 to 1) and 32 heights in the air (down). It reads the transmittance table for the sunlight at each step, through a sampler that blends between pixels, and it is filled right after it. A pass that draws the sky adds `table × scattering` at each step, on top of the light scattered once.

The tests check it against the same sum worked out on the CPU in doubles (within 0.2% on an RTX 4090), and against a case with an exact answer: with no air and a white ground, on the ground with the sun overhead, half the directions see the ground fully lit, and the light arriving is `2π × (1/π) / 4π = 1/(2π)`. Air that only absorbs gives nothing.

## The sky from where the camera is

The third table, the **sky view** (`shaders/sky-view.slang`, 192 × 108), is the light reaching the camera from every direction round it. Unlike the other two it depends on the camera's height and on the sun, so it is remade every frame; it is small because the sky changes slowly from one direction to the next, and the pass that draws the sky reads it once per pixel instead of marching through the air itself.

For each direction it marches out to the ground or to the top of the air in 30 steps, and at each step adds two lights, each times the step's share of what gets through to the camera:

- sunlight scattered once, towards the camera: the sun's light at that place (the transmittance table, and none if the ground is in the way), times each layer's scattering, times its **phase function**, the share sent at the angle between the sun and the view. Molecules send light forwards and backwards alike, `3/(16π) (1 + cos²θ)`; haze sends most of it onwards, by its asymmetry `g` (`Atmosphere::mie_asymmetry`, 0.8), in Cornette and Shanks' form, which makes the bright glow round the sun;
- light scattered more than once: the multiple-scattering table at that height and sun, times the scattering there.

The table is laid out as Hillaire's (section 5.3): across is the direction round from the sun, down the angle from straight up. Both are squared, which gives more of the table to the directions near the sun and near the horizon, where the sky changes fastest. The horizon is the middle row; for a camera above the ground it is a little below level, where a ray just grazes the ground.

Its light is for a sun whose light is 1 above the air. The pass that draws the sky multiplies it by the sun's.

The tests check one case with an exact answer. In thin air of even density, looking straight up with the sun straight overhead, light scattered at any point came down from the sun through the air above it and goes on down to the camera through the air below it, so it always crosses the whole air once; every step sees the same `e^(−t L)`, and the sky is `(s_R p_R(1) + s_M p_M(1)) L e^(−t L)`. The table is within 0.1% of it. And for the Earth's air: overhead at noon is blue (more blue than green than red), and towards the setting sun along the horizon the light has lost far more of its blue than the light from overhead.

## Drawing the sky

A scene has a sky when its sun has air (`Sun::air`). Then each frame, after the sun's maps (`gfx::Sky`, `shaders/sky.slang`):

1. the transmittance and multiple-scattering tables are remade, if the air is not the air they were last made for: in practice once, when the scene is shown;
2. the sky-view table is remade, for the camera's height and the sun;
3. the sky is drawn over the whole of the scene's picture, in a round of rendering of its own with no depths;
4. the scene is drawn over it. Its rendering keeps what is there instead of clearing it, and every pixel the scene does not cover is left as sky.

The sky pass turns each pixel back into a direction, through the way back from the screen that leaves the camera's place out ([maths.md](maths.md), "Far from the middle of the world"), and looks it up in the sky-view table; the world's `+y` is up, since a world this size does not show the ground's curve. The camera's height comes from its `y`, in metres, and the air's lengths are kilometres. What the table holds is for a sun that sends one unit of light onto a surface facing it, so it is multiplied by the sun's light arriving above the air (`sky_light_of`). That is π times `Sun::colour`: the colour is what a white matt surface facing the sun looks like, and such a surface spreads what arrives over every direction above it, which leaves one part in π towards any one of them. For a while the table was multiplied by the colour alone, and the sky was drawn π times too dim beside everything the sun lit; scenes made up for it with more exposure.

Where a pixel looks at the sun, its disc is added: its light, after the air between it and the camera (the transmittance table), spread over the patch of sky it covers, `2π (1 − cos r)` steradians for a radius `r` of 0.0047 radians. That makes the disc some 45 000 times as bright as a white surface in its light, which is about what the real sun is, and is why it is never a colour on screen but white: the tone curve brings it down to white whatever its colour. Its edge is blurred over a fifth of its radius so that it is not a ragged ring of pixels. A direction that ends on the planet's ground shows it, lit by the sun through the air.

The pass and the tables are timed together as "Sky" in the debug panel: about 0.03 ms on an RTX 4090 at 2560 × 1440.

## Sunlight through the air

With air, `Sun::colour` is the sun's light above it, and what lights the scene is what gets through: `gfx::sun_on_scene` multiplies it by the transmittance from the camera's height towards the sun (`transmittance_to_top`, on the CPU, once a frame). Overhead from the ground that is 94% of red and 76% of blue; at 5° up it is far redder; once the sun is below the horizon none gets through, and the scene is lit by its surroundings alone. The shadow maps follow the same sun. The sky is still drawn with the sun as given, since its tables already account for the air.

`SkyStyle::air_on_sunlight` is the first of the dials (see "Dials" below): 1 as the air has it, 0 the sun's light as given whatever its height, and anything between a mix. A style that wants a warm but never dark evening turns it down.

What is far off also fades into the haze with distance: "The air in front of the scene", below. The `sky` scene's exposure is two stops up, as a camera's would be outdoors, where the sky is far dimmer than what the sun lights.

## The sky lights the scene

A surface is lit by the sun and by everything else round it, and under the open sky everything else is the sky. [materials.md](materials.md) ("Light from the surroundings") says how a picture of the surroundings becomes light on a surface: the picture is a cube map, blurred by roughness for what shiny surfaces reflect and boiled down to nine numbers for matt ones. This is where that picture comes from.

### A picture of the sky all round (`gfx::SkyPicture`)

The sky pass draws the sky the camera looks at. `SkyPicture` draws all of it: six square pictures, the faces of a cube round the camera, each pixel's direction looked up in the same sky-view tables (`shaders/sky-cube.slang`). It is drawn again every frame, since the sky changes with the sun, and it is small. The renderer asks for 128 pixels a side (`sky_light_size` in `src/gfx/renderer.cpp`), which is about as sharp as the sky's own tables; a `SkyPicture` made without saying has 64.

It is not quite the sky as drawn:

- **No discs.** The sun and the moon already light the scene as lights of their own, with shadows. A picture that held their discs too would light everything twice.
- **No stars.** They are too faint to light anything.
- **No style.** `sky_brightness` and `sky_tint` are for how the sky looks, and so is the moon's `sky_glow`. The light the sky gives is the air's own.
- **The ground is in it.** Below the horizon the tables hold the planet's ground, lit by the sun, and so does the picture: light comes up from below as well as down from above.

### Each frame, in the renderer

A sun with air has a sky, and the renderer lights the scene from it. Each frame, after the sky's tables and before the scene is drawn, three things happen on the GPU:

1. `SkyPicture` draws the sky all round the camera, 128 pixels a side.
2. `LightCube` blurs it by roughness into five levels, which is what shiny surfaces reflect ([materials.md](materials.md), "Blurring on the GPU").
3. `GatheredLight` boils it down to the nine numbers of matt light, and copies them straight into the values the scene's shader reads that frame. They never come back to the CPU, so the light is this frame's sky and not one from a few frames ago.

Together they are "Light from the sky" in the debug panel: about 0.09 ms on an RTX 4090 at 2560 × 1440, and the same at any window size, since none of it depends on the window.

A sun without air keeps the surroundings it was given (`Sun::surroundings`), worked out on the CPU as before. With air those are not used, and neither is `Sun::surroundings_tint`, which the time of day used to dim them by hand.

What this does not do:

- **Nothing in the scene shades the sky's light.** A surface under a roof is lit by the whole sky as if the roof were not there. Shade from the sun is right, since that is the shadow maps' doing; shade from the sky wants ambient occlusion, which is not built.
- **Nothing in the scene is in the picture.** A polished sphere reflects the sky and the planet's ground, not the airship beside it.
- **The picture is from where the camera is.** That is right for a sky, which looks the same from anywhere nearby.

## The air in front of the scene

Air is lit all the way from the camera to whatever it looks at, so a hill ten kilometres off is seen through ten kilometres of glowing air. Painters call the result aerial perspective: far things are paler, bluer by day and take on the sky's colour, until at the horizon they are the sky. The sky pass draws the air with nothing in front of it. This is the same air with the scene in it.

### The table (`gfx::AirInFront`)

It is worked out into a small 3D picture over what the camera sees, as Hillaire does it: 32 squares across the screen, 32 down, and 32 slices from the camera out to a reach, 60 km unless told otherwise (the game asks for 1,000). Each place holds how bright the air between there and the camera is: the light it sends to the camera, for each part of what is behind it that it hides. Hillaire's holds the light as it stands; why this one does not is under "Drawing the scene through it".

- **Thin slices near, thick slices far.** Each slice's far end is at the square of its share of the way: the first ends at a thousandth of the reach, the sixteenth at a quarter. Close to the camera is where a little more distance changes the most. A slice holds what is true at its far end, so `AirInFront::depth_of` reads a distance half a slice nearer than its share of the way. What is nearer than the first slice's far end reads the first slice as it is.
- **The same sum as the sky.** Along each row the shader steps through the air and adds up the sunlight scattered once (the transmittance table) and more than once (the multiple-scattering table), exactly as the sky-view table's shader does along its directions. A test points a table that reaches past the top of the air at the sky and finds what the sky's own table holds, within two parts in a hundred.
- **As the sky is drawn.** The light is the sun's and the moon's with the sky's style and the moon's glow, unlike the sky that lights the scene: a far hill has to fade into the sky that is on screen.
- **How bright, not how much light.** The march adds up the light and what gets through, colour by colour, and keeps the first over one less the second. Beside those three numbers it keeps what gets through, the three colours' average, which the tests read.
- **It knows the planet's ground and nothing else.** Air in the shadow of a mountain or under a cloud is lit as if they were not there. Shafts of light through gaps need more than this.

### A compute pass

The table is filled by the project's first compute pass (`shaders/air-in-front.slang`, [vulkan.md](vulkan.md), "Compute passes"). A pass that draws fills one flat picture at a time, each pixel worked out alone. This wants each row filled from front to back with a running total, 32 slices from one walk through the air, which a compute shader can do: it is run once for each square of the screen and writes the whole row behind it.

### Drawing the scene through it

![The far hills scene with no air in front, with the air as it is, and as if four times as far](../images/air-in-front.png)

*The `far-hills` scene on a GeForce RTX 4090: strips cut at full size from pictures 2560 pixels wide. Every hill is the same dark green; the ranges stand 600 m, 1.5, 4, 10, 25 and 50 km off.*

Everything the scene's shaders draw ends with `through_air` (`shaders/frame-inputs.slang`): the colour worked out for the surface, times what gets through the air in front of it, plus that air's light. The two halves come from different places.

- **How much the air hides is worked out for the pixel**, from its own line of sight, with no table and no stepping. The air's parts each thin with height in a simple way: molecules and haze by the same share for every kilometre climbed, ozone as a layer with straight sides. And the height of a straight line above a round planet is simple too: so far along it, the height is where it started, plus its climb, plus a square of the distance for the ground curving away beneath it. Put together, the air along the line is a bell curve, thickest where the line is lowest, and the area under a stretch of a bell curve is a known function. `gfx::air_lets_through` is that sum, the shader does the same for every pixel from three groups of numbers in the frame's constants, and a test holds it to a sum of two hundred thousand steps for lines of every kind. The surface is dimmed by the three colours' average, as in Hillaire's; the air's light is added colour by colour.
- **The table says how bright the air is.** Its brightness, times what the air hides at this pixel in each colour, is the light the air adds. Brightness is much the same in neighbouring squares of the screen and at any distance (a test finds it within 15% from 39 m to 40 km), which is what makes a table of 32 squares enough. Where on the screen the surface is, and how far from the camera, say where to read.
- **Why not the light itself from the table.** It was, with what gets through beside it, and the far sea showed it (issue 426). Looking along the water from high up, the distance to it doubles within a few rows of pixels, and with it how much air is in front. A table of 32 rows, blended in straight lines between them, cannot follow that. From 1,400 m at 2160 rows, the sea's brightness was flat for 40 rows under the horizon, fell 5 levels of 255 every 5 rows, levelled off and fell again, once for each of the table's rows, 67.5 pixels apart. The stairs stayed where they were on the screen while a tilt of the camera moved the sea under them, which is what the eye caught. The first flat stretch was the sea past the table's reach of 60 km, where the air stopped thickening.
- **A flat world in a round planet's air.** The game's world is flat: the sea is level to the horizon and the furthest of it is seen along a line that is all but level. Over a flat planet such a line would stay in thick air for ever, hide everything, and leave the far sea the colour of endless haze, brighter and redder than the sky above it. The sky's tables are a round planet's, where a level line climbs out of the air and a fifth of the red still gets through. So the heights are the flat world's and the air is the round planet's, curving away beneath it, and the far sea is seen through just as much air as the sky at the horizon: measured below.
- **The table reaches 1,000 km**, which is how far a level line takes to climb out of the air. The furthest sea is seen through all of that, and is given the brightness of all of it. With a reach of 200 km the far sea matched the sky by day and fell a tenth short at sunset, when the air still lit is far off and high up. Slices that thick cost nothing close by, because the table is no longer what says how much air there is, and the march takes longer steps far from the camera, so the pass costs what it did.
- **How close it comes.** On the owner's recording at 2160 rows, the last row of sea against the sky above it: (202, 212, 196) and (204, 212, 194) in the morning, (212, 234, 235) and (213, 234, 234) at noon, (206, 105, 45) and (220, 110, 43) at sunset. What is left at sunset has not been tracked down: this march and the sky's own table add the same air up in different steps, which may be all it is.

![The far sea under the horizon, before and after](../images/far-sea-air.png)

*The far sea from 1,400 m up on a GeForce RTX 4090, cut at full size from pictures 3840 pixels wide. Before, the sea stops at a hard edge under the sky, with level bands below it; after, it fades into the sky.*

- **The table travels with the frame.** It is binding 3 of the frame's set, beside the surroundings and the sun's map. Each frame the renderer fills it after the sky's light is worked out and before the scene is drawn ("Air in front" on the debug panel, about 0.02 to 0.04 ms on the GPU above).
- **A scene with no air reads a table of no air.** `gfx::PlainAir` is one place where the air has no brightness, and the frame's constants say the air takes nothing, so the shaders have one way of working and no test for whether there is air.
- **32 squares across the screen are enough** for what the table is now read for. The table is blended between its places, and how bright air is changes slowly across a view.
- **`air_distance` is for how it looks.** Each thing's distance is multiplied by it before the table is read: 0 draws the scene with no air in front, 1 is the air as it is, and more gives a small world the haze of a large one. Real air takes kilometres to show, and the game's world may not be that big.

What it does not do: the sky itself and the sun's disc are drawn by the sky pass and already have all the air in front of them; and something the camera sees through glass or water, when there are such things, will need the air in front of what is behind it worked out again.

## Dials

The sky is worked out from physics, but every part of it can be turned. There are two kinds of dial, and the debug panel's "Sky" page has both for any scene whose sun has air.

**The air's own numbers** (`gfx::Atmosphere`) change what the physics works with, and everything follows from them, the light on the scene included. The molecules' scattering, by colour, sets the sky's colour: more red and less blue gives a paler, warmer sky, an alien one if pushed. The haze's amount and height make the air clearer or mistier, and its "glow" (the asymmetry) how tight the bright patch round the sun is. Ozone deepens the blue overhead at sunset. The ground's albedo is how much light the ground sends back up into the air. The tables are remade whenever they change, in well under a millisecond.

**The style** (`gfx::SkyStyle`, on `Sun::style`) leaves the physics as it is and changes what is made of it. Each dial is neutral at its default:

| Dial | Default | What it does |
| --- | --- | --- |
| `air_on_sunlight` | 1 | How much the air colours and dims the sun's light on the scene: 0 keeps it as given whatever the sun's height. |
| `lowest_light` | 0 | The lowest the sun's light and shadows come from. The sky shows the sun where it is; the light stops sinking, so shadows stay a sensible length and the ground is not lit edge-on at sunset. The colour is still the setting sun's. |
| `disc_size` | 1 | How big the sun's disc is, as a multiple of the real sun's. Bigger, it is as bright, not dimmer, and lights the scene no more. |
| `disc_brightness` | 1 | How bright the disc is. |
| `sky_brightness`, `sky_tint` | 1, white | The sky's own light, multiplied. Neither changes the light on the scene. |
| `air_distance` | 1 | How many times further away than it is each thing is taken to be, for the air in front of it. 0 draws everything with no air in front; more gives a small world the haze of a large one. |

More dials can be added the same way: a field with a neutral default, read where its effect is made, and a slider. The stars and the moon (to come) are built like this from the start.

