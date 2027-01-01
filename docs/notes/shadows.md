# Shadows

How the sun's shadows are made. This note grows with the work; "What is built so far" says where it has got to. There are two ways. Shadow maps, which most of this note is about, work on every GPU. On a GPU that can follow rays the game asks each place directly instead: ["Following a ray to the sun"](#following-a-ray-to-the-sun), near the end.

## A shadow map

A place is in the sun's shadow if something stands between it and the sun. A renderer that only draws triangles cannot ask that of every pixel directly. So it asks the question the other way round, once for the whole frame.

1. **Draw the scene from the sun**, keeping no colours, only the depth: for each direction the sun shines in, how far the light gets before it hits something. That picture is the *shadow map*.
2. **Draw the scene from the camera** as usual. For each pixel, work out where its place in the world falls on the shadow map and how far from the sun it is. If the map recorded something nearer the sun there, the light stopped before it reached this place, and it is in shadow.

The sun is so far away that its rays are parallel, so the view from the sun has no perspective: it is a box with the rays running down it, and the map is its end.

## What the map looks at

A shadow map has a fixed number of pixels, and each covers a patch of the world. Spread over a whole landscape, a pixel would be metres wide and every shadow's edge a staircase. So the map is fitted to what the camera can see, out to a chosen distance (`ball_round` and `sun_view` in `src/gfx/shadow.cppm`).

