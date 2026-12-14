# Test scenes

A test scene is a small world made to try one thing the engine can do. The game starts in one of them, chosen by name:

```sh
./build/dev/app/airship-delivery --scene airship
```

With no `--scene` it starts in the first. A name that is not in the list is refused, and the message lists the names.

| Name | What it is for |
| --- | --- |
| `squares-and-airship` | Colour, a texture, depth, a model and sunlight in one picture. The first scene, and the one `tools/render-smoke.sh` checks. |
| `airship` | The placeholder airship alone, close enough to look round. |
| `detailed-airship` | The detailed airship alone: many parts, twelve materials, no pictures. |

These are not levels of the game, which has none yet. They are where a feature is tried and where it is later seen still to work.

## What a scene is

The scenes live in the module `airship.demo` (`src/demo/`). One scene is a function that returns a `demo::Setup`:

- **`content`**: what is drawn, as a `gfx::SceneSource`. That is a list of models, each with a matrix that says where it stands in the world.
- **`sky`**: the colour of the background.
- **`sun`**: where the light comes from and its colours, as the scene starts. The debug panel can change it afterwards.
- **`camera_position`** and **`camera_target`**: where the scene is first seen from, and the point looked at.

`demo::scenes()` is the list: each entry has the name typed on the command line, a title for a menu, a sentence on what the scene is for, and the function that builds it.

The module only describes. It fills in the plain data that `airship.gfx` is handed and never touches the GPU, which is why its tests need no graphics card. The game turns the description into a `gfx::Scene` (models on the GPU) and hands that to `gfx::Renderer::draw_frame` each frame:

```cpp
const demo::Resources resources = demo::load_resources(home / "assets");
const demo::Setup setup = options.scene->build(resources);
scene.emplace(*device, setup.content, renderer->surroundings());
```

`demo::Resources` is every file the scenes use, read into memory once. A `Setup` points at the pixels in it and does not copy them, so the resources have to stay where they are until the `gfx::Scene` has been made.

## Adding a scene

1. In `src/demo/demo.cpp`, write a function that takes `const Resources &` and returns a `Setup`. `airship_alone` is the shortest example.
2. Add an `Entry` for it to `entries` in the same file. The name is lower-case words joined by hyphens.
3. If it needs a file that no scene uses yet, add the file to `Resources` and to `load_resources`.
4. Add a row to the table above.

`tests/demo/demo.test.cpp` builds every scene in the list from the game's real files, so a new one is checked without a new test. Add one if the scene promises something particular.
