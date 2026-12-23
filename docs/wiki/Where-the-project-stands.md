# Where the project stands

The order of work is: first what any game needs and what makes any game look good, then the game itself. Each milestone is a [GitHub milestone](https://github.com/Alextibtab/airship-delivery/milestones) made of small pull requests. The plan they come from is [`docs/PLAN.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/PLAN.md#6-milestones).

| Milestone | What it is | State |
|---|---|---|
| M0, Foundations | The repository, the build, CI on Linux and Windows, a window, Vulkan, the debug panel, releases | Done |
| M1, Renderer basics | Shaders, a triangle, depth, a camera, textures, models from glTF files, sunlight | Done |
| M2, Renderer groundwork | Several frames in flight, drawing in passes, bright light and tone mapping, physically based materials, shadows, smooth edges, GPU timings | Done |
| M3, Sky and atmosphere | A physically based sky with the time of day, a moon and stars; then clouds, fog and the sky lighting the scene | Under way |
| M3b, Sea and islands | The sea, then islands made from noise | Begun |
| M4, General systems | Input, a scene of objects, an asset pipeline, sound, saving, physics, large ground | Begun, with tools for looking into faults |
| M5, The game | Flight, the world, deliveries | A draft; nothing scheduled |
| M6, Release 0.1 | Settings, key rebinding, packaging, a public build | Later |

## What is not decided

The game itself. The pitch in the plan (an arcade flight model with wind, cargo with weight, contracts between island ports) is one game that could be made with what is being built, written down to be argued with. Its art direction, its core loop and its world are all open. That is why the work so far is general: a renderer, a sky, and the systems any game would need.

## What changes, and where to see it

- [Releases](https://github.com/Alextibtab/airship-delivery/releases) and the [changelog](https://github.com/Alextibtab/airship-delivery/blob/main/CHANGELOG.md): one line for each merged pull request.
- [Open pull requests](https://github.com/Alextibtab/airship-delivery/pulls): what is being worked on now.