- **A ball, not a box, round what the camera sees.** The part of a view between two distances is a pyramid with its top cut off. A box round it would be tighter, but its size changes as the camera turns, and with it the size of a map pixel in the world. Shadow edges would swim whenever the camera looked about. The smallest ball round the same shape is the same size whichever way the camera faces. (Smallest for a view that is the same either side of its middle, as a camera's is. An off-centre view is given a ball that holds it, and no promise that none smaller would.)

  The ball is centred on the line straight ahead, where the near corners and the far corners are equally far away: at `(n + f)(1 + k²) / 2` for distances `n` and `f`, with `k` how far a corner's sight line gets from the middle one for each unit ahead. In a wide view that is beyond the far end, and then the ball sits on the far end.

- **The map moves over the world a whole pixel at a time.** As the camera moves, the ball moves, and the map with it. A map that slid by part of a pixel would sample the scene at slightly different places each frame, and every shadow's edge would crawl. So the middle of the map is moved to the nearest whole pixel. That can put it half a pixel from the middle of the ball, so the map is a pixel and a half wider than the ball each side: half for the step, and a whole pixel that is then left between the ball and the map's edge whichever way the step went. A soft-edged shadow reads a pixel together with its neighbours, and with that much left it never reads off the map for a place inside the ball.

- **The box reaches back towards the sun.** A tower behind the camera can throw its shadow into view. The box starts some way further towards the sun than the ball (`casters`), so that such things are drawn into the map.

- **Depth is reversed, and the map is not mirrored.** Depth runs from 1 nearest the sun to 0, as the camera's runs from 1 at the near plane, and a triangle's corners run the same way round on the map as in a camera's picture. One pipeline's settings then serve both.

The camera's shape is read from the nine numbers of its matrix that hold directions, and not by turning the whole matrix inside out. Far from the middle of the world the camera's place is a large number in the matrix and the near plane a small one, and working from one back to the other loses most of a float's digits, so that the ball's size wavered as a distant camera turned. The directions have no place in them and lose nothing. For the same reason the ball itself is kept in doubles: a thousand kilometres out a float is good to six centimetres, and a centre moved that far by being written down no longer has everything inside its ball.

## Drawing the map

The map is drawn by a pass of its own, before the scene is drawn for the camera.

- **The same scene, the same meshes, another matrix.** The shaders that draw meshes are given the camera's matrix among the values for the whole frame. The pass that draws the map is given frame values of its own, in which that matrix is the sun's (`SunView::world_to_map`). Its shader, `shaders/shadow.slang`, is then one line: the place of a corner, through the draw's matrix and the frame's.
- **No fragment shader, and no colour image.** A fragment shader decides a pixel's colour, and the map has none. The depth of a pixel comes from where the triangle's corners were put, without any shader's help, and is tested and kept as usual. So the pipeline is built with a vertex shader alone and draws to a depth image alone (`PipelineOptions::depth_only`). This is the cheapest drawing there is.
- **Only the shapes.** A model draws its parts for this pass without binding materials or changing pipeline (`Scene::draw_shapes`): what a thing is made of does not change where its shadow falls. A leaf or a fence that is see-through in places will need its picture read here too; nothing has such a material yet.
- **The depth image is kept.** The camera's depth image is thrown away when its pass ends. The map's is the point of the pass, so it is stored, to be read when surfaces are lit.
- **One map, drawn afresh by every frame** (`gfx::SunMap`). It owns the image and the pipeline, and its `draw` records the whole pass: the image to the layout for drawing, cleared to 0 (the furthest from the sun there is), the shapes, and the image to the layout a shader reads. Two frames may be on their way through the GPU at once and both use the one map, as both use the one image the scene is drawn to: the GPU draws them in order, and each draws the map before it reads it. What does exist twice is the pass's frame values, one for each frame in flight, since the CPU writes the next frame's while the GPU may still be reading the last's.
- **A view asks for shadows** (`View::shadows`, a `gfx::Shadows`): the stretch they cover, from the camera's near plane out to where they stop, and how far towards the sun the map reaches. A view that is not a camera's leaves it empty and no map is drawn. The numbers the game passes today are placeholders, chosen for test scenes a few metres across.

## Handing the map to the shaders

The shader that lights a surface needs two things to use the map: the image, and where in the world the image is.

- **The image travels with the frame's values**, like the picture of the surroundings ([vulkan.md](vulkan.md), "Values for the whole frame"). It is the same image every frame, so each frame's set is pointed at it once.
- **Its sampler compares.** Asked for a place on the map with a depth, it answers how much of what it holds round there is no nearer the sun than that depth: 1 for lit, 0 for shadowed, and something between where the four nearest pixels disagree. The comparison is "at least", because depth is reversed.
- **Off the edge of the map there is no shadow.** The sampler reads a border of depth 0 there, the furthest from the sun there is, and nothing is behind that.
- **A map nobody has drawn says the same.** `SunMap` clears itself when it is made. A frame whose view asks for no shadows still has the map in its set, because the set's shape is fixed; with nothing in it, and with the frame's values saying there are none, it costs nothing and shades nothing.
- **Where the map is** goes in `FrameConstants` (`gfx::shadowed` fills it in): the sun's matrix, the width of a map pixel in the world, how many pixels there are, and the two distances between which shadows fade out.

## Reading the map

`sun_reaching` in `shaders/lighting.slang` answers one question for the place a pixel shows: how much of the sun gets there, from 0 to 1. Only the sun's own light is multiplied by the answer. Light from the surroundings is not: a shadow is lit by the sky.

- **Where on the map, and how deep.** The sun's matrix turns the place into a spot on the map and a depth. The sampler compares that depth with what the map holds there.
- **A place is not looked up where it is.** A map pixel holds one depth for a patch of ground several centimetres across, and on any surface tilted to the sun part of that patch is nearer the sun than the pixel says. Compared as it stands, such a surface shades itself in stripes ("shadow acne"). So two things are done, both by more the more the surface is tilted, and both measured in map pixels, because the error is:
  - the place is moved off its surface, along the way the surface faces, by up to one map pixel's width (`shadow_lift`) before it is looked up;
  - every depth drawn into the map is pushed away from the sun by twice what the surface's depth changes from one pixel to the next (`PipelineOptions::slope_bias`, which is Vulkan's `depthBiasSlopeFactor`: the GPU works the slope out for each triangle).
