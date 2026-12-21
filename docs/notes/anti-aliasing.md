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
4. Following things that move by themselves: each draws how far it moved on screen ("Things that move by themselves", below). The history pass adds that to what the camera's views say.
5. The debug panel's controls, and switching it on (both in).
6. Shadows made to go with it (see below; in).

## Which fractions

The spots inside the pixel come from the **Halton sequence**: write the frame's number in base 2 and turn its digits round about the point, so 1, 2, 3, 4 (1, 10, 11, 100) become 0.1, 0.01, 0.11, 0.001, which are 1/2, 1/4, 3/4, 1/8. Each new number lands in the widest gap left by the ones before it, so any run of them is evenly spread. Doing the same in base 3 for the other direction gives pairs that never share a row or a column. Random spots would bunch; a fixed grid would line up with the staircases it is meant to hide.

Bevy uses 8 spots before repeating and Godot 16 (`taa/mod.rs` and `renderer_scene_cull.cpp` in their sources). `gfx::jitter_offset` takes the length of the cycle, and the pass that uses it will choose. It refuses more than 1024: a float cannot tell very many Halton numbers apart, and a cycle longer than the frames the average remembers gains nothing.

## Moving a view

`gfx::jittered` adds one small matrix after the camera's. A camera's matrix gives each corner four numbers, and the GPU divides x and y by the fourth, w, to place it on screen. Adding a fraction of w to x before the division therefore moves every corner by the same amount on screen, near or far, which a sideways step of the camera itself would not.

## The mix

`shaders/history.slang` is the pass that does the averaging. It is a full-screen pass like the one to the window (`docs/notes/vulkan.md`, "Passes"), but it reads four pictures: the frame just drawn, the mix so far, which is the **history**, the frame's depths ("Where each place was") and how far each moving thing moved ("Things that move by themselves"). A pass's source can now hold several pictures for this (`gfx::ScreenSource`). What it draws is both what is shown and the next frame's history.

- **A running mix, not a true average.** The result is a tenth of the new frame and nine tenths of the history (`HistoryConstants::fresh_share`; a tenth is Bevy's figure, a sixteenth Godot's). That needs one kept picture however many frames it remembers, and old frames fade out by themselves.
- **The check.** The history is of a moment ago. Where the picture has changed since, mixing it in leaves a ghost. So the history is first pulled in to the colours the new frame has round that pixel: within so many standard deviations of the mean of its nine pixels (`HistoryConstants::spread`, 1 as Bevy has it). On a flat wall that range is nothing wide and a wrong history is thrown out whole; across an edge it is wide, and the history is kept, which is where the smoothing is wanted. Godot and Filament do the same.
- **Brightness and colour apart.** The range is worked out not in red, green and blue but in brightness and two differences of colour ("YCoCg"). A neighbourhood mostly differs in brightness, so the range is long that way and narrow in colour, and a history of the wrong colour is caught even when its red, green and blue are each in range.
- **Squeezed light.** The scene's light has no upper limit. Averaged as it is, one frame's glint would outweigh all the others and the pixel would flicker. The mixing is done on light divided by one more than its largest part, which brings it into 0 to 1, and the result is let out again afterwards (AMD's "reversible tone mapper", which Bevy's shader names as its source; Filament does the same).
- **A number that is not a number** in the history would be mixed into every later frame and never leave, so the pass replaces one with the new frame.

Where the history is read from is the next section but one.

## The kept picture

`gfx::History` (`src/gfx/history.cppm`) owns the history and records the pass.

- **Two pictures, drawn to in turn.** A picture cannot be read and drawn to in the same pass, so the mix cannot be updated in place. Each frame reads the picture drawn last time and draws the new mix to the other one. The one just drawn goes to the screen and is the next frame's history.
- **The first frame has no history.** The pictures start as whatever was in the memory they were given. Until a frame has been mixed, the pass is told to give the new frame the whole share, and then it does not read the history at all. `History::forget` puts it back in that state, for when what is drawn has nothing to do with what was drawn before: another scene, or a camera that has jumped.
- **Layouts.** Both pictures are kept in the layout for being read by a shader between frames. The one about to be drawn to is changed to the layout for that, saying its old contents are not wanted, and changed back after.

