# Test scenes

The game has no levels yet. It starts in a test scene, a small world for trying the engine in, and there are three:

| Name | What it is |
| --- | --- |
| `sunlight` | Two squares through each other, a picture on one, and the placeholder airship, under one sun. The game starts here, because `tools/render-smoke.sh` checks this picture point by point. |
| `day-and-night` | A deck with things standing on it and held over it, coloured orbs, and a sky with a sun, a moon and stars that go round: a day every two minutes. |
| `all-together` | "The world" in the panel's list. F flies its airship (`sim::fly`, a simple stand-in for the game's), and G lets a crate go from it (`demo::Dropped`): six crates, the oldest taken again, not kept in a note or a recording, and none let go while time is held (`--still`, a recording playing). The world so far and nothing else: an island in its sea, a sky of clouds, the detailed airship, and a day and a night. The clock stands still at seven in the morning until "Running" is ticked under "Time of day". |

```sh
./build/dev/app/airship-delivery --scene all-together
./build/dev/app/airship-delivery --list-scenes
```

The debug panel has a list to pick another from. A saved note names its scene ([view-notes.md](view-notes.md)), so renaming one breaks the notes that use it.

![The all-together scene as it opens](../images/all-together.png)

## What a scene is

A function in `src/demo/demo.cpp` that returns a `demo::Setup`: what is drawn and where, the sun and sky, the lights, the waves, the boxes afloat, how the picture is exposed, and where the camera starts. `demo::scenes()` lists them. The module fills in plain data for `airship.gfx` and never touches the GPU, so its tests need no graphics card.

`day-and-night` is built in layers, each a function that starts from the one before: `shadows` (the deck), `sky`, `lights`, `night`, `day_and_night`. The ones in between are not in the list. `all_together` stands alone.

- **A `Setup` points at its pictures and does not copy them.** `demo::Resources`, the files read at start-up, must stay where it is until the `gfx::Scene` has been made.
- **Where a moving thing is, is a function of the time**, not a step added to where it was (`Setup::animate`). It can be tested at any moment, and a slow frame makes things jump ahead, not fall behind. This is for test scenes only; the game's own things are moved by `airship.sim` in fixed steps.
- **Changing scene never waits for the GPU.** The old scene's models are retired and destroyed a frame or two later ([vulkan.md](vulkan.md), "Destroying things later").

## Adding one

1. Write a function in `src/demo/demo.cpp` that takes `const Resources &` and returns a `Setup`.
2. Add an `Entry` for it to `entries`. That puts it in the panel's list, in `--list-scenes`, and in the tests and the smoke test, which go round every scene.
3. Add its name to the two places that list the scenes by name: the test "The scenes are the three there are" in `tests/demo/demo.test.cpp`, and `app_lists_its_scenes` in `app/CMakeLists.txt`.
4. If it needs a new file, add it to `Resources`, `load_resources`, `assets/CMakeLists.txt` and `assets/CREDITS.md`.

## How they are checked

`tests/demo/` builds every scene from the game's real files. `tools/render-smoke.sh` runs the game on a software GPU with the validation layers on, in three ways, and CI runs all three:

- With nothing more, it checks the `sunlight` picture against expected colours (`tools/smoke-colours.py` works them out).
- With `--every-scene`, the game goes round its scenes (`--next-scene-every`) while the window changes size (`--resize-every`) and one frame is made to fail (`--fail-frame`), until each scene has been drawn and replaced twice.
- With `--smooth-edges` as well, the same with smooth edges on and the camera drifting (`--camera-drifts`).

`tools/screenshot.sh [--scene <name>] shot.png` does the same in CI's Docker image and keeps the picture.