- **Too much of either and shadows come loose from what casts them**: light leaks under the foot of a wall. The sizes are the ones Filament uses. Others were tried on the test scene against a picture of it traced in Blender: no push in the map and a lift of one pixel left stripes on the ground; a lift of two with no push cured the stripes and let light in at the crate's foot.
- **Soft edges.** One comparison gives an edge as jagged as the map's pixels. So the answer is the share of a patch three map pixels square, round the place, that the sun reaches. That would be sixteen pixels to compare; the sampler blends four at a time, so four reads placed and weighted with care do it (`lit_share`; the arrangement is Ignacio Castaño's, from *The Witness*, and is what Filament and Bevy use). The softness is the same everywhere. A shadow that is sharp at the foot of a pole and blurred at its far end takes more, and is not done.
- **Where shadows stop.** Beyond the reach a view asks for (`Shadows::farthest`) there are none, and over the last fifth before it they fade, so that no line shows on the ground where the map ends. Off the edge of the map there are none either. The reach is measured straight ahead of the eye, as it is when the map is fitted, and not along the line from the eye to a place: shadows stop at a flat wall across the view, not at a ball round the camera. So everything the map covers is used, corners of the screen included, which is how Godot measures its fade too (by depth in the view). The price is that the wall turns with the camera, and a far shadow at the side of the view can fade as the camera turns away from it.

**How sharp, how far.** One map of 2048 pixels a side has to cover everything out to the reach. At 30 m a pixel is 3.5 cm of ground, which is what the test scene was first drawn with. At 60 m it is 7 cm, and a pole's shadow all but goes. That trade is what several maps at once are for: a small sharp one near the camera and wider, coarser ones beyond. The test scene is drawn with several now (below). The numbers are still stopgaps: nothing about the game has decided how far shadows must reach.

## Several maps at once

One map is either sharp or far reaching, never both. The cure is several maps of the same size ("cascades"): a small one round what is near the camera, where a pixel of the map is under a centimetre of ground, and each one after it covering more ground with the same pixels. Far things are small on screen, so a coarse map there looks no coarser than a fine one close by.

- **Where each map stops** (`gfx::cascade_ends`). The first stops at a chosen distance (`Shadows::first_ends`), the last where shadows stop (`Shadows::farthest`), and the ones between at distances that grow by the same multiple each time: 8, 32, 128 and 512 m for four maps from 8 to 512. Two numbers then say everything: how sharp shadows are up close, and how far they reach. This is how Bevy divides them. Godot and Filament take the ends as fractions of the reach instead, which is the same freedom with less meaning in each number.
- **Each map starts before the last one stops** (`Shadows::overlap`, a fifth). Where two maps both cover the ground, the shader can fade from one to the other, and no line shows where the sharp map gives way to the coarse one.
- **Each map is the sun's view of the ball round its own stretch** (`gfx::cascades`), by the same two steps as one map: `ball_round`, then `sun_view`. So each moves over the world in whole pixels of its own, and none of them swims.

- **The maps are one image** (`gfx::SunMap`): a stack of pictures of one size, which Vulkan calls an image with several *array layers*. A shader is handed the whole stack through one binding and reads it by a place and a number, so choosing a map costs nothing. Each map is drawn by a pass of its own, to a view of its layer alone. Vulkan can draw to several layers in one pass (`VkRenderingInfo::layerCount`), but then something has to send each triangle to its layer: a geometry shader, or the multiview feature. A pass for each map needs neither, and each has a matrix of its own to be drawn with anyway. The stack always has room for four maps, 64 megabytes at 2048 pixels a side, whether or not a view uses them all.
- **Each map's pass has frame values of its own**, since each is drawn with a different matrix. The frame's own values carry all the matrices, with each map's pixel size and stretch, for the shader that lights surfaces (`gfx::shadowed`).

