# How it is drawn

The notes under [`docs/notes`](https://github.com/Alextibtab/airship-delivery/tree/main/docs/notes) say how each part works and why it was done that way. Start with Vulkan and Shaders if the terms are new.

| Note | |
|---|---|
| [Vulkan](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/vulkan.md) | What each Vulkan term in the code means; a frame from start to finish |
| [Shaders](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/shaders.md) | How the Slang shaders are built and matched to the C++ |
| [Maths](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/maths.md) | Axes, matrices, reversed depth, and working far from the world's middle |
| [Materials](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/materials.md) | Metal, roughness and bumps, lit by the sun and the surroundings |
| [Lights](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/lights.md) | Lamps and glowing things |
| [Tone mapping](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/tone-mapping.md) | Bringing real brightness to a screen |
| [Shadows](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/shadows.md) | By following rays where the GPU can, from shadow maps where not |
| [Smooth edges](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/anti-aliasing.md) | Mixing frames, and what it costs things that move |
| [Sky](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/sky.md), [Night](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/night.md) | Sunlight scattered by air; the moon and stars |
| [Clouds](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/clouds.md) | Volumes walked through, and their shadows |
| [Sea](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/sea.md), [Waves](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/waves.md), [Floating](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/floating.md) | The water's surface, its waves, and what rides on them |
| [Terrain](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/terrain.md) | Islands from noise |
| [Performance](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/performance.md) | What is left out to save time, and what to do next |
| [Assets](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/assets.md) | Loading pictures and models; making models with Blender scripts |
| [Test scenes](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/scenes.md) | The three scenes, and adding one |
| [The debug panel](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/ui.md), [View notes](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/view-notes.md) | The panel; saving a view or a recording to reproduce a fault |

Everything is a named C++ module, `airship.<area>`, one library each. The simulation and terrain never import the renderer, the window or the panel, so they run with no screen ([architecture](https://github.com/Alextibtab/airship-delivery/blob/main/docs/PLAN.md#3-architecture)).
