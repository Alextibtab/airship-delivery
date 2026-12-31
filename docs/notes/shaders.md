# Shader notes

## What a shader is

A shader is a small program that runs on the GPU. Drawing anything needs at least two:

- The **vertex shader** runs once for each corner (vertex) of each triangle and says where on screen that corner is.
- The **fragment shader** runs once for each pixel a triangle covers and says what colour that pixel is.

Values the vertex shader returns alongside the position, such as a colour, are blended smoothly across the triangle before the fragment shader sees them. `shaders/mesh.slang` is a complete example, with comments, and is what the game draws its meshes with. `shaders/display.slang` is the other kind: a shader that fills the whole image, with no mesh at all.

## Slang and SPIR-V

We write shaders in [Slang](https://shader-slang.org/), a shading language close to HLSL (the language of Direct3D) with modules and generics added. It is the language the current Khronos Vulkan tutorial uses.

Vulkan drivers do not read shader source. They take **SPIR-V**, a compact binary format, which keeps a whole compiler out of every graphics driver and means a shader that compiles here behaves the same on every GPU. So shaders are compiled twice over: from Slang to SPIR-V when the game is built, and from SPIR-V to the GPU's own machine code by the driver when a pipeline is created.

## How the build compiles them

The Slang compiler, `slangc`, comes from vcpkg (`shader-slang` in `vcpkg.json`, marked as a host tool because it runs on the build machine and is not part of the game).

`cmake/CompileShaders.cmake` provides `airship_compile_shaders`, used in `shaders/CMakeLists.txt`:

```cmake
airship_compile_shaders(
  airship_shaders
  OUTPUT_DIRECTORY "${AIRSHIP_SHADER_DIRECTORY}"
  SOURCES display.slang mesh.slang
  TRACED_SOURCES mesh.slang
)
```

Each `name.slang` becomes `name.spv`. One file can hold several shaders ("entry points"); `mesh.spv` holds both `vertex_main` and `fragment_main`. Warnings are errors, as in the C++ build. A shader is recompiled when it changes, and also when a file it imports changes: the compiler writes the list of files it read, and Ninja reads that list back.

To add a shader, create `shaders/<name>.slang` and add it to the `SOURCES` list. A shader that asks rays where the GPU can goes under `TRACED_SOURCES` as well. It is then compiled a second time, to `<name>-traced.spv`, with `TRACED_SHADOWS` defined and the compiler told that rays may be asked (`-capability spvRayQueryKHR`): [shadows.md](shadows.md), "Following a ray to the sun", says why it is a second file. Then check it on its own, without building the game:

```sh
tools/check-shader.sh <name>.slang
```

That compiles the one file through the build, validates the result against Vulkan 1.4's rules with `spirv-val`, and lists its entry points and the SPIR-V *capabilities* it uses. A capability is a part of SPIR-V that a shader may rely on, and most need a GPU feature to be switched on; the list is how to spot a shader that asks for more than the device provides before a test does.

## Where the compiled shaders live

In a folder called `shaders` next to the game's executable: `build/<preset>/app/shaders/` in a build, and `shaders/` at the top of a packaged game. The game looks there, relative to its own location (`platform::executable_directory`), so it does not matter which folder it is started from.

## Loading them

`gfx::load_spirv(path)` reads a `.spv` file into 32-bit words. It rejects a file that is plainly something else: one whose size cannot be a SPIR-V file's, or that does not start with the SPIR-V marker. It does not check the rest, so it will not notice a shader file that was cut short or damaged. `gfx::create_shader_module(device, words)` hands the words to the driver, which is entitled to assume they are valid SPIR-V; the only files we give it are the ones the build compiled. The tests in `tests/gfx/shader.test.cpp` do exactly this with every compiled shader in the folder, with the validation layers on, so a shader that uses something the device has not switched on fails a test. That is how we found that Slang's output needs the "shader draw parameters" feature (see `vulkan.md`). The one exception is a `-traced` shader on a GPU that does not follow rays: the game never loads one there, so the test passes over it.

## Sharing between files, and more than one look

`shaders/mesh-inputs.slang` is not a shader. It holds what every shader that draws meshes is given (the corners, the values sent with each draw, the values for the whole frame), and `mesh.slang`, `effects.slang` and `shadow.slang` each read it in with `#include "mesh-inputs.slang"`, which is the same as having its text written there. It is not in the `SOURCES` list, since nothing is compiled from it alone; a change to it recompiles all three, by the list of files the compiler writes. `shaders/lighting.slang` is the same kind of file: how a surface is lit, read in by the shaders that light one, so that they cannot come to light things differently.

The values for the whole frame are in a file of their own, `shaders/frame-inputs.slang`, which `mesh-inputs.slang` reads in the same way. One shader that draws meshes is sent other values with each draw (`moved.slang`, which is sent where a thing is and where it was: see anti-aliasing.md), and a shader can declare only one set of those. It reads in `frame-inputs.slang` alone. What shape the clouds are is in a third such file, `shaders/cloud-shape.slang`, which `clouds.slang` reads.

`effects.slang` holds one vertex shader and two fragment shaders, `rings_main` and `plasma_main`: the moving colours of the first two test scenes ([renderer-stages.md](renderer-stages.md)). Which shaders run is part of what a pipeline is, so each is a pipeline of its own. A mesh says which it is drawn with by its `gfx::Look`, the renderer builds one pipeline for each, and a model binds a part's pipeline when it differs from the one already bound. The frame's values stay bound across the change, because every one of these pipelines was built against the same description of them.

Three things were learnt the hard way:

- **A vertex shader must use every value the pipeline offers it.** The validation layers warn about any it ignores. A pipeline offers the first four fields of `gfx::Vertex` always, so `effects.slang` does something modest with the two it had no need of: the mesh's picture shows through the effect, and a surface seen nearly edge-on is drawn a little darker. How many of the fields a pipeline offers is for its shader to say (`PipelineOptions::reads`). The fifth, the tangent, is read only by `mesh.slang`. `shadow.slang` draws depths alone and reads only the first, where the corner is, so it declares a small input of its own in place of the shared one.
- **Time comes from the frame's values** (`FrameConstants::time`, set from `gfx::View::time`): the seconds since the scene was shown. A shader has no clock of its own, and no memory of the last frame.
- **A picture is read where every pixel reads it.** `Sample` picks which of a picture's smaller copies to read by comparing the pixel's place on the picture with its neighbours', and the GPU shades pixels four at a time, two by two, so that there are neighbours to compare with. If the read sits inside an `if` that the four can disagree about, the comparison is with a neighbour that never made the read, and Vulkan does not say what comes of it. So a read goes outside any test of a value that differs from pixel to pixel (a blended tangent, say), and only its result is used inside. A test of a value that is the same for the whole draw, such as a push constant, is safe: all four take the same side. The tilt by a picture of bumps in `mesh.slang` has one test of each kind.