## Where each place was

The history is a picture of where things were. When the camera turns, what is at one pixel now was at another a frame ago, and mixing a pixel into the history of the same pixel mixes it into something else: a smear behind everything on screen. So the pass first works out, for each pixel, where that place was in the last frame, and reads the history there.

**From depth.** The scene's pass leaves behind, for every pixel, how far away what it drew is. A pixel's place across and down the screen and its depth are a point in the world, as the camera's matrix wrote it; the inverse of that matrix gives the point back, and the last frame's matrix says where on screen the point was then. The two are multiplied together once per frame into one matrix, `HistoryConstants::back`, and the shader does one multiplication per pixel. This is right for everything that stands still while the camera moves, which is most of a scene. Something that moves by itself was not where this says, and that is piece 4.

**By the nearest depth nearby.** On the edge of a near thing, a pixel shows the far thing behind it in one frame and the near thing in the next, as the spot it is drawn from moves about. Going by the pixel's own depth, the edge's history would be read from two different places in turn. So the depth used is the nearest of five: the pixel's own and four two pixels off towards the corners. The whole edge then moves with the near thing, whose edge it is. Bevy's shader takes the same five.

**Between pixels.** The place it was is seldom the middle of a pixel. Taking the nearest pixel makes the picture jump a pixel at a time. Blending the four round it evenly blurs a little, and since the result is the next frame's history, to be read between pixels again, the blur builds: after a second of turning the picture is soft. The pass reads the sixteen pixels round the place instead, through a curve (the Catmull-Rom spline) that is a little negative one pixel out, which sharpens as much as the blending blurs. Half way between two pixels its weights are -1/16, 9/16, 9/16 and -1/16. Bevy, Godot and Filament read their histories the same way, folding the sixteen into five or nine reads that the GPU blends; here they are read one by one, which is plainer and slower, and can be folded the same way when there are timers to show what it saves.

**No history.** A place that was off the edge of the last frame, or behind its camera, has nothing to be mixed into, and the new frame is shown there as it was drawn: sharp-edged for a frame or two. Something that was hidden behind another thing a frame ago has no true history either, but is not found out this way: the history read for it is of the thing that hid it, and it is the check against the new frame's neighbourhood that throws that out.

**The matrix.** The renderer keeps the view and projection it drew the last frame with, and `gfx::back_to` makes the matrix from that and this frame's. Three things about it:

- Both are the camera's matrices as the game gave them, before the frame's fraction of a pixel is added. That fraction is the thing being averaged away; followed, every frame would be read from where its own spot was and nothing would be smoothed.
- Two views that are the same give exactly the matrix that changes nothing, so a still camera reads each pixel's history from that pixel and no other.
- It is worked out in doubles. A projection's numbers run from the near plane's fraction of a metre to the far distance, and turned back in floats it moves far places by part of a pixel.

![The same part of a moving view with smooth edges off, on as it was, and on now](../images/smooth-edges-moving.png)

*Part of a 2560 by 1440 frame on a GeForce RTX 4090, each enlarged 3 times, while the camera steps sideways and turns (`--camera-drifts`): the turn alone moves the view six pixels a frame, and the step moves near things further. Left, smooth edges off. Middle, on, with the history read from the same pixel: the ball has a second outline where it was, and edges are soft. Right, on, with the history read from where each place was.*

## Things that move by themselves

Where each place was is worked out from the camera's two views, and that is right for whatever stood still. A thing that moved was somewhere else as well. So a scene keeps where each of its things was in the last frame drawn (`Scene::placement_before`), and a small pass after the scene's draws, for every pixel a moving thing covers, how far the thing moved by itself (`gfx::Movement`, `shaders/moved.slang`). The history pass adds that to what the camera's views say, reading it where it reads the depth it goes by: the nearest of the five, so that the edge of a moving thing goes with the thing.

**Only what moved is drawn.** The scene knows which things are not where they were (`Scene::moved`), and the pass draws those again, their shapes alone, and nothing else. In most frames that is a few things out of many.

