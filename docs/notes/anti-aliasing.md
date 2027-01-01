# Smooth edges (anti-aliasing)

A pixel is one colour, so a slanted edge comes out as a staircase. The same happens to anything worked out once per pixel: a shadow's edge, a glint. Anti-aliasing makes such a pixel a mix of the two sides.

## Temporal, not MSAA

- **MSAA** has the GPU test each triangle at several spots in a pixel. It smooths the edges of triangles and nothing else.
- **Temporal anti-aliasing** draws each frame with the whole picture moved a fraction of a pixel, a different fraction every frame, and averages the last several frames. Everything is smoothed. The cost is that the average has to follow things as they move, and start again where it cannot.

Temporal was chosen (2026-12-18) because it smooths everything, and because clouds and soft shadows lean on it: both are drawn with a little noise that is averaged over frames. Bevy, Godot and Filament all ship it.

## A frame with smooth edges on

1. The scene is drawn with its matrix moved by this frame's spot in the pixel (`gfx::jittered`, `gfx::jitter_offset`): eight spots, then round again (`Smoothing::cycle`).
2. The things that moved by themselves are drawn again, with how far each moved (`gfx::Movement`, `shaders/moved.slang`).
3. The clouds are laid over the scene's picture ([clouds.md](clouds.md)).
4. The history pass (`gfx::History`, `shaders/history.slang`) mixes the picture into the frames before.
5. The pass to the window reads the mix. The debug panel is drawn after and is not moved or mixed.

It is on unless switched off: `Display::smoothing`, the panel's "Smooth edges" tick, or `--no-smooth-edges`.

## The spots

From the **Halton sequence**: the frame's number written in base 2 with its digits turned round about the point, and in base 3 for the other direction. Each new spot lands in the widest gap left by the ones before. Random spots would bunch; a grid would line up with the staircases.

`gfx::jittered` adds a fraction of `w` to `x` and `y` before the GPU divides by `w`, which moves every corner by the same amount on screen, near or far. A sideways step of the camera would not.

## The mix

- **A running mix.** A tenth of the new frame and nine tenths of the history (`fresh_share`; Bevy's figure). One kept picture, however many frames it remembers.
- **The check.** Where the picture has changed, mixing the history in leaves a ghost. So the history is first pulled in to the colours the new frame has round that pixel: within so many standard deviations of the mean of its nine pixels (`spread`). On a flat wall a wrong history is thrown out whole; across an edge the range is wide and the history is kept, which is where smoothing is wanted.
- **`spread` is 4, where Bevy holds to 1.** Close up, a shadow map's steps are a hundred pixels apart, so round any one pixel the frame looks flat and a tight check lets each frame's own steps through. The looser hold is safe because things that move are followed.
- **Brightness and colour apart** (YCoCg): the range is long in brightness and narrow in colour, so a history of the wrong colour is caught.
- **Squeezed light.** Averaged as it is, one frame's glint would outweigh all the others and the pixel would flicker. The mixing is done on light divided by one more than its largest part, and let out again after (AMD's reversible tone mapper).
- **A number that is not a number** in the history would never leave, so the pass replaces one with the new frame.

The history is two pictures drawn to in turn, since a picture cannot be read and drawn to in one pass. `History::forget` starts it again: on the first frame, after a frame that failed, and on a change of scene, which the game has to tell the renderer of (`Renderer::start_afresh`).

## Where each place was

When the camera turns, what is at one pixel now was at another a frame ago. Mixing a pixel into the history of the same pixel smears everything.

- **From depth.** A pixel's place on screen and its depth are a point in the world; the last frame's matrix says where that point was then. The two are multiplied once a frame into `HistoryConstants::back` (`gfx::back_to`).
- **The matrices are the game's, before the frame's fraction of a pixel.** That fraction is what is being averaged away; followed, nothing would be smoothed.
- **In doubles.** Turned back in floats, a projection moves far places by part of a pixel.
- **By the nearest of five depths** (the pixel's own and four towards the corners), so that the edge of a near thing moves with the thing. Bevy takes the same five.
- **Read through a Catmull-Rom curve** over sixteen pixels. Blending the nearest four blurs a little, and since the result is the next frame's history the blur builds: after a second of turning the picture is soft. The curve sharpens as much as blending blurs.
- **No history** for a place that was off the last frame's edge: the new frame is shown there as drawn.

![The same part of a moving view with smooth edges off, on reading the same pixel, and on reading where each place was](../images/smooth-edges-moving.png)

## Things that move by themselves

The camera's two views are right for whatever stood still. A scene keeps where each thing was in the last frame (`Scene::placement_before`), and a small pass draws, for every pixel a moving thing covers, how far it moved by itself. The history pass adds that.

- **Only what moved is drawn** (`Scene::moved`).
- **The thing's own moving, not the camera's**: where the corner was, less where it would have been had the thing stayed put, both through the last frame's matrix. So a pixel holding nothing means "follow the camera", and pixels no moving thing covers need no mark.
- **Divided once a pixel.** A place on screen does not blend evenly across a leaning triangle once divided by `w`, so the two places travel undivided and are divided in the fragment shader.
- **A depth bias** (`moved_depth_allowance`) brings its depths a little towards the eye, because it tests against depths the scene's shader wrote, and two shaders may round the same sum differently. The usual cure is to mark the place "invariant", which this Slang compiler cannot say.
- **A pass of its own** because Vulkan promises 128 bytes of push constants, the scene's shaders use 112, and where a thing was is another 64.

Clouds are in no picture of how far things moved, so a cloud is mixed as if it were as far off as what is behind it.

## What it will and will not do for shadows

Temporal anti-aliasing alone does not straighten a shadow map's stepped edge: the steps are in the map, which is the same every frame, and averaging the same thing changes nothing. So with smooth edges on, each of the sun's maps is moved by a fraction of one of its own pixels each frame, and the filter reads on a disc turned by noise (`lit_share_turning` in `shaders/lighting.slang`), so that the average is of different steps. A still edge then comes out straight. A moving one is noisy ([shadows.md](shadows.md), issue #302).
