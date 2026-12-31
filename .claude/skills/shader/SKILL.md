---
name: shader
description: "Add or change a Slang shader and check it: compile it the way the build does, read the compiler's diagnostics, validate the SPIR-V for Vulkan, and see which GPU features it needs. Use when writing or editing a file under shaders/, or when a shader fails to compile or a test rejects one."
---

# Working on a shader

Read `docs/notes/shaders.md` first if the build step is unfamiliar. `shaders/mesh.slang` is the model for layout and comments.

## 1. Write it

- One file per pipeline, `shaders/<name>.slang`, holding every stage that pipeline uses.
- Mark each entry point with its stage and name it `<stage>_main`: `[shader("vertex")] ... vertex_main(...)`, `[shader("fragment")] ... fragment_main(...)`. `gfx::PipelineOptions` defaults to those two names.
- The owner reads these files. Comment anything that is appearing for the first time, such as a semantic (`SV_Position`), a binding, or a coordinate convention, in plain words.
- Warnings are errors. Fix the cause; do not add flags to silence one.

A shader and the program have to agree on everything that passes between them, and nothing checks that until the pipeline is built. When one side changes, change the other in the same commit:

| In the shader | In the program |
| --- | --- |
| The vertex inputs and their `[[vk::location(n)]]` numbers (`shaders/mesh-inputs.slang`, shared by `mesh.slang` and `effects.slang`; `shadow.slang` declares the first alone, and `sea.slang` none: `Corners::None`) | `gfx::Vertex` and `vertex_attributes` in `src/gfx/mesh.cppm`, and how many a pipeline offers: `PipelineOptions::reads` in `src/gfx/pipeline.cppm` |
| The `[[vk::push_constant]]` struct (`shaders/mesh-inputs.slang`) | `gfx::DrawConstants` in `src/gfx/pipeline.cppm`: same fields, same order |
| The `[[vk::push_constant]]` struct of `shaders/moved.slang`, and its `not_in_view` | `gfx::MovedConstants` and `gfx::not_in_view` in `src/gfx/pipeline.cppm` |
| `[[vk::binding(b, 0)]]`, the frame's set (`shaders/frame-inputs.slang`): the constants, the surroundings, the sun's map, the air in front of the scene, the clouds' shade and, only in a shader compiled with `TRACED_SHADOWS`, the scene's solids | `gfx::FrameConstants` and `create_frame_layout` in `src/gfx/frame.cppm` and `frame.cpp`, and `frame_set` in `src/gfx/pipeline.cppm` |
| A fragment shader's name in `shaders/effects.slang` | A `gfx::Look` in `src/gfx/pipeline.cppm`, and its pipeline in `scene_pipelines` in `src/gfx/renderer.cpp` |
| `[[vk::binding(b, 1)]]`, the material's set | `gfx::create_material_layout`, and `material_set` in `src/gfx/pipeline.cppm` |
| In a full-screen pass (`shaders/display.slang`): `[[vk::binding(0, 0)]]`, the picture it reads. In one that includes `frame-inputs.slang`, the frame's set is set 0 and its pictures are `[[vk::binding(b, 1)]]` | `gfx::create_screen_source_layout` in `src/gfx/screen.cpp`, and `ScreenPassOptions::frame_layout` in `src/gfx/screen.cppm` |
| What `shaders/sea.slang` reads of `DrawConstants` (the matrix's lift, the colour, the roughness, the ripples, and in `emissive` the ripples' drift, whether the waves move the surface and how many rows the picture has), how many corners it makes, and its `SPOKES` and `RINGS` | `SeaSurface::constants_for` and `SeaSurface::draw` in `src/gfx/sea.cpp`, and `SeaSurface::corners`, `spokes` and `rings` in `src/gfx/sea.cppm` |
| `CloudConstants` in `shaders/cloud-shape.slang`, and the `[[vk::binding(b, 1)]]` of the clouds' shape: the noise and the map of clouds, then in `shaders/clouds.slang` the depths | `gfx::CloudConstants` in `src/gfx/clouds.cppm`, and in `src/gfx/clouds.cpp` the layouts `Clouds` makes and the pictures `CloudSource` and `CloudShade` put in them, in the same order |
| `LOWEST_SUN` in `shaders/frame-inputs.slang` | `gfx::lowest_sun_for_shade` in `src/gfx/frame.cppm` |
| `DisplayConstants` and the `TONE_MAP` numbers in `shaders/display.slang` | `gfx::DisplayConstants` and `gfx::ToneMap` in `src/gfx/renderer.cppm` |