**The thing's own moving, not the camera's.** For each corner the shader works out two places on the last frame's screen: where the corner really was (the thing's last placement, through the camera's last matrix), and where it would have been had the thing stayed where it is now (its placement now, through the same matrix). The picture holds the second taken from the first. Two things follow. A pixel that holds nothing, which is what the picture is cleared to, means "follow the camera", so the pixels no moving thing covers need no mark. And the fraction of a pixel each frame is moved by never comes into it, since both places are worked out with the last frame's matrix as the game gave it.

**Divided once a pixel.** A place on screen is four numbers of which the first two are divided by the last, and that division does not blend evenly across a triangle that leans away. So the two places travel to the fragment shader undivided, where they do blend exactly, and are divided there.

**In pictures, not pixels.** What is stored is a fraction of the picture's width and height, so the numbers mean the same at any size. Two 16-bit floats a pixel are plenty: a step of ten pixels on a screen 3840 wide is kept to a hundredth of a pixel.

**Over the scene's depths.** A moving thing behind a still one must write nothing where it is hidden. So the pass is given the depths the scene's pass left and tests against them, without writing any. Its own surface is already in those depths, exactly as far away, and the test is "nearer than what is there": so the pass brings every depth it draws a little towards the eye first (`moved_depth_allowance`, a "depth bias", 3 to 6 millimetres at 100 metres). It is more than the one step that would do in principle. The scene's shader and this one work a corner's place out from the same numbers, but they are two shaders, and a GPU's compiler may arrange the sums differently in each and give depths that differ in the last digits. The usual cure is to mark the place as "invariant", which makes the compiler give the same answer wherever the same sum is written; the Slang compiler this is built with cannot say that.

**Behind the camera.** A place that was behind the camera a frame ago was nowhere on that frame's screen. The shader writes a distance no picture is wide enough for (`not_in_view`), so whoever reads it finds the pixel came from outside the picture and has no history.

![Two edges of tumbling cubes with smooth edges off, on without following them, and on following them](../images/smooth-edges-movers.png)

*Two pieces of a 2560 by 1440 frame of the `depth` scene on a GeForce RTX 4090, enlarged 4 times, while the cubes tumble. Left, smooth edges off. Middle, on, with the history read where the camera alone says: the moving edges are bent, and less smooth than still ones. Right, on, following each cube's own moving. Each is from a run of its own, so the cubes are at slightly different points of their tumble.*

**Why a pass of its own**, and not one more output of the shaders that colour things in. A draw is sent its values as push constants, of which Vulkan promises room for 128 bytes. The scene's shaders use 112. Where a thing was is another matrix, 64 bytes. This pass sends two matrices and nothing else, which is the 128 exactly. It also means the scene's pass is not slowed for the many things that do not move.

## In the renderer

