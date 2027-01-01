# Vulkan notes

What the Vulkan terms in the code mean, and the choices made with them. The code's comments say what a piece of code does.

## Getting to a GPU (`src/gfx/device.cpp`)

Vulkan makes a program ask for everything, in this order. `gfx::Device` owns all five.

1. **Loader.** `libvulkan.so.1` or `vulkan-1.dll`. It finds the installed drivers and passes calls on. It is loaded at run time, so the game can start and say so on a machine with no Vulkan.
2. **Instance.** The program's connection to the loader: which Vulkan version (1.4), which layers and instance extensions.
3. **Physical device.** One GPU as the driver describes it. The most capable one that supports 1.4 and can show pictures in the window is picked.
4. **Logical device.** An opened physical device. A feature not asked for here cannot be used.
5. **Queue.** Work reaches the GPU by being submitted to a queue. Queues come in families that can each do some kinds of work. Everything goes to one queue, from a family that draws, runs compute shaders and can present; a GPU with no such family is turned down.

**The surface** (`VkSurfaceKHR`) is Vulkan's handle for a window. It has to exist before the GPU is chosen, because a GPU that can draw cannot necessarily show the result on a given window. `airship.platform` must not depend on Vulkan nor `airship.gfx` on SDL, so the instance and the surface cross between them as untyped pointers (`gfx::SurfaceSource`).

**Features switched on.** Dynamic rendering (drawing commands name their images directly, with no render pass objects) and synchronization2 are part of 1.3. Shader draw parameters and sampler anisotropy are required, and a GPU without them is rejected. Swapchain maintenance and ray queries are used where the GPU has them.

**Validation layers** sit between the program and the driver and check every call against the specification; drivers check almost nothing. Players will not have them, so `Validation::IfAvailable` uses them when present. Tests ask for `Validation::Required`, and a correct program produces no messages.

## The swapchain (`src/gfx/swapchain.cpp`)

A small set of images belonging to the windowing system. A frame *acquires* one that is not being shown, draws to it and *presents* it.

- It is built for one window size. Some systems report a stale one themselves; Wayland never does, so it is also rebuilt whenever the window says its size changed.
- The present mode is FIFO, which is vertical sync, the only mode every driver must support. `draw_frame` itself paces the game loop.
- Its images are sRGB when that is offered: the renderer works in linear light and the GPU encodes as it writes.

### Replacing the swapchain

The old one cannot be destroyed on the spot. A frame may still be drawing to it, which the frame's fence covers, and the display may still hold it, which nothing covers: an ordinary present has no fence.

