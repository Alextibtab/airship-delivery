# How it is drawn

The renderer is explained in notes kept beside the code, under [`docs/notes`](https://github.com/Alextibtab/airship-delivery/tree/main/docs/notes). Each is rewritten as the code changes, so it describes the game as it is. This page says which note answers which question.

## If you are new to this

1. [The renderer, stage by stage](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/renderer-stages.md). Twelve test scenes, each with one thing more than the last: a cleared window, a triangle, a camera, depth, a texture, a model, sunlight, and on to shadows.
2. [Vulkan](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/vulkan.md). What each Vulkan term means, added as it first appears in the code.
3. [Shaders](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/shaders.md). What a shader is and how the Slang ones here are built.

## One subject each

| Note | What it explains |
|---|---|
| [Materials](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/materials.md) | How a surface is lit: metal, roughness and bumps, by the sun and by its surroundings |
| [Lights](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/lights.md) | Lamps and glowing things beside the sun |
| [Tone mapping](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/tone-mapping.md) | Light kept as bright as it really is, and squeezed onto a screen at the last step |
| [Shadows](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/shadows.md) | The sun's shadows: found by following a ray to the sun where the GPU can, and read from shadow maps where it cannot |
| [Smooth edges](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/anti-aliasing.md) | Why edges are stepped, and the mixing of frames that smooths them |
| [Sky](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/sky.md) | Sunlight scattered by air, by Hillaire's 2020 method, with the time of day |
| [Night](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/night.md) | The moon and the stars |
| [Assets](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/assets.md) | Loading pictures and models, and making models with Blender scripts |
| [Test scenes](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/scenes.md) | What a scene is, and how one is added and checked |
| [The debug panel](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/ui.md) | Dear ImGui, and how the panel is put together |
| [Maths](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/maths.md) | The maths library and the conventions for directions and matrices |

## How the code is laid out

Everything is a named C++ module, `airship.<area>`, with one library for each. The simulation and the game never import the renderer, the window or the debug panel, so they can run with no screen at all. The reasons are in the plan's [architecture section](https://github.com/Alextibtab/airship-delivery/blob/main/docs/PLAN.md#3-architecture).
