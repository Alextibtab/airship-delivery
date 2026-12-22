# Shadows

How the sun's shadows are made. This note grows with the work; the last section says what is built so far.

## A shadow map

A place is in the sun's shadow if something stands between it and the sun. The renderer cannot ask that of every pixel directly: it draws triangles, it does not follow rays. So it asks the question the other way round, once for the whole frame.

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

- **The image travels with the frame's values**, like the picture of the surroundings ([vulkan.md](vulkan.md), "Values for the whole frame"). It is the same image every frame, so each frame's set is pointed at it once. What is handed over is the split maps (`SunMap::splits`; "Edges finer than a pixel", below): for each pixel two depths and a share.
- **The shader reads it a pixel at a time, by number**, and does the comparing itself (`lit_share`). No sampler blends or compares anything: a split map's three numbers mean something only together, and blending them between neighbours would give depths that belong to no surface. (Until the split maps, the map was read through a sampler that compares: asked for a place and a depth, it answered how much of the four nearest pixels was no nearer the sun.)
- **Off the edge of the map there is no shadow.** The shader counts a pixel that is off the map as letting all the sun past.
- **A map nobody has drawn says the same.** `SunMap` fills its split maps with "nothing in shadow" when it is made. A frame whose view asks for no shadows still has the maps in its set, because the set's shape is fixed; with nothing in them, and with the frame's values saying there are none, they cost nothing and shade nothing.
- **Where the map is** goes in `FrameConstants` (`gfx::shadowed` fills it in): the sun's matrix, the width of a map pixel in the world, how many pixels there are, and the two distances between which shadows fade out.

## Reading the map

`sun_reaching` in `shaders/mesh.slang` answers one question for the place a pixel shows: how much of the sun gets there, from 0 to 1. Only the sun's own light is multiplied by the answer. Light from the surroundings is not: a shadow is lit by the sky.

- **Where on the map, and how deep.** The sun's matrix turns the place into a spot on the map and a depth. That depth is compared with what the map's pixels round the spot hold.
- **A place is not looked up where it is.** A map pixel holds one depth for a patch of ground several centimetres across, and on any surface tilted to the sun part of that patch is nearer the sun than the pixel says. Compared as it stands, such a surface shades itself in stripes ("shadow acne"). So two things are done, both by more the more the surface is tilted, and both measured in map pixels, because the error is:
  - the place is moved off its surface, along the way the surface faces, by up to one map pixel's width (`shadow_lift`) before it is looked up;
  - every depth drawn into the map is pushed away from the sun by twice what the surface's depth changes from one pixel to the next (`PipelineOptions::slope_bias`, which is Vulkan's `depthBiasSlopeFactor`: the GPU works the slope out for each triangle).
