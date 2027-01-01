# Airship Delivery

A 3D game in the making: C++26 with named modules, drawn with Vulkan, for Linux and Windows.

**There is no game yet.** What exists is a renderer and its tools, shown in three test scenes. Flying a cargo airship between islands is the working idea, a draft and not a decision; the game's loop, world and look are all open.

![The day-and-night test scene](https://raw.githubusercontent.com/Alextibtab/airship-delivery/main/docs/images/day-and-night.png)

- [[Building and running]]: build it, move the camera, the options worth knowing.
- [[How it is drawn]]: which note explains what.

## Where it stands

| Milestone | State |
|---|---|
| M0 Foundations: build, CI, a window, Vulkan, releases | Done |
| M1 Renderer basics: shaders, depth, textures, glTF models, a sun | Done |
| M2 Renderer groundwork: passes, HDR, physically based materials, shadows, smooth edges, GPU timings | Done |
| M3 Sky and atmosphere: sky, time of day, moon and stars, clouds and their shadows | Under way |
| M3b Sea and islands: a sea with waves, things that float, an island from noise | Under way |
| M4 General systems: input, a scene of objects, assets, sound, saving, physics | Begun: the debug panel, saved views and recordings |
| M5 The game | A draft, not scheduled |
| M6 Release 0.1 | Later |

What is open in each is on the [milestones](https://github.com/Alextibtab/airship-delivery/milestones). The plan and its reasons are in [`docs/PLAN.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/PLAN.md).

## Known faults

- **A shadow's edge is noisy while it moves**, on a GPU that cannot follow rays and so uses shadow maps ([#302](https://github.com/Alextibtab/airship-delivery/issues/302), with a [report](https://github.com/Alextibtab/airship-delivery/blob/main/docs/reports/2026-12-22-shadow-edges.pdf)).
- **The clouds' shadows move in steps** while the day's clock runs fast ([#398](https://github.com/Alextibtab/airship-delivery/issues/398)).

To report one, save a note from the debug panel's Note page: a file holding the scene, the camera and every dial, which the game can be started from again ([view notes](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/view-notes.md)), and attach it to an [issue](https://github.com/Alextibtab/airship-delivery/issues/new/choose).
