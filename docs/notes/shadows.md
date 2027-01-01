# Shadows

The sun's shadows are made two ways. On a GPU that can follow rays, each place asks directly whether anything is between it and the sun ("Following a ray to the sun", below). That is the default there. Everywhere else, shadow maps.

## A shadow map

1. **Draw the scene from the sun**, keeping only the depth: how far the light gets before it hits something.
2. **Draw the scene from the camera.** For each pixel, find where its place falls on the map and how far from the sun it is. If the map holds something nearer the sun there, it is in shadow.

The sun's rays are parallel, so the view from the sun has no perspective.

## What the map looks at

The map is fitted to what the camera can see, out to a chosen distance (`ball_round` and `sun_view` in `src/gfx/shadow.cppm`).

- **A ball, not a box, round what the camera sees.** A box would be tighter, but its size changes as the camera turns, and with it the size of a map pixel in the world: shadow edges would swim whenever the camera looked about.
- **The map moves over the world a whole pixel at a time.** A map that slid by part of a pixel would sample the scene at different places each frame and every edge would crawl. The map is a pixel and a half wider than the ball each side to allow for the step and for the filter's reads.
- **The box reaches back towards the sun** (`casters`), so that a tower behind the camera is drawn into the map.
- **Depth is reversed**, as the camera's is, so one pipeline's settings serve both.
- **The camera's shape is read from the matrix's nine direction numbers**, and the ball is kept in doubles. Turning the whole matrix inside out far from the middle of the world loses most of a float's digits, and the ball's size wavered as a distant camera turned.

## Drawing the map

- `shaders/shadow.slang` is a vertex shader alone, drawing to a depth image alone (`PipelineOptions::depth_only`). A model draws only its shapes (`Scene::draw_shapes`): what a thing is made of does not change where its shadow falls.
- `gfx::SunMap` owns the image and is drawn afresh by every frame. Two frames in flight use the one map; the GPU draws them in order.
- A view asks for shadows with `View::shadows` (`gfx::Shadows`). One that does not gets none.
- The map's sampler **compares**: asked for a place and a depth, it answers how much of what it holds round there is no nearer the sun. Off the map's edge it reads depth 0, which is no shadow.

## Reading the map

`sun_reaching` in `shaders/lighting.slang` answers how much of the sun gets to a place, 0 to 1. Only the sun's own light is multiplied by it: a shadow is lit by the sky.

- **A place is not looked up where it is.** A map pixel holds one depth for a patch of ground, and on a surface tilted to the sun part of that patch is nearer the sun than the pixel says, so the surface shades itself in stripes ("shadow acne"). Two things are done, both by more the more the surface is tilted: the place is moved off its surface by up to one map pixel's width (`shadow_lift`), and every depth drawn into the map is pushed away from the sun (`PipelineOptions::slope_bias`).
- **Too much of either and shadows come loose from what casts them.** The sizes are Filament's. Others were tried against a picture traced in Blender: no push and a lift of one pixel left stripes; a lift of two with no push let light in at a crate's foot.
- **Soft edges**: the share of a patch three map pixels square that the sun reaches, in four blended reads (`lit_share`; Ignacio Castaño's arrangement, which Filament and Bevy use). The softness is the same everywhere.
- **Where shadows stop** (`Shadows::farthest`) they fade over the last fifth. The reach is measured straight ahead of the eye, not along the line to a place, so everything the map covers is used. The price is that a far shadow at the side of the view can fade as the camera turns away.

## Several maps at once

One map is sharp or far-reaching, never both. So there are up to four of one size ("cascades"): a small one round what is near, and each after it covering more ground with the same pixels.

- **Where each stops** (`gfx::cascade_ends`): the first at `Shadows::first_ends`, the last at `farthest`, and those between growing by the same multiple, as Bevy divides them. The default is four maps, 8 m to 150 m: a map pixel is 0.9, 2.4, 6.5 and 17 cm of ground at 2048 pixels a side.
- **Each starts before the last one stops** (`Shadows::overlap`, a fifth), and over the overlap a place is read from both and mixed. Without that a line shows where an edge changes from sharp to soft.
- **The maps are one image with four array layers**, each drawn by a pass of its own. Drawing to several layers in one pass would need a geometry shader or multiview.
- The scene's shapes are drawn once for every map, whether the map can see them or not.

![Three parts of a scene, each drawn with one map, with four maps, and traced in Blender](../images/shadow-cascades.png)

## Following a ray to the sun

[vulkan.md](vulkan.md), "Following rays", says how the scene is got ready. The shader that lights a surface sends one ray from its place towards the sun (`sun_reaching_by_ray`). No map is drawn in such a frame.

- **The edge is as sharp as the thing that casts it**, at any distance, and nothing crawls when the sun moves.
- **Shadows reach as far as the scene does.** The maps stop 150 m from the camera; with rays a hill shades the far side of its own island.
- **The edge is hard everywhere.** A real one widens with distance from what casts it, because the sun is a disc. That takes several rays a pixel (issue #437).
- **The ray starts a little off the surface**: 2 mm, and half a millimetre more for each metre from the camera. Begun exactly on its triangle, a ray can start a hair behind it and call the place shadowed, which speckles everything.
- **A surface facing away from the sun** is in shadow without asking.

![The island with shadows from the maps and from rays](../images/traced-shadows-island.png)

A GPU that does not follow rays refuses a shader that mentions them, so `mesh.slang` and `sea.slang` are compiled twice, the second time with `TRACED_SHADOWS` defined (`TRACED_SOURCES` in `shaders/CMakeLists.txt`), and the renderer loads those where it can. They can still read the maps: `gfx::Shadows::by_rays`, "Follow rays to the sun" on the panel's Shadows page, and a note's `shadows.by_rays`.

Measured in one place only, `day-and-night` at 2560 by 1440 on an RTX 4090: the shadow pass went from 0.60 ms to 0.22 ms and the scene's pass from 0.78 ms to 1.33 ms. An older card that follows rays may find the maps cheaper.

## Known faults

- **With maps and smooth edges on, the edge of a moving shadow is noisy** ([#302](https://github.com/Alextibtab/airship-delivery/issues/302), [the report](../reports/2026-12-22-shadow-edges.pdf)). The soft edge is worked out from a few reads that change every frame and is clean only once a dozen frames have been mixed ([anti-aliasing.md](anti-aliasing.md)), which a moving shadow never gets. Rays do not have the fault.
- **Tried and set aside**, so as not to be tried again without a new idea: one fixed filter five map pixels wide with no mixing (the map's steps crawl under the blur, which the owner found worse than the grain); maps that keep where an outline crosses each pixel (clean, but "pretty similar" to the owner's eye for twelve times the work and 704 MB); maps blurred as moments (light leaked where one shadow's outline crossed another's).
- **Tens of kilometres from the middle of the world** the map's whole-pixel steps stop being whole, and shadows will shimmer ([maths.md](maths.md)).

## Seeing the maps

On the Shadows page, with rays off: **Colour by map** tints everything by which map it was read from (red, green, blue, yellow), and **Show the maps** opens a window with each as a grey picture.

![A scene with each map's stretch coloured](../images/shadow-stretches.png)
