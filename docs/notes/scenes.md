# Test scenes

A test scene is a small world made to try one thing the engine can do. The game starts in one of them, chosen by name:

```sh
./build/dev/app/airship-delivery --scene airship
```

With no `--scene` it starts in `sunlight`. A name that is not in the list is refused, and the message lists the names.

While the game runs, the debug panel has a list to pick another scene from, with a sentence under it on what the scene shown is for:

![The debug panel with its list of scenes](../images/scene-menu.png)

| Name | What it is for |
| --- | --- |
| `clear-colour`, `triangle`, `square`, `camera`, `depth`, `texture`, `model` | The stages the renderer went through, oldest first. Each has what the one before it had and one thing more. [renderer-stages.md](renderer-stages.md) describes them. |
| `sunlight` | Colour, a texture, depth, a model and sunlight in one picture. The scene the game starts in, and the one `tools/render-smoke.sh` checks. |
| `bright-light` | The same in light far brighter than a screen's white, with an exposure and a tone-mapping curve. |
| `materials` | Rows of balls that differ only in what they are made of, each a tenth rougher or more metallic than the last. |
| `surface-pictures` | Four made-up materials, each on one ball as plain numbers and on another with pictures of its colour, of what it is made of and of its bumps. |
| `shadows` | The latest stage: level ground with things standing on it and held over it, and the shadows they cast. |
| `airship` | The placeholder airship alone, close enough to look round. |
| `detailed-airship` | The detailed airship alone: many parts, twelve materials, no pictures. |
| `scene-from-a-file` | A scene that is a `.glb` file made in Blender, seen from the camera it places, under the sun it places. |

These are not levels of the game, which has none yet. They are where a feature is tried and where it is later seen still to work.

## What a scene is

The scenes live in the module `airship.demo` (`src/demo/`). One scene is a function that returns a `demo::Setup`:

- **`content`**: what is drawn, as a `gfx::SceneSource`. That is a list of models, each with a matrix that says where it stands in the world.
- **`sky`**: the colour of the background.
- **`sun`**: where the light comes from and its colours, as the scene starts. The debug panel can change it afterwards.
- **`camera_position`** and **`camera_target`**: where the scene is first seen from, and the point looked at.
- **`camera_view`**: how wide the camera's view is, as the angle from its bottom to its top. Sixty degrees unless the scene says otherwise; `materials` uses a narrow one from far away, a long lens, so that the balls at the edge of the picture keep their shape. The panel's "Field of view" slider changes it while the scene is shown ([ui.md](ui.md), "Field of view").

- **`animate`**: for a scene in which things move, a function that says where everything is at a given moment. See "Scenes that move" below. Most scenes leave it out and stand still.

`demo::scenes()` is the list: each entry has the name typed on the command line, a title for a menu, a sentence on what the scene is for, and the function that builds it.

The module only describes. It fills in the plain data that `airship.gfx` is handed and never touches the GPU, which is why its tests need no graphics card. The game turns the description into a `gfx::Scene` (models on the GPU) and hands that to `gfx::Renderer::draw_frame` each frame:

```cpp
const demo::Resources resources = demo::load_resources(home / "assets");
const demo::Setup setup = options.scene->build(resources);
scene.emplace(*device, setup.content, renderer->surroundings());
```

`demo::Resources` is every file the scenes use, read into memory once. A `Setup` points at the pixels in it and does not copy them, so the resources have to stay where they are until the `gfx::Scene` has been made.

## Against a reference

`metal-rough-spheres` shows Khronos' MetalRoughSpheres (`assets/khronos/`, kept with Git LFS, CC BY 4.0), a standard test of materials: metal at the top to not at the bottom, smooth on the left to rough on the right, each grey sphere with a yellow one behind it. Khronos publishes a picture of it, and the scene looks at it straight on to compare. It stands under a sky, which lights it and is what the polished spheres reflect: the blue above, the bright horizon and the ground below.

![Khronos' reference picture beside this renderer's](../images/metal-rough-spheres.png)

*Left, Khronos' reference (`screenshot/screenshot.png` in the sample's folder). Right, this renderer on a GeForce RTX 4090, cut to the spheres and reduced to the same height.*

What matches: metal reflects its surroundings and takes its colour from the surface, not-metal shows its own colour under a white sheen; a highlight is a point on the smooth spheres and spreads into a dim glow across to the rough ones, in every row. What does not, and why: the reference is lit by a photograph of a forest, which its smooth metals mirror; this renderer's are lit by the sky it works out from the air, so its smooth metals mirror blue above and brown ground below, the same sky and ground that are drawn behind them. A comparison like for like would need the same photograph as the surroundings.

## Far hills

`far-hills` is the `sky` scene with ranges of plain cones behind it, each range two and a half times further off than the last, from 600 m to 50 km. They are all one dark green, so that what tells one range from the next is the air in front of it and nothing else ([sky.md](sky.md), "The air in front of the scene", has the picture). Like the shadows scene it is a set of cases, not a look for the game. Under Sky, "Air in front, as if" runs from none to twenty times as far.

