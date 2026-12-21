---
name: run
description: Build and run Airship Delivery to see a change working, without opening a window on the desktop. Use when asked to run, start, launch or screenshot the game, or to check that a change works in the real executable and not only in tests.
---

# Running the game

**Do not start the game with a real window yourself.** The owner works on a tiling desktop, and every new window rearranges the ones they are using. Pick the lowest step below that answers the question. All of them are invisible except the last, which is the owner's to run.

## 1. Does it build and do the tests pass?

```sh
cmake --workflow --preset dev    # or asan, release
```

The tests open the GPU but never a window.

## 2. Does the executable start, run and exit cleanly?

```sh
./build/dev/app/airship-delivery --headless --frames 120
```

`--headless` uses SDL's dummy video driver: no window, no GPU, no drawing. It exercises start-up, the event loop, the fixed-step simulation and shutdown. `--scene <name>` picks one of the test scenes (`docs/notes/scenes.md`); a headless run still reads its files and builds it in memory. `--frames N` stops after N frames; without it the game runs until it is told to quit.

## 3. What does it draw?

```sh
tools/screenshot.sh <scratchpad>/shot.png
```

This builds the working tree, uncommitted changes included, inside the CI image and runs the game there in a display that exists only in memory. Then look at the PNG with the Read tool. The script prints the game's output and fails if `tools/render-smoke.sh` does: the validation layers reported something, the game did not quit cleanly, or the picture is not what that script expects. If the picture changed on purpose, update the expectations at the top of `tools/render-smoke.sh` in the same change, because CI runs it too.

- `--preset asan` runs the sanitizer build. The default is `release`.
- `--scene <name>` photographs another test scene (`docs/notes/scenes.md` lists them, and so does `airship-delivery --list-scenes`). The picture is then not checked point by point: only that the game drew, quit cleanly and set off no validation message. Look at it yourself.
- `--every-scene` sends the game round all the scenes until each has been drawn and replaced twice, resizing the window all the while, and fails if that does not happen within its time limit, which grows with the number of scenes (`every_scene_seconds_each` in `tools/render-smoke.sh`). Use it after adding a scene, or changing how scenes are made or how the renderer rebuilds its swapchain.
- `--smooth-edges`, after either of those or alone, has the game draw with smooth edges on (`docs/notes/anti-aliasing.md`) and, except in the starting scene, where the picture is checked point by point, the camera moving by itself. Without it the script tells the game `--no-smooth-edges`, so the plain way of drawing is checked too; the game itself starts with smooth edges on. Use it after changing the history pass or how the renderer keeps its pictures between frames.
- The first run in a checkout builds the image and the dependencies and takes several minutes. Later runs there rebuild only what changed. Each checkout, a Git worktree included, keeps its own build.
- Give the screenshot a path in the scratchpad, never inside the repository.

What this cannot tell you:

- **Performance.** The GPU is Mesa's software renderer and there is no vertical sync, so frame times mean nothing.
- **Input.** Nothing moves the mouse or presses keys.
- **Wayland and Windows.** The display is X11.

## 4. A real window

When only a real window will do (input, resizing, how it feels), give the owner the command and say what to look for:

```sh
cmake --workflow --preset dev && ./build/dev/app/airship-delivery
```

Escape or the close button quits. If the owner asks you to launch it yourself, ask where it should appear first.

## Reporting

Say which of these steps you ran and what each showed. A change checked only at steps 1 to 3 has not been seen in a real window or on Windows; say so.