- **Too much of either and shadows come loose from what casts them**: light leaks under the foot of a wall. The sizes are the ones Filament uses. Others were tried on the test scene against a picture of it traced in Blender: no push in the map and a lift of one pixel left stripes on the ground; a lift of two with no push cured the stripes and let light in at the crate's foot.
- **Soft edges.** One pixel's answer gives an edge as jagged as the map's pixels. So the answer is a blend of the thirty-six pixels round the place, each asked on its own and each counting for a bell curve of how far its middle is from the place (`lit_share`; the bell is 0.9 pixels wide and reaches nothing three pixels out, so no pixel comes into the blend or leaves it with a jump). The softness is the same everywhere, about two map pixels. A shadow that is sharp at the foot of a pole and blurred at its far end takes more, and is not done. The blend is the same every frame and takes nothing from the frames before. (It was first sixteen pixels in four reads through the comparing sampler, Ignacio Castaño's arrangement from *The Witness*, and then eight reads on a disc turned differently every frame and left to the mixing of frames to smooth, which is what made moving shadows fuzzy.)
- **Where shadows stop.** Beyond the reach a view asks for (`Shadows::farthest`) there are none, and over the last fifth before it they fade, so that no line shows on the ground where the map ends. Off the edge of the map there are none either. The reach is measured straight ahead of the eye, as it is when the map is fitted, and not along the line from the eye to a place: shadows stop at a flat wall across the view, not at a ball round the camera. So everything the map covers is used, corners of the screen included, which is how Godot measures its fade too (by depth in the view). The price is that the wall turns with the camera, and a far shadow at the side of the view can fade as the camera turns away from it.

**How sharp, how far.** One map of 2048 pixels a side has to cover everything out to the reach. At 30 m a pixel is 3.5 cm of ground, which is what the test scene was first drawn with. At 60 m it is 7 cm, and a pole's shadow all but goes. That trade is what several maps at once are for: a small sharp one near the camera and wider, coarser ones beyond. The test scene is drawn with several now (below). The numbers are still stopgaps: nothing about the game has decided how far shadows must reach.

## Several maps at once

One map is either sharp or far reaching, never both. The cure is several maps of the same size ("cascades"): a small one round what is near the camera, where a pixel of the map is under a centimetre of ground, and each one after it covering more ground with the same pixels. Far things are small on screen, so a coarse map there looks no coarser than a fine one close by.

- **Where each map stops** (`gfx::cascade_ends`). The first stops at a chosen distance (`Shadows::first_ends`), the last where shadows stop (`Shadows::farthest`), and the ones between at distances that grow by the same multiple each time: 8, 32, 128 and 512 m for four maps from 8 to 512. Two numbers then say everything: how sharp shadows are up close, and how far they reach. This is how Bevy divides them. Godot and Filament take the ends as fractions of the reach instead, which is the same freedom with less meaning in each number.
- **Each map starts before the last one stops** (`Shadows::overlap`, a fifth). Where two maps both cover the ground, the shader can fade from one to the other, and no line shows where the sharp map gives way to the coarse one.
- **Each map is the sun's view of the ball round its own stretch** (`gfx::cascades`), by the same two steps as one map: `ball_round`, then `sun_view`. So each moves over the world in whole pixels of its own, and none of them swims.

- **The maps are one image** (`gfx::SunMap`): a stack of pictures of one size, which Vulkan calls an image with several *array layers*. A shader is handed the whole stack through one binding and reads it by a place and a number, so choosing a map costs nothing. Each map is drawn by a pass of its own, to a view of its layer alone. Vulkan can draw to several layers in one pass (`VkRenderingInfo::layerCount`), but then something has to send each triangle to its layer: a geometry shader, or the multiview feature. A pass for each map needs neither, and each has a matrix of its own to be drawn with anyway. The stack always has room for four maps, 64 megabytes at 2048 pixels a side, whether or not a view uses them all.
- **Each map's pass has frame values of its own**, since each is drawn with a different matrix. The frame's own values carry all the matrices, with each map's pixel size and stretch, for the shader that lights surfaces (`gfx::shadowed`).

- **Which map a place is read from** (`sun_reaching` in `shaders/mesh.slang`). The shader works out how far ahead of the eye the place is and takes the first map whose stretch has not ended before it: the sharpest that covers it. Every place on screen within a map's stretch is inside that map's ball, so the map has it.
- **Mixing over the overlap.** From where the next map starts to where this one stops, the place is read from both and the two are mixed, in step with how far through the overlap it is. That costs twice the reads there. Bevy does the same. Without it a line shows across the ground where a shadow's edge changes from sharp to soft. With an overlap of more than about half, a map can start before the map two before it has ended; the mixing then waits until the map before it has taken over, so that it always begins from none of the further map.
- **What it comes to.** A view that asks for shadows and says no more gets four maps, the first ending 8 m ahead and the last 150 m (Bevy's reach). With the test scene's camera (60 degrees, 16:9) and maps of 2048 pixels, a pixel of each is 0.9, 2.4, 6.5 and 17 cm of ground, where one map out to 30 m had 3.5 cm everywhere. Both numbers are a view's to choose: 8 m and 1 km gives 0.9, 4.6, 23 and 115 cm.
- **What it costs.** The scene's shapes are drawn once more for every map, all of them, whether a map can see them or not. Leaving out what a map cannot see is for when there is a scene large enough to notice.

![Three parts of the test scene, each drawn three ways: with one map out to 30 m, with four maps out to 150 m, and traced in Blender](../images/shadow-cascades.png)

Left, one map out to 30 m. Middle, four maps out to 150 m. Right, the same scene traced in Blender's Cycles. With four maps the edges by the camera are as sharp as the traced ones, and the far posts have their shadows.

## Edges finer than a pixel

A map keeps one depth for each of its pixels, so it knows a caster's outline only to the nearest pixel. Close up that is coarse: a pixel of the nearest map is 0.9 cm of ground, which from a metre or two away can be ten screen pixels, and under a low sun it is drawn out along the ground to twenty or more. A soft edge made when the map is read (above) blurs the steps and does not move them. And they do not stay still: the map's grid is laid across the sun's view, so as the sun turns the grid turns, and every step along every shadow's edge creeps.

Nothing done when the map is read can put back what the map never kept. What was tried, on the day-and-night scene with the sun low and turning fast: a larger blur shows the same steps, softer; maps of 4096 pixels a side nearly cure it and maps of 8192 do, at four and sixteen times the memory and drawing. What cures it is knowing *where inside a pixel* the outline is.

- **Several depths a pixel** ("multisampling", `ImageOptions::samples`). A GPU can keep several values for each pixel of an image, each taken at a place of its own inside the pixel. A triangle that covers part of a pixel fills only the places it covers. It is the oldest way of smoothing the edges of what a camera sees; here it is the sun's view that is drawn with it. With four depths a pixel the places are spread so that no two share a row or a column of the pixel, so an outline that runs nearly along the map's grid, which is the kind whose steps are long and show most, is known to a quarter of a pixel. Vulkan promises four on every GPU; `depth_samples` says whether there are more.
- **Such an image cannot be blended or compared by a sampler.** A shader reads one value of one pixel at a time, and reading every depth of every map pixel near a place, for every pixel on screen, is far more reading than a plain map takes.
- **So each map is gathered into a split map** (`shaders/sun-split.slang`, `SunMap::splits`). Most pixels see one surface. A pixel on an outline sees two: the caster at some of its places, and what is behind it at the rest. Its depths are parted half way between the nearest and the furthest, and three numbers are kept: the average depth of the nearer part, the average depth of the further part, and the share of the pixel the nearer part covers. A pixel that sees three surfaces is kept as two; one steeply tilted surface is parted into its nearer and further halves, which changes nothing, since both are that surface.
- **A full-screen pass does the gathering**, once for each map, straight after the map's shapes are drawn: the image with several depths a pixel is one map's worth, drawn over by the next map, and only the split maps are kept.
- **The pass is built knowing how many depths a pixel there are** (a "specialization constant", `ScreenPassOptions::built_in_numbers`). A shader's settings are usually sent with each draw and read as it runs. A specialization constant is instead written into the shader when its pipeline is made, before the GPU's own compiler sees it, as if it had been typed in the source. The count never changes while the game runs, and with it known the compiler lays the shader's loops over a pixel's depths out flat. On CI's GPU done in software that halved what the pass costs.
- **Why two depths and not an average.** The well-known way of making depths blendable is to keep averages of the depth and of its square ("variance shadow maps", and their relatives), and it was tried first. Those maps cannot tell two casters at different heights from one caster with a soft edge, and light leaks along one shadow's outline wherever it crosses another's. The leak is worst when the two casters are far apart in height, which an airship over a town always is. Two depths and a share are compared exactly when they are read, and cannot leak. Keeping them this way is this project's own arrangement of those two known pieces, not a method taken from an engine.
- **What it costs.** The scene's shapes are drawn a second time for every map (until the plain maps go), into an image of 64 megabytes at four depths a pixel. The split maps are four 32-bit numbers a pixel, of which three are used: 256 megabytes for four maps of 2048, four times the plain maps. Both depths need all 32 bits, as the plain maps' do; a leaner arrangement is for when memory is counted. In time, what is added goes by the maps' pixels and not the window's: on a GeForce RTX 4090 the whole shadows pass goes from 0.05 ms to about 0.35 with four depths a pixel (measured on the prototype of this, before it was tidied). On CI's GPU done in software it is far more: a frame of an empty scene goes from 7 ms to 59 on four processors, most of it the gathering, which is why the smoke test's every-scene runs ask for small maps (`--sun-map-pixels`, [scenes.md](scenes.md)).

**How a split map is read** (`lit_share` in `shaders/mesh.slang`). A pixel answers for itself, exactly: at a depth no further from the sun than its nearer surface, all of the sun gets past; behind its further surface, none; between the two, what the nearer surface leaves uncovered. So a pixel that a caster's outline crosses answers with how far across it the outline is, and as the caster or the sun moves the answer changes a little at a time and not all at once when the outline passes the pixel's middle. The answers of the pixels round a place are then blended ("Soft edges", above). Nothing here is noisy and nothing leans on the frames before, so a shadow that moves has the edge a still one has.

Because the comparing is exact and done before any blending, a surface between two casters is either in front of a pixel's nearer surface or behind it, and no light leaks where shadows cross, which is where the averaged maps failed.

- **What went with it.** The sun's maps are no longer moved by a fraction of a pixel each frame, the filter no longer turns, and the mixing of frames holds the history as tightly as it does for everything else (`Smoothing::spread` is 1 again, from 4; [anti-aliasing.md](anti-aliasing.md)). Those three were how a still shadow's steps were averaged away, and why a moving one was fuzzy.
- **What it is not.** The arrangement is this project's own putting together of known pieces: shadow maps drawn with multisampling are what the averaged kinds are usually made from, and comparing exactly is what a plain map does. I know of no engine that ships it in this form. The method engines are moving to for exact edges is tracing a ray to the sun for each pixel on screen, which needs a GPU that can ([PLAN.md](../PLAN.md), decision 14, is whose).
- **Thin things fade.** A caster thinner than a map pixel covers a share of the pixels it crosses and its shadow is that much paler, steadily; with one depth a pixel it came and went.
- **One thing is a little worse.** The place's own depth is compared with pixels up to three away, where a tilted surface is at another depth. The push and the lift ("Reading the map") cover that for a surface shading itself. Something lying within about five map pixels' width of a surface it is parallel to lets about a thousandth of the sun under it. Comparing each pixel against the surface's own slope would cure that, and is not done.
- **What it costs in time.** On a GeForce RTX 4090 at 3840 by 2160, with eight depths a pixel: the shadows pass 0.05 ms to 0.59, and the scene's pass, which now makes thirty-six reads where it made eight, 0.13 to 0.30. With the card idling between frames, as it does when a frame is this light, the same passes read 0.28 to 2.1 ms and 0.44 to 0.54. The shadows pass does not depend on the window's size. Four depths a pixel, which every GPU has, take about a third off the shadows pass (0.34 ms on the prototype); the edges were judged with eight.

![Two frames, one after the other, of shadows under a low sun that is turning fast: as they were on the left, and read from split maps on the right](../images/shadow-edges-split.png)

*Parts of two 3840 by 2160 frames, one after the other, on a GeForce RTX 4090, enlarged twice, in the day-and-night scene with the sun about 12 degrees up and the day running at an hour a second, the camera 1.2 m above the ground. Left, the maps read with the turning filter and the frames mixed: the steps of the map's pixels and a comb where the frames disagree. Right, split maps. Top two rows, the airship's shadow; bottom two, the edge of a wall's. The fins' tips on the right are streaked: they are thinner than a pixel of the map there.

## What is built so far

- The ball round what the camera sees and the sun's view of it, with tests.
- The pipeline and shader that draw a scene's shapes into a map, tested by drawing one and reading the depths back.
- The renderer draws the map every frame for a view that asks for shadows, and hands it to the shaders with the frame's values.
- Surfaces lit by the sun read the map, with soft edges. Stage 12 of [renderer-stages.md](renderer-stages.md) is the scene to judge them on.
- A view's shadows are divided among up to four maps, kept as one stack, and each place is lit by the sharpest map that covers it: by default four maps out to 150 m.
- Every map is also drawn with several depths a pixel and gathered into a split map, which says how much of each pixel a caster covers, and the split maps are what surfaces lit by the sun read. The plain maps are still drawn, for the debug panel's pictures of them and for their tests; they are to go.

Still to come: controls in the debug panel for how many maps, where the first ends and how far they reach.

One limit is known already. Places in the world are floats, and a float has about seven digits. Tens of kilometres from the middle of the world the map's whole-pixel steps stop being whole, and shadows there will shimmer. The cure is to draw everything relative to the camera, which is a change to the whole renderer and not to shadows.

## Seeing the maps

The debug panel's "Shadow maps" section has ways of looking at how the shadows are made.

**Colour each map's stretch** tints everything lit by which map it was read from: red for the nearest, then green, blue and yellow (`gfx::View::colour_stretches`, and `stretch_colours` in `shaders/mesh.slang`). Where one map hands over to the next the colours mix, as the maps do. It shows where each map's stretch begins and ends, how much of the view each covers, and where a shadow's edge gets softer because it is read from a further map.

![The shadows scene with each map's stretch coloured](../images/shadow-stretches.png)

*The shadows scene at 2560 by 1440 on a GeForce RTX 4090, reduced to half size, with the debug panel cut off: the nearest map's stretch is red, under the grass's green, and the further ones green, blue and yellow.*

**Show the maps** opens a window with each of the sun's maps as a grey picture: white nearest the sun, black furthest, as the sun sees the scene from above and to one side. The first map covers a short stretch by the eye in fine detail, so its things are large; each map after it covers more ground with the same pixels. The pictures are views of the maps with their one number read as red, green and blue alike (`SunMap::pictures`), shown through ImGui's own sampler, which blends neighbouring pixels: a GPU need not be able to blend depths, and on one that cannot, the window says so instead.

![The sun's four maps of the shadows scene](../images/shadow-map-pictures.png)

*The window on a GeForce RTX 4090, not enlarged.*
