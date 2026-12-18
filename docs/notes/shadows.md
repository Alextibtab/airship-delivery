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

- **The image travels with the frame's values**, like the picture of the surroundings ([vulkan.md](vulkan.md), "Values for the whole frame"). It is the same image every frame, so each frame's set is pointed at it once.
- **Its sampler compares.** Asked for a place on the map with a depth, it answers how much of what it holds round there is no nearer the sun than that depth: 1 for lit, 0 for shadowed, and something between where the four nearest pixels disagree. The comparison is "at least", because depth is reversed.
- **Off the edge of the map there is no shadow.** The sampler reads a border of depth 0 there, the furthest from the sun there is, and nothing is behind that.
- **A map nobody has drawn says the same.** `SunMap` clears itself when it is made. A frame whose view asks for no shadows still has the map in its set, because the set's shape is fixed; with nothing in it, and with the frame's values saying there are none, it costs nothing and shades nothing.
- **Where the map is** goes in `FrameConstants` (`gfx::shadowed` fills it in): the sun's matrix, the width of a map pixel in the world, how many pixels there are, and the two distances between which shadows fade out.

## What is built so far

- The ball round what the camera sees and the sun's view of it, with tests.
- The pipeline and shader that draw a scene's shapes into a map, tested by drawing one and reading the depths back.
- The renderer draws the map every frame for a view that asks for shadows, and hands it to the shaders with the frame's values. No shader reads it yet, so no picture has changed.

Still to come, each its own change: reading it when a surface is lit, with soft edges; several maps at once for near and far ("cascades"); controls in the debug panel and a test scene.

One limit is known already. Places in the world are floats, and a float has about seven digits. Tens of kilometres from the middle of the world the map's whole-pixel steps stop being whole, and shadows there will shimmer. The cure is to draw everything relative to the camera, which is a change to the whole renderer and not to shadows.
