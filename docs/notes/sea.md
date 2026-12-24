# The sea

The sea comes in steps, each a picture that can be judged before the next (issue #324 and those after it, and `docs/PLAN.md`, M3b). The first is a flat surface that reaches the horizon and is lit like everything else. Waves, ripples, shallows and foam come later, and are listed at the end.

What it is built from: the order of work is the one Crest (Bowles, SIGGRAPH 2017 and 2019) and the sea of Atlas (GDC 2019) arrive at, simplest first; the lighting is the renderer's own ([materials.md](materials.md)).

## A surface with no edge (`gfx::SeaSurface`, `shaders/sea.slang`)

The sea has no mesh. A mesh has a size, and whatever size is chosen there is a height from which its edge shows below the horizon. The sea's shader makes four triangles instead, which meet at the place on the sea under the camera, and whose other corners are *endlessly far away*.

- **A corner endlessly far away.** A place in the world is handed to the GPU as four numbers, the last of them 1; the camera's matrix turns them into four more, and the GPU divides by the last to find the pixel ([maths.md](maths.md), "From the world to the window"). Put 0 where the 1 was and the first three stop being a place and become a direction: "as far as you like, this way". The matrix and the GPU treat such a corner like any other, and it lands on the screen where things going that way vanish to, which for a direction along the ground is a point on the horizon. Its depth is 0, the depth of nothing at all ([maths.md](maths.md), "Depth is reversed, and there is no far plane"), so the sea's last row of pixels is as far off as depths can say.
- **Four triangles cover everything.** Each has the place under the camera and two of the four ways along the ground (east and south, south and west, and so on). Whichever way the camera looks, the sea fills the picture up to the horizon and stops there.
- **Each pixel's place.** The four numbers are blended across the triangle as they are and divided in the fragment shader, once a pixel: that gives the pixel's own place on the sea exactly. Dividing first and blending after would not, and could not be done at all for a corner that has no place.
- **It lies level, on a flat world.** The sky's air is worked out for a round planet ([sky.md](sky.md)), on which the horizon from 300 m up is half a degree below level. Everything in the scene stands on a flat world, though, and a sea that curved away would leave a far island hanging above the water. So the sea is flat too, its horizon is exactly level, and it covers the thin strip of the sky's own ground below that.
- **It is made to be drawn in the scene's pass, after the scene,** with the same depth test as a mesh. An island then hides the sea behind it and the sea hides what is under it, and the sea's shader runs only where nothing nearer was drawn. Its depths are kept like any others, so that clouds can stop at it and smooth edges follow it as the camera moves. The renderer does not draw it yet ("What is missing", below): so far only the tests do.
- **From underneath** it is drawn as a surface facing down, lit from below. What the sea looks like from inside is not started.

## How it is lit

Like a mesh, by the same functions (`shaders/lighting.slang`), with three numbers of its own (`gfx::Sea`):

| Number | What it does |
| --- | --- |
| `level` | How high the sea lies, in metres. |
| `colour` | The colour of the water itself: of the light that goes into it, the share that comes back out. Deep sea gives back a few hundredths, most of that blue. It is what the sea looks like from straight above. |
| `roughness` | Stands in for the waves there are none of yet. The rougher, the broader the sun's highlight and the more blurred the sky seen in it. |

- **The sky in it.** Every surface mirrors more the flatter it is looked along. Water bounces a fiftieth of the light off its top seen from straight above (most things bounce a twenty-fifth, which is the lighting's `ordinary_head_on`; the sea is sent `water_head_on`) and nearly all of it at the horizon. So from an airship the sea underneath is the colour of its water, and towards the horizon it turns to the colour of the sky above the horizon. What is mirrored is the picture of the sky that lights the scene ([sky.md](sky.md), "The sky lights the scene"), blurred by the roughness.
- **The sun's highlight** is the one any shiny surface gets, where a mirror would show the sun, as broad as the roughness makes it. The picture of the sky leaves the sun's disc out, so it is not counted twice.
- **Shadows fall on it** from the sun's maps, as on the ground. The sea is not drawn into those maps: it is flat, and has nothing to shade.
- **The air in front of it** dims it and adds its own light with distance, as for everything else. The table of the air stops at its reach, so the sea beyond that is hazed as if it were that far away and no further.

## What is missing

The renderer does not draw the sea yet. This is the surface and its tests; drawing it in the scene's pass, and a scene to see it in, are the next piece.

After that, in the order they are planned:

1. Ripples: moving pictures of bumps, at two or three sizes, growing with distance, with what is too small to see turned into roughness. This is what makes the sun's glitter and stops the far sea looking like glass.
2. A surface with few triangles that reaches the horizon and can be moved up and down.
3. Waves that move it.
4. Shallows and foam round the islands, from a picture of the sea bed's depth.
5. Seeing into the water near the shore.

Not planned yet: the scene mirrored in the sea (only the sky is), and the view from under the surface.