Smooth edges are switched on by giving `gfx::Display` a `Smoothing` (the debug panel's "Smooth edges" tick box). They are on unless switched off, there or with `--no-smooth-edges` on the command line. With the tick box ticked, three sliders under it change `Smoothing`'s settings while you look: the new frame's share of the mix, how many deviations from its neighbourhood the history is kept within, and how many spots in a pixel the frames are drawn from. "As they were" puts all three back.

![The smooth-edges sliders in the debug panel](../images/smooth-edges-panel.png)

A frame is then drawn like this:

1. The sun's maps, as before, fitted to the view as it is.
2. The scene, with its matrix moved by this frame's spot in the pixel (`gfx::jittered`). Eight spots, then round again (`Smoothing::cycle`).
3. The things that moved by themselves, drawn again over the scene's depths with how far each moved (`gfx::Movement`).
4. The history pass: the scene's picture mixed into the frames before, each place into where it was a frame ago by the camera's two views and its own moving.
5. The pass to the window, which reads the mix and not the scene's picture. The debug panel is drawn on top afterwards and is not moved or mixed.

![Part of the shadows scene with smooth edges off and on](../images/smooth-edges-off-on.png)

*Part of a 2560 by 1440 frame on a GeForce RTX 4090, the camera still. On the left the part is not enlarged; on the right a piece of the pole is enlarged 4 times. The edges of things are smoothed. The edges of shadows are not, for the reason in the last section.*

- **The history is made when first asked for**, since it is three more pictures the size of the window, and goes when the window's size changes, with the picture the scene is drawn to. Switched off, it is kept but told to forget.
- **A frame that fails** part way (the overlay throws, say) may have been recorded and never run, so the history is told to forget then too.
- **A change of scene** is not something the renderer can see, so the game tells it (`Renderer::start_afresh`), and the new scene's first frame is shown alone.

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

**In the renderer, measured again** on 2026-12-19, the same card and size, on the far edge of the cube's shadow seen from a metre and a half, after a few seconds still. This time the real pass, not a script:

| Smooth edges | Steps |
| --- | --- |
| Off, or on without the two changes | 4.04 |
| On, maps moved and the filter turning, history kept within 1 deviation | 2.66 |
| The same, within 2 | 2.31 |
| The same, within 4 | 0.86 |

![The far edge of the cube's shadow with smooth edges as before and as now](../images/shadow-edges-before-after.png)

*Part of a 3840 by 2160 frame on a GeForce RTX 4090, not enlarged: the far edge of the cube's shadow, the camera still. Above, smooth edges on as they were (the same as off: 4.04). Below, with the maps moved, the filter turning and the history held within 4 deviations (0.86).*

Each frame's neighbourhood is 3 by 3 pixels, and close up the steps are about a hundred pixels apart: round any one pixel the frame looks flat, the check finds little spread, and each frame's own steps come through. Held within 4 deviations the frames are averaged and the steps go. So for a while `Smoothing::spread` started at 4, each of the sun's maps was moved a fraction of its pixel every frame, and the filter read eight places on a disc turned by noise.

**And then in motion, which is where it failed.** All of the above was measured with nothing moving. A shadow that moves, under a turning sun or under a thing that moves by itself, had a fuzzy outline that crawled along with it. The straight edge was an average of frames, and a moving shadow has no frames to average: its grain showed, and the loosely held history trailed behind it. Slowing the sun did not help, and nothing would have for the shadow of a moving airship.

Measured on 2026-12-21, the same card and size, by photographing one instant twice ([scenes.md](scenes.md), "Judging what moves"): once as the last of 120 moving frames and once after the picture had settled. The number is how many pixels differ between the two by more than 8 in 255.

| | The hovering ball's shadow, `shadows` | The whole frame, `day-and-night` |
| --- | --- | --- |
| Maps moved, noisy disc, history within 4 | 1,185 | 19,972 |
| One fixed filter five pixels wide, maps not moved, history within 1 | 120 | 6,300 |

Two pictures of a scene in which nothing moves differ in a few hundred pixels either way, along the outlines of things, so 120 is next to nothing.

![The hovering ball's shadow while it moves, before and after](../images/moving-shadows-before-after.png)

*Parts of 3840 by 2160 frames on a GeForce RTX 4090, not enlarged. Left, the frame while the ball moves; middle, the same instant settled; right, the difference between them, six times over. Above, as it was; below, as it is.*

So shadows no longer lean on the frames before at all. The filter is `lit_share` in `shaders/mesh.slang`: nine reads that weigh the thirty-six map pixels round a place like a tent five pixels wide, the same in every frame. It is the filter made for *The Witness* and the one Bevy ships as its default; the noisy kind is Bevy's "temporal" option, and comes with the same warning. The maps keep still, and the history is held within 1 deviation again, as it is in Bevy.

What it costs: close up, the edge is a little less straight than the average of moved maps was, though far straighter than the old plain filter, and it is softer.

| The crate's shadow from a metre and a half, the camera still | Steps | Edge |
| --- | --- | --- |
| The old plain filter, three pixels wide | 1.26 | 13 pixels wide |
| Maps moved, noisy disc, history within 4 | 0.45 | 14 |
| The fixed filter five pixels wide | 0.69 | 18 |

One more thing was tried and dropped: the fixed filter *with* the maps still moved. Its still edge was the straightest of all (0.37), but held within 1 deviation the edges of shadows that keep still shimmered with the maps' eight-frame round (three times as many pixels changing from frame to frame), and held within 4 moving shadows trailed again.

What would straighten the close edge further without bringing either fault back is more pixels of map where the camera is: a larger first map or a tighter fit of it. That is not done.