## A cloud

`cloud` is the far hills with one cloud over them, 4 km off, and a peak standing up into it ([clouds.md](clouds.md) has the pictures). The cloud in front of the peak hides it and the peak hides the cloud behind, and the airship from the sky scene crosses in front of both. The Clouds page of the debug panel has its dials, and the Sun page moves the light round it: behind the cloud for its bright rim, overhead for a white top and a grey base.

## The sea

`sea` is the `sky` scene with its field taken away and the sea in its place ([sea.md](sea.md) has the pictures). The ground the things stand on is left three metres over the water as a deck, which throws its shadow on the sea, and islands as plain cones stand in the water from 400 m to 50 km off. Like the shadows scene it is a set of cases, not a look for the game: the sea meeting things, shadows on it, the sun's highlight, the air in front of the far water. The sea has waves, sixteen trains of them driven the way the ripples drift, which tilt the surface and move it: near the camera the water stands up into crests ([sea.md](sea.md), "Waves"). Four boxes are let go over the water in front of the camera, and again every half minute: a crate, a plank, a raft and a block of foam, which fall in, come up and float ([floating.md](floating.md)). The Sea page of the debug panel has its dials, ripples and waves among them, and the Sun page moves the light: low and ahead for the glitter, behind the camera for the plain colour of the water.

## An island

`island` is the sea scene with its cones taken away and one island made from noise in their place, its middle 1.9 km north of the deck, seen from the air to the south-west ([terrain.md](terrain.md) has the pictures and says how it is made). It is for looking at what the generator makes: the outline, the slopes, the shore. The colours of its ground are made up to tell sand, grass and rock apart. Fly down to the shore to see how plain it is close up, and move the sun on the Sun page to see its slopes lit from each side.

## All together

`all-together` has every piece so far in one place, to see them with each other and not each alone:

![The all-together scene as it opens: the island in the sea under a sky of clouds, and the airship on its way there](../images/all-together.png)

(2560 by 1440 on an RTX 4090, shown at half size.)

It is the `island` scene with more put in. Over it all is a sky of clouds, out to the horizon ([clouds.md](clouds.md), "A sky of clouds"), drifting with a light wind. The detailed airship hangs at its full size 160 m over the sea to the south-west, its nose towards the island, and the camera opens behind it. The deck at the origin keeps the shadows scene's things, with the `lights` scene's orbs among them. And it has a day and a night as `day-and-night` does, with the moon and the stars.

The clock stands still at seven in the morning until "Running" is ticked under "Time of day": a scene for looking round in should not change its light while one looks. With the sun low in the east, a turn to the right from the opening view has its glitter on the water.

Nothing in it is new, and nothing is tuned for it: each piece is as its own scene has it, with its own page on the debug panel. It is not a look for the game. What it is for is the joins, which no scene of one piece shows: the clouds over land and sea at dusk, the sea's ripples under the moon, the island through the air from far off, the orbs against a night that has an island in it.

## Scenes that are files

A scene can be a `.glb` file instead of a function (`demo::file_scene`): its meshes are drawn as one model, from the first camera the file places and under its first directional light as the sun, with the neutral tone curve, since a file's sun may be brighter than a screen's white. Without a camera or a sun, it is seen as a model alone is. Of a file's camera the game takes where it is, the way it looks and its field of view from top to bottom; not its roll, since the game's camera turns and tilts but never leans, nor its shape, since the picture is the window's shape. So Blender can serve as the editor for a test scene. Its sun's strength, written by Blender in lux, is divided by 683 (`demo::lux_per_unit`), so a Blender sun of strength 1 is the game's 1.

![The scene from a file](../images/scene-from-a-file.png)

*`assets/scenes/test-scene.glb` on a GeForce RTX 4090, reduced to half size, the debug panel cut off.*

The one there is, `assets/scenes/test-scene.glb`, is written by `tools/blender/make-test-scene.py`, which says how to run it. To show another file, add it to `demo::Resources` and give it an entry as `test_scene` is.

## Scenes that move

A scene's `animate` is a plain function: given the seconds since the scene was shown and the placements of the scene's items, in order, it changes the ones that move. The game calls it before every frame and hands each result to `gfx::Scene::place`.

- **Moving costs nothing on the GPU.** A model's placement is not stored there. It is a matrix sent with every draw (a push constant, [vulkan.md](vulkan.md)), whether or not it changed since the last frame, so `place` only replaces a number kept on the CPU.
- **Where things are is a function of the time**, not a small step added to where they were. The function can then be tested at any moment without playing the scene up to it, and a slow frame makes things jump ahead, not fall behind.
- **It is real time, not simulation steps.** These are test scenes with nothing to simulate. The game's own moving things will be moved by `airship.sim` in fixed steps, and this is not a first draft of that.
- **The scene the smoke test checks stands still.** `tools/render-smoke.sh` compares points of the `sunlight` picture with expected colours, and a test in `tests/demo/` holds that scene to having no `animate`.

