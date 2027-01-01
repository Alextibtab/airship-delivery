# The sea

A surface that reaches the horizon, lit like everything else, tilted by ripples and moved by the game's own waves. Shallows, foam and a splash are not started (issue #347 keeps the order). The order of work follows Crest (Bowles, SIGGRAPH 2017 and 2019) and the sea of Atlas (GDC 2019), simplest first.

## A surface with no edge (`gfx::SeaSurface`, `shaders/sea.slang`)

The sea has no mesh. A mesh has a size, and from some height its edge shows below the horizon. The shader makes triangles that meet at the place on the sea under the camera and whose outer corners are *endlessly far away*.

- **A corner endlessly far away** is a place handed to the GPU with 0 as its fourth number in place of 1: a direction, "as far as you like, this way". It lands on the screen at the horizon, at depth 0 ([maths.md](maths.md), "Depth is reversed").
- **The outer corners are set by the camera's heading, not the compass.** A corner endlessly far away straight across the view is one the camera can neither see nor call behind it, and the GPU cuts such a triangle off wrongly: a camera facing due north and looking down had half its sea drawn flat, dark and short of the horizon.
- **Each pixel's place** is found by blending the four numbers across the triangle and dividing in the fragment shader. Dividing first and blending after gives the wrong place.
- **It lies level, on a flat world.** The sky's air is worked out for a round planet, but everything in the scene stands on a flat one, and a sea that curved away would leave a far island hanging above the water.
- **It is drawn in the scene's pass, after the scene**, with the same depth test as a mesh, and its depths are kept, so the clouds stop at it and smooth edges follow it.
- **From underneath** it is a surface facing down. Which side is seen is the GPU's answer for each triangle (`SV_IsFrontFace`), not whether the camera is above the sea's level, because a crest can stand higher than a camera looking at the top of it. What the sea looks like from inside is not started.

## How it is lit

By the functions a mesh is lit by (`shaders/lighting.slang`), with `gfx::Sea`'s numbers: `level`, `colour` (of the water itself, what it looks like from straight above), `roughness`, and the ripples' steepness, size, direction and speed.

- **The sky in it.** Water bounces a fiftieth of the light off its top seen from straight above (`water_head_on`; most things a twenty-fifth) and nearly all of it at the horizon. So the sea underneath is the colour of its water, and towards the horizon it turns to the colour of the sky. What is mirrored is the picture of the sky that lights the scene ([sky.md](sky.md)), blurred by the roughness. Only the sky is mirrored, not the scene.
- **Shadows fall on it** as on the ground. The sea casts none.
- **The air in front of it** hazes it with distance. Beyond the air table's reach it is hazed as if it were that far and no further.

## Ripples

![Ripples on the sea](../images/sea-ripples.png)

Small waves, drawn by tilting the way the surface faces pixel by pixel, which changes what each pixel mirrors. That is all the glitter of a real sea is.

- **Made of smooth noise**, whose slope has a formula (`noise_slope`). Five sizes are added up, each half the length of the one before and turned a little from the last so the grids do not line up.
- **Each size drifts at its own speed**, the smaller ones slower. Sizes passing through each other is what makes the surface look alive and not like one picture being dragged.
- **Far off they become roughness.** A ripple shorter than a pixel comes out as sparkle that changes every frame. So each size fades out as it gets small on the screen, and the slope that was left out is added to the roughness, which is exactly what roughness is: a spread of tilts within one pixel. This is also what stops the far sea mirroring the sky like a lake.
- **The fade goes by the long side of the patch a pixel covers.** Looked along, a pixel covers a long thin sliver of sea. Measured by the sliver's area, ripples were still drawn as thin streaks that jumped whenever the camera tilted.
- **Tilted too far**, a ripple would mirror the eye to a place under the sea. The tilt is turned back as a mesh's bumps are ([materials.md](materials.md)).

They are not waves: noise with no height anyone can ask for, and they pass through a shore.

## Waves

![The sea tilted by its waves, and moved by them](../images/sea-moved.png)

