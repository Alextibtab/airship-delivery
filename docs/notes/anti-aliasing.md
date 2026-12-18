# Smooth edges (anti-aliasing)

A pixel is one colour. Where the edge of a triangle crosses a pixel, the pixel is drawn wholly as one side or wholly as the other, and a slanted edge comes out as a staircase. The same happens to anything else with a sharp edge that is worked out once per pixel: the edge of a shadow, a glint on a shiny surface. Anti-aliasing is whatever makes such a pixel a mix of the two sides, in the share that each covers.

## The method chosen: temporal

The plan left the choice between two methods until the renderer drew in several passes. It was made on 2026-12-18.

- **MSAA** (multisampling) has the GPU test each triangle at several spots in a pixel. It smooths the edges of triangles and nothing else: a shadow's edge and a glint are worked out once per pixel whatever it does.
- **Temporal anti-aliasing** draws each frame with the whole picture moved a fraction of a pixel, a different fraction every frame, and averages the last several frames. Everything in the picture is smoothed, because everything was drawn from several spots in the pixel. The cost is that the average has to follow things as they move, and where it cannot (something newly uncovered), it has to start again. Done badly it smears or flickers.

Temporal was chosen because it smooths everything, and because what comes later leans on it: clouds and fog in M3 are usually drawn with a little noise that is averaged over frames, and so are soft shadows. Bevy, Godot and Filament all ship it.

## The pieces

1. **Which fraction of a pixel, and moving a view by it** (`src/gfx/jitter.cppm`). This is arithmetic, with no GPU in it.
2. A picture kept from the frame before, and a pass that mixes each new frame into it.
3. Following the camera: finding where each pixel was in the last frame from its depth and the last frame's view.
4. Following things that move by themselves: each draws how far it moved on screen.
5. The debug panel's controls, a test scene, and switching it on.
6. Shadows made to go with it (see below).

## Which fractions

The spots inside the pixel come from the **Halton sequence**: write the frame's number in base 2 and turn its digits round about the point, so 1, 2, 3, 4 (1, 10, 11, 100) become 0.1, 0.01, 0.11, 0.001, which are 1/2, 1/4, 3/4, 1/8. Each new number lands in the widest gap left by the ones before it, so any run of them is evenly spread. Doing the same in base 3 for the other direction gives pairs that never share a row or a column. Random spots would bunch; a fixed grid would line up with the staircases it is meant to hide.

Bevy uses 8 spots before repeating and Godot 16 (`taa/mod.rs` and `renderer_scene_cull.cpp` in their sources). `gfx::jitter_offset` takes the length of the cycle, and the pass that uses it will choose. It refuses more than 1024: a float cannot tell very many Halton numbers apart, and a cycle longer than the frames the average remembers gains nothing.

## Moving a view

`gfx::jittered` adds one small matrix after the camera's. A camera's matrix gives each corner four numbers, and the GPU divides x and y by the fourth, w, to place it on screen. Adding a fraction of w to x before the division therefore moves every corner by the same amount on screen, near or far, which a sideways step of the camera itself would not.

## What it will and will not do for shadows

Measured on 2026-12-18, on a GeForce RTX 4090 at 3840 by 2160, on the stepped edge of the crate's shadow in the shadows scene seen from about a metre and a half (2048-pixel maps, the first ending 8 m ahead). Sixteen frames were captured and averaged by a script that does what the pass in piece 2 will do, including its check that refuses a history that looks nothing like the new frame. The number is how far the edge strays from a straight line, in screen pixels (root mean square).

| What was drawn | Steps |
| --- | --- |
| One frame, as now | 4.2 |
| Each shadow map moved by a fraction of one of its own pixels every frame, today's filter | 3.6, and the edge flickers |
| A noisy shadow filter (eight reads on a disc, turned differently for each pixel and frame), the maps not moved | 3.3 |
| Both: the maps moved and the noisy filter | 2.0, or 1.3 with a looser check |
| The sixteen frames with the maps moved simply averaged: the most there is to be had | 0.6 |

So temporal anti-aliasing alone does not straighten a shadow's edge: the steps are in the map, which is the same every frame, and averaging the same thing changes nothing. Moving the map each frame, as the camera's picture is moved, puts the steps somewhere else each time, and the noisy filter is what lets the check accept the average. The two together, on top of the pass, are piece 6. This was measured for a still camera only, and without the camera's own move, which smooths an edge by a pixel and not by the several pixels these steps are tall.