The pipeline tests (`tests/gfx/pipeline.test.cpp`, and `tests/gfx/screen.test.cpp` for a full-screen pass) build the pipeline with the validation layers on, which is what reports a mismatch.

## 2. Add it to the build

Add the file to `SOURCES` in `shaders/CMakeLists.txt`. Nothing else is needed: `<name>.spv` is written to the `shaders` folder next to the executable, installed into packages, and picked up by the test in step 4.

A shader that asks how much of the sun reaches a place (`sun_reaching` in `shaders/lighting.slang`) is listed under `TRACED_SOURCES` as well. That compiles it a second time, to `<name>-traced.spv`, with `TRACED_SHADOWS` defined, for GPUs that follow rays (`docs/notes/shadows.md`, "Following a ray to the sun"). Check both: `tools/check-shader.sh <name>.slang <name>-traced.slang`. The second is expected to list the capability `RayQueryKHR` and the extension `SPV_KHR_ray_query`, which `src/gfx/device.cpp` switches on where the GPU has them.

## 3. Compile and validate it

```sh
tools/check-shader.sh <name>.slang            # several names are allowed
```

This asks the build for that one file, so the flags are the build's own (`cmake/CompileShaders.cmake`), then runs `spirv-val` with Vulkan 1.4's rules and prints what the file contains:

```
mesh: ok (build/dev/app/shaders/mesh.spv, 3928 bytes)
  entry points:
    vertex_main (Vertex)
    fragment_main (Fragment)
  capabilities: Shader
  extensions: none
```

Read the last two lines every time. A **capability** is a part of SPIR-V the shader uses, and most of them only work if the matching Vulkan feature was switched on when the device was created. `Shader` is always there. `DrawParameters`, which a shader that reads the vertex's number (`SV_VertexID`) brings in, is switched on in `src/gfx/device.cpp`. Anything else, or any extension, is a decision:

- usually the shader is doing something it does not need to (a `double`, for instance, brings in `Float64`), and the fix is in the shader;
- if the feature is really wanted, it has to be checked for in `reason_unsuitable` and enabled in the `Device` constructor, as `shaderDrawParameters` is, and explained in `docs/notes/vulkan.md`. That shrinks the set of GPUs the game runs on, so say so in the pull request.

Common failures:

- *"not in the build"*: step 2 was skipped.
- *A Slang error with a line number*: the message is the compiler's; the script strips only Ninja's noise around it.
- *"compiled, but is not valid SPIR-V for Vulkan 1.4"*: rare, and usually means a Slang feature that has no Vulkan equivalent. `spirv-val`'s message names the rule.

## 4. Let the driver have it

```sh
cmake --workflow --preset dev
```

The test "The GPU driver accepts every compiled shader" (`tests/gfx/shader.test.cpp`) hands each `.spv` file to the real driver with the validation layers on. A capability the device has not enabled fails here, with the file's name and the missing feature in the message. It reads the whole folder, so after deleting or renaming a shader, delete the old `.spv` from `build/<preset>/app/shaders/` too.

## 5. See it

A shader is only proven by a picture. Follow the `run` skill: `tools/screenshot.sh <file.png>` builds the working tree in the CI image and runs `tools/render-smoke.sh` there, where no window appears on anyone's desktop. That script saves a screenshot and compares chosen pixels with the colours they should be; CI runs it in both Linux jobs. If the shader changes what it measures, update the expected values at the top of that script and say in the pull request how they were derived: worked out from the scene and the formula, not copied from what the renderer drew. `tools/smoke-colours.py assets/models/airship.glb` does that working out and prints the two lists; when the lighting formula changes, change it there as well, written from the formula's source and not from the shader. It reads the airship from its file and nothing else: the camera, the sun, the airship's placement, the squares' and the texture's colours and the points looked at are written out again in the script, so bring those in line with `src/demo/demo.cpp` and `tools/render-smoke.sh` before running it (its opening comment lists them). It handles plain-coloured materials only, and stops if the airship has one with a picture.