The waves are the simulation's ([waves.md](waves.md)), so the sea that is drawn is the sea a crate falls into. The shader is sent the list of trains every frame and works out the same sums, and tests check the drawn sea's slope and height against `sim::water_at`.

- **A fan of triangles does the moving.** A sea with waves is drawn as a fan round the place under the camera: 192 spokes crossed by 320 rings, each ring further out than the last by the same share, the last endlessly far away. Each corner is put where the waves have carried the water that rests there (`wave_move`, the sums of `sim::carried`). There is still no mesh: a corner is worked out from its number.
- **Not every wave moves it everywhere.** The fan goes where the camera goes, so its corners slide over the water, and a wave only a few corners long would come out as a different wrong shape each frame. A train moves the surface in full where it is more than ten corners long and not at all under three, and stops moving it where it stops being drawn. What a train does not move it still tilts.
- **Lit as the water that is shown.** A moved corner carries how far it was carried, and the fragment shader takes that off its own place to find where its water rests. Lit by its own place, a steep wave has its shade a quarter of a wave out of step with its shape.
- **"Move the surface"** on the Sea page (a note's `sea.moved_by_waves`) goes back to four flat triangles, tilted and not moved.
- **Which waves.** A scene says what its sea is made from (`demo::Setup::waves`). The scenes ask for sixteen trains, the longest 60 m, straying up to a radian either side of the wind. With eight keeping close to the wind the sea looked woven from the air.

## The shore (`gfx::SeaBed`)

A scene tells the sea what ground it has (`SceneSource::sea_bed`): each island's grid of heights, and where the island stands. They go to the GPU as patches of one picture, one 16-bit float a pixel, and the frame's values say where each patch is. The sea's shader finds the ground under a pixel (`ground_under`) and takes it from the water's own height there, which gives the depth. From the depth:

- **Sand through shallow water.** Light that reaches the sand and comes back is added to the water's colour, less what the water took: red within a metre or two, green over ten, so shallows go from sand through green to the sea's blue.
- **Foam at the edge**, where the water is under about 0.4 m deep. With waves moving the surface the edge moves up and down the beach with them.
- **Lines of foam** coming in over water less than 1.8 m deep, one for every 0.6 m of depth, broken into patches by noise and pushed out of step with the depth so that they follow the shore loosely. None where the bed is nearly level, or they would ring every shoal like the heights on a map. Where lines are closer than pixels they are drawn as their mean.

"Foam at the shore" on the sea's page of the debug panel turns the foam down to none. The sand shows either way.

![An island's beach from the air, before and after](../images/shore-foam.png)

Waves are not slowed or turned by the shallows: they still go through an island at full height. Nothing is wet above the water's edge, and a coarse copy of a far island has a slightly different shoreline from the picture, so far shores can show a sliver of sand-coloured sea.

## Splashes (`gfx::SeaSplash`)

Where something has just fallen in. A frame is told of up to eight (`View::sea_splashes`): the place, how old, how big. The shader draws each from its age alone, so nothing is kept between frames:

- **Froth**: a ragged disc that spreads for 0.7 s, breaks into patches and is gone by 3.5 s.
- **A ring of foam** going outwards at 2.4 m a second, broken by noise, gone by 4 s.
- **Ripples** behind the ring: a few crests, each lower than the one in front, tilting the surface only. Gone by 6 s.

The crates dropped from the airship make them (`demo::Dropped`): one when a crate goes from out of the water to in it at more than 3 m a second, sized by its width and speed.

Nothing is thrown up into the air: that needs particles, which the engine does not have.

## Cost

At 2560 by 1440 on an RTX 4090, about 0.5 ms with sixteen trains moving the surface; 0.13 ms with ripples alone. Each pixel is lit once. The shore adds about 0.1 ms at 1920 by 1080 with eight islands: one read of the ground's picture for each island a pixel is over. The fan is 122,688 triangles, and each of its 61,632 corners adds up every train once.

## What is missing

In the order planned (issue #347):

1. Spray thrown up by a splash (needs particles).
2. Waves that slow, steepen and calm at a shore.
3. Seeing into the water near the surface.
4. Finer waves on top, as detail only.

Not planned: the scene mirrored in the sea, and the view from under the surface.