`depth` is the first scene to use it: three cubes that circle the two squares and pass through them.

## Changing scene

Picking a scene in the panel only changes a number: `ui::SceneMenu::current`. The panel does not know what a scene is. The game loop compares that number with the scene being shown and, if they differ, calls `show` in `app/main.cpp`, which

1. destroys the `gfx::Scene`, whose models are not destroyed with it but retired, because a frame that draws them may still be in flight,
2. builds the new scene's `Setup` and makes a `gfx::Scene` from it, and
3. starts the sky, the sun and the camera again as the new scene has them.

Nothing in this waits for the GPU. The old scene's models are destroyed a frame or two later, when the frames that drew them have finished ([vulkan.md](vulkan.md), "Destroying things later").

`--next-scene-every <frames>` moves on to the next scene every so many frames, round and round, with nobody at the menu. It is there for testing: a run with the validation layers on then shows that every scene can be put on the GPU, drawn and taken off again.

`--resize-every <frames>` is its companion: it makes the window smaller, then its opening size again, every so many frames, as if someone were dragging its edge. Each change makes the renderer replace the images it draws to (the swapchain), which nothing else does where the game runs out of sight.

Every scene starts with smooth edges switched on ([anti-aliasing.md](anti-aliasing.md)). `--no-smooth-edges` starts them with it off, as unticking the debug panel's tick box does; `--smooth-edges` is still taken, and says what is so anyway. With the two above, either shows that the pictures kept between frames are replaced with the window's images without trouble.

`--camera-drifts` moves the camera by itself: sideways and turning, one way for 120 frames and back for the next 120, the same every run. It is for looking at how a moving view is drawn, and the smoke test uses it with `--smooth-edges`, except in the starting scene, whose picture is checked point by point, so that the frames before are read from somewhere other than the same pixel.

`--fail-frame <n>` makes frame number n fail once, as if the debug panel had thrown while it was being drawn. The game reports it and goes on. It is for checking that the renderer draws on after a frame fails, and the smoke test's every-scene runs use it at frame 20.

`--note <file>` starts the game as a note of a view says: its scene, with the camera and every setting as they were when the note was saved. `--still` makes time stand still, so that a picture can be taken of the moment that was noted. A note's file can also be a recording, every frame from "Record" to "Stop" on the Note page, which `--note` plays frame for frame. `--save-frames <folder>` writes every frame drawn into a folder as a PNG. All three are described in [view-notes.md](view-notes.md).

## Pictures and checks

`tools/screenshot.sh` runs the game where nothing is seen, on a software GPU, and saves what it drew:

```sh
tools/screenshot.sh shot.png                   # the starting scene, checked point by point
tools/screenshot.sh --scene airship shot.png   # another scene: a picture to look at
tools/screenshot.sh --every-scene shot.png     # round all of them
tools/screenshot.sh --every-scene --smooth-edges shot.png   # the same, with smooth edges on
```

The picture is checked against expected colours, by `tools/render-smoke.sh`, only when no scene is asked for. Then the game is in the scene it starts in, `sunlight`. With a scene's name, that one's included, the script checks only that the debug panel appeared, that the game quit cleanly and that the validation layers said nothing. With `--every-scene` it also reads the game's output as the game runs. The game says `Scene: <name>.` when it shows a scene and `Drew <name> <n> times.` when it replaces one, `n` being the frames of it that were really drawn. The script waits until every scene from `airship-delivery --list-scenes` has been drawn and replaced twice, and fails if that takes more than a minute. So a scene that was built but never drawn fails the check, and a slow machine only makes it take longer. The same run resizes the window every 45 frames (`--resize-every`), and fails if the game never reports a second window size. CI runs the first and the last of the three on every pull request.

## Adding a scene

1. In `src/demo/demo.cpp`, write a function that takes `const Resources &` and returns a `Setup`. `airship_alone` is the shortest example.
2. Add an `Entry` for it to `entries` in the same file. The name is lower-case words joined by hyphens. That puts it in the panel's list as well.
3. If it needs a file that no scene uses yet, add the file to `Resources` and to `load_resources`.
4. Add a row to the table above.
5. Run `tools/screenshot.sh --scene <name> shot.png` and look at the picture.

A new feature of the renderer gets a stage of its own, in the pull request that adds the feature: a function that starts from the stage before it, an entry after the last numbered one, and a section in [renderer-stages.md](renderer-stages.md). Whether the game should then start there is decided each time, because `tools/render-smoke.sh` checks the starting scene's picture point by point.

`tests/demo/demo.test.cpp` builds every scene in the list from the game's real files, so a new one is checked without a new test. Add one if the scene promises something particular.