It is tempting to reason that once a later frame's fence is signalled the earlier present must be done. The validation layers accept that, but the specification does not promise it (Khronos's [swapchain recreation sample](https://github.com/KhronosGroup/Vulkan-Samples/tree/main/samples/api/swapchain_recreation) says so). The first version of this code reasoned that way and was corrected in review.

With `VK_EXT_swapchain_maintenance1` each present takes a fence of its own (`Device::present_fences`). `Swapchain::recreate` sets the old swapchain aside with its outstanding fences and builds the new one at once; `Swapchain::collect` retires it when they are all signalled. Without the extension `recreate` waits for the GPU, which is the common practice.

## One frame (`src/gfx/renderer.cpp`)

Vulkan calls queue work and return at once. Three kinds of object keep things in order:

- A **command buffer** is a recorded list of commands, submitted whole.
- A **semaphore** orders two pieces of GPU work. The CPU never waits on one.
- A **fence** is how the CPU waits for the GPU.

`Renderer::draw_frame` takes the next frame slot and waits on its fence, acquires a swapchain image, records the frame's passes, submits them (waiting for the image, signalling the image's `drawn` semaphore and the slot's fence), and presents, which waits for `drawn`.

An **image layout** is how the GPU arranges an image's memory for one use. Drawing to it, reading it in a shader and showing it need different ones, and the change is asked for with a **barrier**. Barriers also put passes in order: Vulkan does not order two rounds of rendering by itself.

### Passes (`src/gfx/screen.cpp`, `shaders/display.slang`)

A **pass** is a round of rendering to some image. The scene is drawn to an image the renderer owns (linear light, 16-bit floats), and later passes each read one image and write another, ending with the window's ([tone-mapping.md](tone-mapping.md)).

- **A full-screen pass** (`gfx::ScreenPass`) has no vertex buffer and no depth test. It draws one triangle large enough to cover the image, made up in the vertex shader from the corners' numbers.
- **Its source** (`gfx::ScreenSource`) is the descriptor set that points the shader at the picture to read.
- **Blending** (`ScreenBlend::Veil`). A pass that lays something part see-through over the picture keeps the image instead of clearing it, and the GPU mixes each pixel by two factors set on the pipeline: the new colour as it is, the old one times the new alpha. `VeilOnVeil` is for an image that is itself a veil ([clouds.md](clouds.md)).
- **With the frame's values** (`ScreenPassOptions::frame_layout`): the pass takes the frame's set as set 0. `FrameConstants::from_screen` takes a pixel and a depth back to a place measured from the camera, which is how a full-screen pass finds its line of sight.
- The debug overlay is drawn in the pass to the window, which has no depth image; ImGui's pipeline has no notion of depth.

### Frames in flight

From the hand-over until the GPU has finished, a frame is *in flight*. Two may be (`gfx::frames_in_flight`), so the CPU records one while the GPU draws the last:

```
one in flight    CPU  record 1 |  (waits)  | record 2 |  (waits)  |
                 GPU           |  draw 1   |          |  draw 2   |

two in flight    CPU  record 1 | record 2 | record 3 | record 4 |
                 GPU           |  draw 1  |  draw 2  |  draw 3  |
```

Anything the CPU writes afresh each frame therefore exists twice, in two *frame slots* (`Renderer::FrameSlot`): the command buffer, the fence, the semaphore, and the buffer of the frame's values. Frame 3 uses frame 1's slot and waits on its fence first. A third frame in flight would add a frame of delay between a key and the picture.

### Destroying things later

A thing the CPU has finished with may still be drawn by a frame in flight. `waitIdle` is always correct and freezes the game. Instead `gfx::DeletionQueue` (`src/gfx/retire.cppm`, `Device::retired`) marks a retired object with the number of the last frame submitted and destroys it once the renderer says that frame has finished: retired in frame 5, destroyed at the start of frame 7.

- While the window is hidden no frame is submitted and the count stands still, so `Renderer::let_everything_finish` waits and empties the queue.
- Still waiting for the GPU on purpose: shutting down; the swapchain without present fences; and the overlay when the window's format changes, since ImGui destroys its own pipeline.

## Pipelines (`src/gfx/pipeline.cpp`)

A **pipeline** is the whole recipe for turning vertices into pixels: shaders, how triangles are formed and blended, the format of the image drawn to. Vulkan wants it up front as one object so that the driver compiles shaders when it is built and not mid-frame. Two draws that differ in any setting need two pipelines.

- **Dynamic state** is what is left out and given while drawing: here the viewport and the scissor, which change with the window.
- **Push constants** are a small block of bytes (128 guaranteed) recorded beside a draw: `gfx::DrawConstants`, the model matrix and the material's plain numbers. `shaders/mesh.slang` declares the same struct.
- The pass to the window follows the swapchain's format, so it is rebuilt if that changes.

## Meshes and models (`src/gfx/mesh.cpp`, `src/gfx/model.cpp`)

A mesh is a **vertex buffer** (each corner once, as a `gfx::Vertex`) and an **index buffer** (three numbers a triangle).

Three places have to agree on what a vertex looks like, and nothing checks them but the picture: `struct Vertex` in `mesh.cppm`, `vertex_attributes()` in `mesh.cpp`, and `VertexInput` in `shaders/mesh.slang`.

A `gfx::Model` is meshes, their textures, and a list of parts saying which mesh goes where.

- **The colour is a push constant, not part of the material.** Parts in five flat colours then share one material (a white pixel) and need no textures.
- **`gfx` does not read model files.** `gfx::ModelSource` is plain vectors, filled in from what `assets::load_model` returns, so neither module needs the other.
- **Both sides of a triangle are lit**: for the back the shader turns the normal round (`SV_IsFrontFace`). Anticlockwise on screen is the front.
- **Normals are turned by the model matrix's three by three part**, which is right while a model is scaled the same every way. A mirrored model is allowed for.

## Depth

The **depth buffer** holds how far away the nearest thing drawn at each pixel is, and the **depth test** throws away what is further. Depth is reversed ([maths.md](maths.md)): the image is cleared to 0, the test passes when the new depth is greater, and it holds 32-bit floats.

## Textures (`src/gfx/texture.cpp`)

- **The CPU cannot write to an image.** The pixels go to a *staging* buffer and the GPU copies from it (`run_commands` in `src/gfx/commands.cpp`, which submits and waits: fine while loading, never while drawing).
- **Mipmaps** are smaller copies, each half the last, so a far surface does not shimmer. They are made on the GPU by *blits* when the texture is created.
- **sRGB.** A texture of colour is `R8G8B8A8Srgb`: the GPU converts to real brightness on each read and averages mipmaps on real brightness. Data that is not colour is `R8G8B8A8Unorm`.

### Cube maps

A `CubeTexture` is read with a direction. To Vulkan it is an image with six **array layers**, created `CubeCompatible`, with a view of type `Cube`.

- **Its mip levels are given, not made**: each holds a differently blurred picture ([materials.md](materials.md)).
- **Its pixels are half-floats**, since light can be far brighter than white. Neither compiler offers the type, so `half_float` and `from_half_float` convert by hand.

### Giving a shader a texture (`src/gfx/material.cpp`)

Objects reach shaders through **descriptors**:

| Piece | What it is | Ours |
| --- | --- | --- |
| Descriptor | A reference to one GPU object | A texture with its sampler |
| Descriptor set | A group bound with one command | `Material`: the pictures of one surface |
| Set layout | What is at each numbered binding, and which stage reads it | `create_material_layout` |
| Pool | Where sets are allocated from | One small pool in each `Material` |

A material holds three pictures (`gfx::MaterialPictures`): colour, metal and roughness, and bumps. One that lacks a picture is given a white pixel. A **sampler** is the rules for reading: ours blends between pixels and mip levels, repeats, and filters anisotropically so that ground seen at a shallow angle stays sharp.

### Values for the whole frame (`src/gfx/frame.cpp`)

What is the same for everything in a frame goes in a **uniform buffer** (`gfx::FrameConstants`, owned by `gfx::FrameUniforms`), one for each frame slot.

**Set 0 is the frame's, set 1 the material's.** Binding a set leaves lower-numbered ones in place, so what changes least takes the lowest number.

| Binding of set 0 | Holds |
| --- | --- |
| 0 | `FrameConstants` |
| 1 | The surroundings, a cube map (`gfx::SkyLight`) |
| 2 | The sun's maps, one image with an array layer each, read through a sampler that **compares** (`Sampler2DArrayShadow`) |
| 3 | The air in front of the scene, a 3D picture ([sky.md](sky.md)) |
| 4 | The clouds' shade, two pictures at one binding (`descriptorCount = 2`, `Sampler2D cloud_shade[2]`). The pool is sized by pictures, not bindings |
| 5 | The scene's solids, only on a GPU that follows rays |

A shader's declaration of something it does not use is dropped when it is compiled, and a set may offer more than a shader takes.

## Compute passes (`src/gfx/compute.cpp`)

A compute shader draws nothing: it is run a number of times, each run told which it is, and reads and writes what its set points at. `gfx::ComputePass` is the pipeline for one.

- **Groups.** The shader says how many runs make a group (`[numthreads(8, 8, 1)]`) and `dispatch` asks for a number of groups each way.
- **A picture it writes to is a storage image**, declared with its format and written by a pixel's number. While written it is in the layout "general".
- **Not while drawing**: it is recorded between one `endRendering` and the next `beginRendering`.
- **3D pictures** (`ImageOptions::depth`): unlike a stack of layers, a read between two slices blends them.

## Following rays

A **ray query** asks what a line meets first: a shader gives a start, a direction and a distance. [shadows.md](shadows.md) says what it is used for.

The scene is first sorted into boxes inside boxes, an **acceleration structure**, built on the GPU (`src/gfx/solid.cpp`):

- **Bottom level**, a `Solid`: one mesh's triangles, built once in the mesh's own space.
- **Top level**, a `SolidScene`: a list of solids each with the matrix that places it. It is short, so it is built again every frame, which is how a moving thing is where it is now.

Building is not allowed inside a pass, so the renderer does it first thing in the frame's commands (`Renderer::record`), one scene of solids for each frame in flight.

Cards have had the hardware since about 2018. It is switched on when all of it is there (`Device::traces_rays`: `VK_KHR_ray_query`, `VK_KHR_acceleration_structure`, `bufferDeviceAddress`), and whatever uses it must have another way. Mesa's software GPU, which CI tests on, has it. `DeviceOptions::trace_rays` set to false leaves it off.

## GPU memory (`src/gfx/memory.cpp`)

Vulkan separates a thing from its memory. Drivers limit the number of allocations (about 4000) and each is slow, so programs take a few large blocks and cut them up. **Vulkan Memory Allocator** does that; `memory.cpp` is the only file that includes it.

- A `gfx::Buffer` lives in memory the CPU can write to and is kept mapped, so writing one is a plain copy. On a separate graphics card that memory is usually system RAM, read across the bus at each draw. Nothing here is big enough for that to be measured; the cure would be a staging copy into the card's own memory.
- A buffer only the GPU fills asks for the card's memory (`BufferMemory::GpuOnly`): the acceleration structures.
- `gfx::memory_usage(device)` reports bytes used and bytes taken from the driver.

## Timing the GPU

A **query pool** of timestamps is a table the GPU writes its clock into (`writeTimestamp2`) and the CPU reads back. `gfx::PassTimer` writes one before a frame's first pass and one after each.

- The clock counts in ticks of `timestampPeriod` nanoseconds. A GPU that cannot time (`timestampValidBits` of zero) writes nothing.
- A row must be reset before it is written.
- The times are read when the frame's slot comes round again, after its fence, so nothing waits for them and what is shown is a couple of frames old.

## Vulkan-Hpp and `vk::raii`

The official C++ wrapper, used as a module: `import vulkan;`.

- **`vk::raii` types** destroy their object in their destructor. Vulkan objects must be destroyed in reverse order of creation, which is what C++ does with members, so the member order in `Device` matters.
- **Designated initialisers** (`vk::ApplicationInfo{.apiVersion = ...}`) need `VULKAN_HPP_NO_STRUCT_CONSTRUCTORS`.
- **Errors are exceptions** (`vk::SystemError`). `airship.gfx` catches them at its boundary and rethrows `gfx::Error`.
- **`vk::StructureChain<A, B>`** links structs through `pNext`.
