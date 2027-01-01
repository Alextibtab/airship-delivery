# Shaders

A shader is a small program that runs on the GPU. The **vertex shader** runs once for each corner of each triangle and says where on screen it is; the **fragment shader** runs once for each pixel a triangle covers and says its colour. `shaders/mesh.slang` is a complete example with comments. `shaders/display.slang` is the other kind: one that fills the whole image, with no mesh.

## Slang and SPIR-V

Shaders are written in [Slang](https://shader-slang.org/), a language close to HLSL, which the Khronos Vulkan tutorial uses. Vulkan drivers take **SPIR-V**, a binary format, not source. So a shader is compiled twice: from Slang to SPIR-V by the build, and from SPIR-V to the GPU's machine code by the driver when a pipeline is created.

## The build

`slangc` comes from vcpkg. `airship_compile_shaders` (`cmake/CompileShaders.cmake`), used in `shaders/CMakeLists.txt`, turns each `name.slang` under `SOURCES` into `name.spv`, with warnings as errors. A shader is recompiled when a file it includes changes.

To add one, create `shaders/<name>.slang` and add it to `SOURCES`. A shader that follows rays where the GPU can goes under `TRACED_SOURCES` as well, and is compiled a second time to `<name>-traced.spv` with `TRACED_SHADOWS` defined ([shadows.md](shadows.md), "Following a ray to the sun", says why it is a second file). Then:

```sh
tools/check-shader.sh <name>.slang
```

That compiles the one file, validates it against Vulkan 1.4 with `spirv-val`, and lists the SPIR-V *capabilities* it uses. Most capabilities need a GPU feature switched on, so the list shows a shader that asks for more than the device provides.

The compiled shaders go in a folder called `shaders` next to the executable, and the game looks there whichever folder it is started from.

## Loading

`gfx::load_spirv` reads a `.spv` file and rejects one that is plainly something else; it does not notice a file cut short. `tests/gfx/shader.test.cpp` loads every compiled shader with the validation layers on, so one that uses a feature the device has not switched on fails a test. A `-traced` shader is passed over on a GPU that does not follow rays.

## Files that are shared

These are not shaders. Others read them in with `#include`, and they are not in `SOURCES`:

| File | Holds |
| --- | --- |
| `mesh-inputs.slang` | What every shader that draws meshes is given: the corners, the values sent with each draw, the frame's values. |
| `frame-inputs.slang` | The values for the whole frame. |
| `lighting.slang` | How a surface is lit, so that no two shaders light things differently. |
| `atmosphere.slang` | The air: what the sky's shaders share. |
| `cloud-shape.slang`, `cloud-depths.slang` | What shape the clouds are, and how their depths are kept. |

Which shaders run is part of what a pipeline is. A mesh says which it is drawn with by its `gfx::Look`, and the renderer builds one pipeline for each. `effects.slang` holds two looks of moving colours that no scene uses now.

## Learnt the hard way

- **A vertex shader must use every value the pipeline offers it**, or the validation layers warn. How many of `gfx::Vertex`'s fields a pipeline offers is for its shader to say (`PipelineOptions::reads`). `shadow.slang` reads only the position, so it declares a small input of its own.
- **Time comes from the frame's values** (`FrameConstants::time`). A shader has no clock and no memory of the last frame.
- **A picture is read where every pixel reads it.** `Sample` picks which of a picture's smaller copies to read by comparing the pixel's place on the picture with its neighbours', and the GPU shades pixels four at a time so that there are neighbours. If the read sits inside an `if` that the four can disagree about, Vulkan does not say what comes of it. So a read goes outside any test of a value that differs from pixel to pixel, and only its result is used inside. A test of a value that is the same for the whole draw is safe.