- **Which map a place is read from** (`sun_reaching` in `shaders/lighting.slang`). The shader works out how far ahead of the eye the place is and takes the first map whose stretch has not ended before it: the sharpest that covers it. Every place on screen within a map's stretch is inside that map's ball, so the map has it.
- **Mixing over the overlap.** From where the next map starts to where this one stops, the place is read from both and the two are mixed, in step with how far through the overlap it is. That costs eight reads there instead of four. Bevy does the same. Without it a line shows across the ground where a shadow's edge changes from sharp to soft. With an overlap of more than about half, a map can start before the map two before it has ended; the mixing then waits until the map before it has taken over, so that it always begins from none of the further map.
- **What it comes to.** A view that asks for shadows and says no more gets four maps, the first ending 8 m ahead and the last 150 m (Bevy's reach). With the test scene's camera (60 degrees, 16:9) and maps of 2048 pixels, a pixel of each is 0.9, 2.4, 6.5 and 17 cm of ground, where one map out to 30 m had 3.5 cm everywhere. Both numbers are a view's to choose: 8 m and 1 km gives 0.9, 4.6, 23 and 115 cm.
- **What it costs.** The scene's shapes are drawn once more for every map, all of them, whether a map can see them or not. Leaving out what a map cannot see is for when there is a scene large enough to notice.

![Three parts of the test scene, each drawn three ways: with one map out to 30 m, with four maps out to 150 m, and traced in Blender](../images/shadow-cascades.png)

Left, one map out to 30 m. Middle, four maps out to 150 m. Right, the same scene traced in Blender's Cycles. With four maps the edges by the camera are as sharp as the traced ones, and the far posts have their shadows.

## What is built so far

- The ball round what the camera sees and the sun's view of it, with tests.
- The pipeline and shader that draw a scene's shapes into a map, tested by drawing one and reading the depths back.
- The renderer draws the map every frame for a view that asks for shadows, and hands it to the shaders with the frame's values.
- Surfaces lit by the sun read the map, with soft edges. Stage 12 of [renderer-stages.md](renderer-stages.md) is the scene to judge them on.
- A view's shadows are divided among up to four maps, kept as one stack, and each place is lit by the sharpest map that covers it: by default four maps out to 150 m.
- On a GPU that follows rays, shadows are found by following a ray to the sun and the maps are not drawn. That is the default there, with a switch in the debug panel.

Still to come: controls in the debug panel for how many maps, where the first ends and how far they reach.

One limit is known already. Places in the world are floats, and a float has about seven digits. Tens of kilometres from the middle of the world the map's whole-pixel steps stop being whole, and shadows there will shimmer. The cure is to draw everything relative to the camera, which is a change to the whole renderer and not to shadows.

## A known fault: noise at the edge of a moving shadow

With smooth edges on, the soft edge of a shadow is worked out from a few reads that change every frame, and it is clean only once a dozen or so frames have been mixed ([anti-aliasing.md](anti-aliasing.md)). A shadow that moves never gets them, and its edge is toothed and grainy for as long as it moves. Measured on a recording the owner saved, the edge strays three times as far from a smooth outline while moving as when still. The report is [reports/2026-12-22-shadow-edges.pdf](../reports/2026-12-22-shadow-edges.pdf), and the fault is [#302](https://github.com/Alextibtab/airship-delivery/issues/302).

Three cures were tried and set aside. None is in the game:

- **One fixed filter, five map pixels wide, and no mixing** ([#276](https://github.com/Alextibtab/airship-delivery/pull/276)). No grain. But a map keeps one depth a pixel, so the steps of the map are still there under the blur, and they crawl whenever the sun or the thing casting the shadow moves. The owner found it worse than the grain.
- **Maps that keep where an outline crosses each pixel** ([#278](https://github.com/Alextibtab/airship-delivery/pull/278), [#281](https://github.com/Alextibtab/airship-delivery/pull/281)). Each map was drawn with several depths a pixel and kept as two layers and the share between them. Edges were clean in captures, but to the owner's eye it was "pretty similar" to what is merged, for twelve times the work in the shadow pass and 704 MB of maps.
- **Maps blurred as moments** (an experiment, never a pull request). Clean edges, but light leaked where the outline of one shadow crossed another's, worst with a high thing over low ones.

What that leaves is in the report's last pages. The finished game is likely to have more than one way of drawing shadows, chosen by a graphics setting, so the next attempt need not suit every machine. The first such way is the next section: it has no map, so none of this happens to it, but it needs a GPU that follows rays. On one that does not, the fault stands.

## Following a ray to the sun

A GPU made since about 2018 can be asked the question this note began with: is anything between this place and the sun? [vulkan.md](vulkan.md) ("Following rays") says how the scene is got ready for that. With it, the shader that lights a surface sends one ray from the place it is drawing towards the sun, through everything in the scene that casts a shadow. If the ray meets a triangle the place is in shadow; if it meets none, it is in the sun (`sun_reaching_by_ray` in `shaders/lighting.slang`). No map is drawn in such a frame.

What that changes:

- **A shadow's edge owes nothing to a map**, near the camera or a kilometre off. There are no map pixels to show through, so nothing crawls or breaks into teeth when the sun moves, which is the fault above.
- **Shadows reach as far as the scene does.** The maps stop 150 m from the camera; a hill now shades the far side of its own island.
- **The edge is as soft as the sun makes it.** A real shadow's edge is a blur that widens with the distance from what casts it, about a centimetre for each metre, because the sun is a disc and not a point: a table's shadow is crisp and an airship's, from 60 m up, has an edge half a metre wide. "A soft edge", below, says how that is drawn.

![Three frames in a row with the clock running, read from the maps and found by rays](../images/traced-shadows-moving.png)

![The island with shadows from the maps and from rays](../images/traced-shadows-island.png)

One thing needs care. The place a pixel is drawing is worked out in floats and is not exactly on its triangle, so a ray begun exactly there can start a hair behind its own surface, meet it at once, and call the place shadowed. The ray therefore starts a little off the surface, along the way the surface faces: 2 mm, and half a millimetre more for each metre the place is from the camera, since far-off numbers are coarser and a pixel there covers more. A thing standing on the ground loses that much of its shadow where the two touch, which is under a pixel. Without it:

![The island speckled with its own shadow, and clean](../images/traced-shadows-lift.png)

A surface that faces away from the sun is in its own shadow without asking, which saves the ray for about half of what is on screen.

How it is switched. A GPU that does not follow rays refuses a shader that mentions them, so the two shaders that ask about the sun (`mesh.slang` and `sea.slang`) are compiled twice, the second time to `mesh-traced.spv` and `sea-traced.spv` with `TRACED_SHADOWS` defined (`TRACED_SOURCES` in `shaders/CMakeLists.txt`). The renderer loads those on a GPU that follows rays. They can still read the maps: a number in the frame's values says which to do (`gfx::Shadows::by_rays`), and the debug panel's "Follow rays to the sun" turns it off and on, to compare the two on the same view. A saved note keeps it (`shadows.by_rays`).

What it costs was measured in one place only: the day-and-night test scene at 2560 by 1440 on an RTX 4090. The shadow pass went from 0.60 ms to 0.22 ms, which is now only the building of the scene for rays, and the scene's own pass from 0.78 ms to 1.33 ms, where the rays are followed. That card is far faster than the game is meant to need, and an older one that follows rays may find the maps cheaper; nothing here has been measured on one.

### A soft edge

A place at a shadow's edge sees part of the sun's disc past the thing in the way, and is lit by that share of it. One ray to the sun's middle cannot say what the share is. So the shader counts it: it follows rays to places spread evenly over the disc and takes the share of them that got there (`sun_reaching_by_ray`).

![A ball's shadow with a hard edge, with sixteen rays at the edge, and a reference with 256 rays from every pixel](../images/soft-ray-shadows.png)

Three things keep that from costing too much or looking wrong:

- **Only the edges pay for it.** Sixteen rays from every pixel would be sixteen times the work, and everywhere but at an edge they would all agree. So four are tried first, one to the sun's middle and three evenly round its rim. If none is stopped the place is in the sun, if all are it is in shadow, and only where they disagree are the sixteen followed. Those four are still four times the rays of a hard edge for every lit pixel, which is why there are not more (the costs are below). What three miss is an edge that cuts the sun between two of them: a place that sees more than four fifths of the sun is sometimes taken to see all of it. Which places changes with the angle below, so with frames mixed that comes to 2.5 parts in a hundred of the light at most, on top of whatever the count itself gets wrong: with sixteen rays that is little, with a handful it is more, and with one there is no count at all. A thing thinner than the gap between the rays, seen from far off, can be missed too; its shadow by then is nearly gone anyway.
- **The places on the disc are turned by a different angle at each pixel.** With the same sixteen at every pixel the edge would be sixteen hard edges laid over each other, in bands. Turned, the bands become grain.
- **The angle changes every frame too, when frames are mixed** into the ones before them ([anti-aliasing.md](anti-aliasing.md)), and the mixing makes the grain into a smooth edge: the middle picture above is that. It is the same trick the maps' filter uses (`turn_at` is shared by both). With smooth edges off the angle stays the same from frame to frame, and the grain is still and shows.

**It is off as it comes**, because of what it costs. The sun's width is 0, a point, whose shadows have the hard edge and follow one ray a place. The debug panel's "Shadows" page has a dial for each setting: "Sun's width", in widths of the real sun, and "Rays at an edge". A saved note keeps them (`shadows.sun_width`, `shadows.edge_rays`). The width goes to the shader as how far the sun's rim is from its middle for each unit towards it (`gfx::ray_shadow_values`).

What it costs, measured on an RTX 4090 at 2560 by 1440 with the sun's width at 1, in the passes that follow rays (the scene's and the sea's together; two runs of 240 frames each, which differed by up to 0.15 ms):

| View | Hard edge | Soft edge |
| --- | --- | --- |
| A ball's shadow on the ground, the ground filling the view | 0.35 to 0.49 ms | 1.34 to 1.64 ms |
| The island | 0.20 to 0.29 ms | 0.40 to 0.60 ms |
| Everything together, from low over the sea | 0.32 to 0.41 ms | 0.41 ms |

The first is the worst case, a lit surface over the whole picture: about a millisecond more, which on that card is most of a frame's time again. Nearly all of it is the three more rays every lit place follows to learn whether it is at an edge; the sixteen at the edges themselves are few. With six round the rim the first view's scene pass took 2.14 ms. A cheaper way was tried and not kept: two rays a place, with the four pixels of each block of two by two sharing what they found. It cost 0.69 ms in the first view but left the edge visibly narrower and speckled. On the software renderer the tests use, which follows rays on the processor, the soft edge made the whole game about half as slow again.

With the day's clock running, a frame differed from the average of the frames before and after it by a little less with the soft edge (0.81 parts in 255, averaged over the picture) than with the hard one (1.13), and by a little more than with 256 rays at each edge (0.73). Nobody has yet watched it move.

A test draws a place under a sheet with a straight edge, for which the share of the sun's disc left showing can be worked out exactly, and checks the drawn light against it at seven places across the edge (`tests/gfx/shading.test.cpp`).

## Seeing the maps

The debug panel's "Shadows" page has the switch between rays and maps, on a GPU that follows rays, the two dials for a soft edge, and two ways of looking at the maps. With rays on no map is drawn, so the two are greyed out until it is turned off.

**Colour by map** tints everything lit by which map it was read from: red for the nearest, then green, blue and yellow (`gfx::View::colour_stretches`, and `stretch_colours` in `shaders/lighting.slang`). Where one map hands over to the next the colours mix, as the maps do. It shows where each map's stretch begins and ends, how much of the view each covers, and where a shadow's edge gets softer because it is read from a further map.

![The shadows scene with each map's stretch coloured](../images/shadow-stretches.png)

*The shadows scene at 2560 by 1440 on a GeForce RTX 4090, reduced to half size, with the debug panel cut off: the nearest map's stretch is red, under the grass's green, and the further ones green, blue and yellow.*

**Show the maps** opens a window with each of the sun's maps as a grey picture: white nearest the sun, black furthest, as the sun sees the scene from above and to one side. The first map covers a short stretch by the eye in fine detail, so its things are large; each map after it covers more ground with the same pixels. The pictures are views of the maps with their one number read as red, green and blue alike (`SunMap::pictures`), shown through ImGui's own sampler, which blends neighbouring pixels: a GPU need not be able to blend depths, and on one that cannot, the window says so instead.

![The sun's four maps of the shadows scene](../images/shadow-map-pictures.png)

*The window on a GeForce RTX 4090, not enlarged.*
