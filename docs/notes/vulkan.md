# Vulkan notes

Short explanations of the Vulkan ideas the code uses, added as each one first appears. The code comments say what a piece of code does; this file says what the Vulkan terms mean.

## Getting to a GPU (`src/gfx/device.cpp`)

Vulkan makes a program ask for everything explicitly, in this order:

1. **Loader.** `libvulkan.so.1` on Linux, `vulkan-1.dll` on Windows. It is not a driver; it finds the drivers installed on the machine and passes calls on to them. We load it at run time instead of linking to it, so the game can start and show a clear message on a machine with no Vulkan at all. `vk::raii::Context` does the loading.
2. **Instance.** The program's connection to the loader. Creating it is where we say which Vulkan version we are written for (1.4) and which *layers* and *instance extensions* we want.
3. **Physical device.** One GPU, as the driver describes it: its name, kind, supported Vulkan version and features. Nothing is opened yet. A laptop often has two (integrated and discrete), and Mesa's software renderer shows up as one too. We pick the most capable one that supports Vulkan 1.4.
4. **Logical device.** An opened physical device. Almost every later Vulkan call goes through it. Creating it is where features are switched on; a feature that is not requested here cannot be used.
5. **Queue.** Work reaches the GPU by being submitted to a queue. Queues come in *families* with different abilities (graphics, compute, transfer). We take one queue from the first family that can do graphics.

`airship::gfx::Device` owns all five.

## Drawing to a window: the surface

Vulkan on its own knows nothing about windows. A **surface** (`VkSurfaceKHR`) is Vulkan's handle for one window, and it is created by a function specific to the windowing system: one for Windows, one for X11, one for Wayland. SDL hides that difference. It tells us which instance extensions the current system needs and creates the surface for us (`Window::vulkan_instance_extensions` and `Window::create_vulkan_surface` in `airship.platform`).

The surface has to exist before the GPU is chosen, because a GPU that can draw cannot necessarily show the result on a given window; on a laptop with two GPUs, only one may be wired to the display. So `Device` creates the instance, then the surface, and only then picks a GPU, checking that it can present to that surface.

`airship.platform` must not depend on Vulkan and `airship.gfx` must not depend on SDL, so the two handles that cross between them (the instance going in, the surface coming out) are passed as untyped pointers and converted back on the other side. `gfx::SurfaceSource` is that hand-over.

## Showing a frame: the swapchain (`src/gfx/swapchain.cpp`)

A **swapchain** is a small set of images, usually three, that belong to the windowing system. At any moment the display is showing one of them. To draw a frame the program *acquires* an image that is not being shown, draws to it, and *presents* it, which queues it to be shown at the next display refresh. That is where the name comes from: the images are swapped.

A swapchain is built for one window size. When the window is resized it has to be thrown away and rebuilt. Some systems report this themselves (acquire or present fails with "out of date"); Wayland never does, so we also rebuild whenever the window tells us its size changed.

We use the FIFO present mode, which is vertical sync: one frame per display refresh, in order. It is the only mode every driver must support, and it means `draw_frame` itself paces the game loop.

## One frame, step by step (`src/gfx/renderer.cpp`)

The GPU runs asynchronously: Vulkan calls queue work and return at once. Three kinds of object keep things in order.

- A **command buffer** is a recorded list of commands. Nothing happens while recording; the whole list is *submitted* to a queue afterwards.
- A **semaphore** orders two pieces of GPU work: "do not start B until A has finished". The CPU never waits on one.
- A **fence** is how the CPU waits for the GPU: "block here until that submission is done". It says the work is finished, not that the CPU may read what the GPU wrote; that takes a barrier as well, which `run_commands` in `src/gfx/commands.cpp` adds.

`Renderer::draw_frame` does this:

1. Take the next frame slot (see "Frames in flight" below) and wait on its fence, because its command buffer is about to be reused.
2. Acquire a swapchain image. The image may not be ready yet; the slot's semaphore (`image_available`) is signalled when it is.
3. Record the commands, in two passes (see "Passes" below). First the scene, to an image of the renderer's own: change that image's layout so it can be drawn to, begin rendering with the "clear" load operation (this is the clear; there is no separate clear command), bind the pipeline and draw the meshes, end rendering. Then the window's image: change the layouts, begin rendering, copy the scene's picture across, let the debug overlay add its own drawing, end rendering, and change the layout again so the image can be shown.
4. Submit the command buffer. It waits for `image_available`, and when it finishes it signals the image's own `drawn` semaphore and the slot's fence.
5. Present the image. Presentation waits for `drawn`, so a half-drawn image is never shown.

An **image layout** is how the GPU arranges an image's memory for one kind of use; drawing to it and showing it need different layouts, and the change between them is requested with a *barrier*.

### Passes (`src/gfx/screen.cpp`, `shaders/display.slang`)

The scene is not drawn straight to the window's image. It is drawn to a colour image the renderer owns, and a second step copies that picture to the window's image. Each such step, a round of rendering to some image, is called a **pass**.

The point is what this makes room for. The window's image is the display's: 8 bits a colour, nothing brighter than 1, and whatever format the system chose. The scene's image holds light in its real range, and the second pass is where that is brought to what a screen can show: exposure and tone mapping, which `docs/notes/tone-mapping.md` explains. Smoothing edges and every later effect will be passes too, each reading one image and writing another.

The pieces:

- **The scene's image** (`Renderer::SceneTarget`). A `gfx::Image` made to be drawn to *and* read by a shader (its two "usages"), the size of the window's images. It is replaced when the size changes, together with the depth image, and the old ones are retired (see "Destroying things later").
- **A full-screen pass** (`gfx::ScreenPass`). A pipeline with no vertex buffer and no depth test, whose shader may be sent a few settings as push constants. It draws one triangle large enough to cover the whole image, which the vertex shader makes up from nothing but the corners' numbers, 0, 1 and 2. `shaders/display.slang` shows how, and why one triangle and not two.
- **Its source** (`gfx::ScreenSource`). The descriptor set that points the shader at the picture to read, exactly as a material points it at a texture.
- **Laid over what is there** (`ScreenBlend::Veil`). A pass ordinarily writes over the image. One that draws something part see-through in front of the picture, as the clouds' will, is **blended** with it instead: the GPU works out each pixel from the colour the shader gives and the colour already there, by two "factors" set on the pipeline. Here the new colour is taken as it is and the old one is multiplied by the new colour's alpha, so the shader says how much light the thing sends and how much of what is behind gets through. Such a pass begins its round of rendering by keeping the image (the load operation "load"), not clearing it. `ScreenBlend::VeilOnVeil` is the same for an image that is itself such a veil and not a picture (the clouds drawn apart, [clouds.md](clouds.md)): the image's alpha, which says how much gets through the veil so far, is multiplied by the new alpha as well.
- **With the frame's values** (`ScreenPassOptions::frame_layout`). A pass that needs to know where the camera is, or where the sun is, takes the same set of values the shaders that draw meshes read ("Values for the whole frame", below) as its set 0, and its pictures move to set 1. One of those values is the camera's matrix turned round (`FrameConstants::from_screen`), which takes a pixel and a depth back to a place, measured from the camera and not from the world's middle; at a depth of 0 it gives the direction the pixel looks along. That is how a full-screen pass finds its line of sight ([maths.md](maths.md), "Far from the middle of the world", says why it is measured from the camera).
- **Layouts.** An image cannot be drawn to and read by a shader in the same layout. So each frame the scene's image goes to the layout for drawing, is drawn to, goes to the layout for reading, and is read. Those barriers also put the two passes in order: Vulkan does not order two rounds of rendering by itself, even when one is recorded straight after the other.

The scene's pipeline now always draws to that image, whose format never changes, so it is built once. It is the pass to the window that has to follow the swapchain's format.

The debug overlay is drawn in the second pass, after the copy: it wants the window's image and no depth image, which is what that pass has.

**Colour.** The swapchain images use an sRGB format when one is offered. The scene's image is not encoded at all: it holds the linear values themselves, as 16-bit floats. The renderer works with linear colour values, which is what lighting maths needs, and the GPU converts to the sRGB encoding that displays expect as it writes each pixel. `Colour::from_srgb` goes the other way for colours that were picked on screen.

### Frames in flight

Recording a frame and drawing it are two jobs done at different times. The CPU records the commands and hands them over; the GPU carries them out a little later. From the hand-over until the GPU has finished, the frame is *in flight*.

The first version of the renderer allowed one frame in flight: it waited for each frame to be drawn before recording the next. That is the simplest thing that works, and it wastes time on both sides, because the CPU waits while the GPU draws and the GPU waits while the CPU records.

Now there may be two (`gfx::frames_in_flight`). While the GPU draws frame 1, the CPU records frame 2:

```
one in flight    CPU  record 1 |  (waits)  | record 2 |  (waits)  |
                 GPU           |  draw 1   |          |  draw 2   |

two in flight    CPU  record 1 | record 2 | record 3 | record 4 |
                 GPU           |  draw 1  |  draw 2  |  draw 3  |
```

The catch is anything the CPU writes afresh every frame. If frame 2 overwrote the camera's matrix while the GPU was still drawing frame 1 with it, frame 1 would be drawn half with one camera and half with another. So each such thing exists twice, in two *frame slots* (`Renderer::FrameSlot`) that the frames take turns with:

- the command buffer the frame is recorded into,
- the fence that says the frame has been drawn,
- the semaphore that says the window's image is ready,
- the buffer of values shared by every draw of the frame: the camera's matrix and the sun.

Frame 3 uses the slot frame 1 used, so before touching it `draw_frame` waits on that slot's fence, which is to say for frame 1. It does not wait for frame 2, which is the one still in flight. Dear ImGui keeps its own vertex buffers in turns the same way (`buffer_sets` in `src/ui/ui.cpp`).

Things that are not rewritten every frame are shared by both slots and need nothing special while they exist: the pipelines, the scene's meshes and textures, the images the scene is drawn to. The danger with those is destroying one while a frame in flight still draws with it, which the next section is about.

Two is the usual number. A third frame in flight would hide a slow frame a little better, and would add a frame of delay between a key press and the picture that shows it.

### Destroying things later

When the game has finished with a scene, the CPU is done with its meshes and textures, and the GPU may not be: a frame that draws them can still be in flight. Destroying them at that moment is an error.

The blunt cure is `waitIdle`: stop, wait until the GPU has nothing left to do, then destroy. It is always correct, and it freezes the game for as long as the GPU needs.

The other cure is to put the object aside and destroy it a little later. `gfx::DeletionQueue` (`src/gfx/retire.cppm`) is where it is put, and the device has one (`Device::retired`). The queue knows nothing about the GPU. It counts:

- an object that is *retired* is marked with the number of the last frame submitted, which is the last frame that could be drawing it;
- the renderer tells the queue when it submits a frame;
- at the top of `draw_frame`, after the wait on the slot's fence, the renderer knows that every frame but the last one submitted has finished, and tells the queue so. The queue then destroys everything whose last frame is among the finished ones.

So an object retired during frame 5 is destroyed at the start of frame 7, without anything having waited for it.

While nothing can be drawn, because the window is minimised or hidden and has no image to give, no frame is submitted and that count would stand still. `draw_frame` then waits for the last frames in flight and tells the queue that none is left (`Renderer::let_everything_finish`), so that a game that keeps replacing its scene behind a hidden window does not pile up dead ones.

What uses it:

- a `gfx::Scene` retires its models when it is destroyed;
- the renderer retires what the scene is drawn to when the window's size changes, and the pass to the window when the window's format does, as it builds new ones;
- the renderer retires the light from the surroundings when a frame's surroundings differ from the last one's;
- the swapchain retires what it replaces, once the display has finished with it too (see "Replacing the swapchain" below).

What still waits for the GPU, on purpose:

- shutting down (the `Renderer`, `Overlay` and `Device` destructors), where waiting is the right thing to do;
- the swapchain, on a driver without present fences (below);
- the debug overlay, when the window's pixel format changes and Dear ImGui has to build its pipeline again. ImGui destroys the old one itself, so it cannot be retired, and a format change is rare: moving the window to a display of another kind.

A queue like this is also where a limit on how much is freed in one frame would go, if freeing ever became slow enough to see. Nothing here is.

### Replacing the swapchain (`src/gfx/swapchain.cpp`)

Every change of window size replaces the swapchain, and the old one cannot be destroyed on the spot. Two things may still be using it:

- **A frame the GPU is still drawing.** The frame's fence says when that is over, and the queue above counts on it.
- **The display.** Presenting hands the frame over, and the driver then waits on the image's `drawn` semaphore and shows the image in its own time. An ordinary present has no fence, so nothing says when that is over.

It is tempting to reason that a present goes through the same queue as the drawing, so that once a *later* frame's fence is signalled the earlier present must be done. The validation layers even accept that. But the specification does not promise it, and the Khronos group's own [swapchain recreation sample](https://github.com/KhronosGroup/Vulkan-Samples/tree/main/samples/api/swapchain_recreation) says so. The first version of this code reasoned that way and was corrected in review.

The real answer is an extension, `VK_EXT_swapchain_maintenance1`, which lets each present take a fence of its own: a **present fence**, signalled when the work that the present put on the queue is done, the wait on the semaphore included. (That is not the moment the picture leaves the screen, which the program has no need to know.) The specification's rule is then simple: a present's semaphore may be destroyed once its fence is signalled, and a swapchain once the fences of every present made through it are.

So, where the driver has the extension (`Device::present_fences`):

1. `Swapchain::present` gives every frame a fence and keeps a list of the ones still out.
2. `Swapchain::recreate` sets the old swapchain aside, with its image views, its semaphores and its outstanding fences, and builds the new one straight away. Nothing waits.
3. `Swapchain::collect`, on each present and each rebuild, looks at the fences without waiting. A swapchain set aside whose fences are all signalled is retired to the queue above, which covers the drawing.

One wrinkle: a window can have only one swapchain that Vulkan counts as current, and an old one stops being current only when a new one is made from it (`oldSwapchain`). While the window has no area no new one can be made, so the old one stays set aside, not yet "superseded", until the window has an area again.

Where the driver does not have the extension, `recreate` waits for the GPU to finish and destroys the old swapchain then, as it always did. That is the common practice, it covers the drawing for certain and the display in practice, and there is nothing better to be had without the extension short of a much more involved scheme (the sample above describes it). The game's first line of output says which of the two is in use: `present fences on` or `off`.

## Pipelines (`src/gfx/pipeline.cpp`)

A draw command on its own says almost nothing: "draw six indices". Everything else comes from the **pipeline** that is bound when it runs. A pipeline is the complete recipe for turning vertices into pixels: which vertex and fragment shader to run, how vertices form triangles, whether triangles are filled, how the result is blended with what is already in the image, and the format of that image.

Older graphics APIs let a program change those settings one at a time while drawing, and the driver had to work out, in the middle of a frame, what GPU code the current combination needed. That caused stutter. Vulkan asks for the whole combination up front, as one object, so the slow part (the driver compiling the shaders for the GPU) happens when the pipeline is built and not while drawing. The price is that two draws that differ in any of those settings need two pipelines.

A few settings can be left out of the pipeline and supplied while drawing: **dynamic state**. Ours leaves out the viewport (which part of the image the shader's -1 to 1 coordinates map onto) and the scissor (a rectangle outside which nothing is drawn). Both depend on the window's size, and baking them in would mean a new pipeline on every resize.

Because we use dynamic rendering, the pipeline is told the format of the image it will draw to, and it only works with images of that format. The meshes are drawn to the scene's own image, whose format never changes. The swapchain's format can change when it is rebuilt, so for the pass that draws to the window `Renderer` checks each frame and builds that pass again if it has. The debug overlay does the same with ImGui's pipeline.

**Push constants.** A shader often needs a few values that change from one draw to the next, such as where the thing being drawn is. The cheapest way to supply them is as *push constants*: a small block of bytes (at least 128 are guaranteed) recorded in the command buffer next to the draw command. The pipeline's *layout* declares how many bytes there are and which shader stages read them. Ours is `gfx::DrawConstants`, a matrix and a colour (80 bytes), and `shaders/mesh.slang` declares the same struct. Larger or longer-lived data, such as textures and lights, will use other mechanisms later.

`gfx::Pipeline` is deliberately minimal for now: a depth test, no blending, and one matrix and one colour passed to the shaders. Each of those arrives with the feature that needs it.

## Meshes (`src/gfx/mesh.cpp`)

![A square drawn from a vertex and an index buffer](../images/mesh.png)

A **mesh** is a shape made of triangles. It lives on the GPU as two buffers:

- The **vertex buffer** holds each distinct corner once, as a `gfx::Vertex`: a position, a colour, a place on the texture, a normal (the direction the surface faces there) and a tangent (which way the texture runs across the surface there; [materials.md](materials.md), "Bumps").
- The **index buffer** holds three numbers per triangle, each naming a corner by its place in the vertex buffer.

The square above is four vertices and six indices (`0 1 2` and `2 3 0`). The two triangles share the corners on one diagonal, and with indices those corners are stored once and run through the vertex shader once. In a real model a corner is typically shared by six triangles, so this saves most of the work.

Three places have to agree on what a vertex looks like, and nothing checks that they do except the picture:

1. `struct Vertex` in `mesh.cppm`, which is how the bytes are laid out in the buffer.
2. `vertex_attributes()` in `mesh.cpp`, which tells the pipeline where each field is and gives it a numbered *location*.
3. `VertexInput` in `shaders/mesh.slang`, which declares an input at each location.

Positions in a mesh are in metres, relative to the mesh's own origin. The vertex shader multiplies each by one matrix that takes it all the way to clip space; `docs/notes/maths.md` describes the steps that matrix combines.

### Models (`src/gfx/model.cpp`)

A `gfx::Model` is several meshes that belong together, the textures they use, and a list of *parts*: which mesh goes where. Drawing it is a loop over the parts, and each turn of the loop does the three things any draw needs: push the constants (the part's matrix and its mesh's colour), bind the material (the mesh's pictures, with a white pixel for any it lacks), and draw the mesh. A material is made for each different set of pictures, so meshes that use the same ones share it.

Nothing about a model is new to Vulkan; it is bookkeeping over `Mesh`, `Texture` and `Material`. Two choices are worth knowing:

- **The colour is a push constant, not part of the material.** A glTF material is a colour multiplied by a picture. The picture needs a descriptor set, but the colour is four numbers, so it travels with the matrix. Parts in five flat colours then share one material (the white pixel) and need no textures at all. The material's other plain numbers travel the same way: how metallic and how rough the surface is, and any light it gives off. The fragment shader is the one that will want those, so the pipeline's layout says both shaders read the push constants, and every push has to say the same.
- **`gfx` does not read model files.** `gfx::ModelSource` is plain vectors in the layout the renderer draws, in the same way that `gfx::TextureSource` is plain pixels. The program fills one in from what `assets::load_model` returns, so neither module needs the other.

## Depth (`src/gfx/renderer.cpp`, `src/gfx/pipeline.cpp`)

![Two squares passing through each other](../images/depth.png)

Triangles are drawn in the order the program sends them, and by default a later one simply paints over an earlier one. That is wrong whenever something drawn later is further away, and no drawing order can fix two shapes that pass through each other, like the two squares above.

The fix is a second image the size of the window, the **depth buffer**, holding for each pixel how far away the nearest thing drawn there so far is. Before a pixel is written its depth is compared with the stored one: if it is nearer, it is drawn and its depth stored; if not, it is thrown away. This is the **depth test**, and it is a setting of the pipeline.

Our depth is reversed (see `docs/notes/maths.md`): 1 is the near plane and 0 is infinitely far. So the depth image is cleared to 0 at the start of every frame, the test passes when the new depth is **greater**, and the image stores 32-bit floats. A GPU that cannot draw to that format is rejected when the device is chosen.

In the code:

- `gfx::Image` (in `memory.cpp`) is an image with its memory and a *view*, the handle drawing commands take. `Renderer` keeps one as the depth image, beside the scene's colour image, and makes new ones whenever the swapchain's size changes.
- Each frame the depth image gets a layout change like the colour image does, and is handed to `beginRendering` next to it.
- The debug overlay is not drawn in that round of rendering but in the second pass, which has no depth image. A pipeline must match the images it draws to, and ImGui's pipeline has no notion of depth.

**Model matrices.** The two squares are the same shape in two places. Where a mesh sits in the world is a matrix of its own, the *model matrix*, and the matrix pushed for each draw is `view_projection * model`.

## Textures (`src/gfx/texture.cpp`)

A `Texture` is a picture on the GPU that shaders can read. Making one takes more steps than a buffer, for two reasons.

**The CPU cannot write to it.** An image's memory is on the graphics card. So the pixels are first written to an ordinary buffer the CPU can reach, called a *staging* buffer, and the GPU is told to copy from that into the image. The staging buffer is thrown away afterwards. This is the first place we send the GPU commands outside a frame: `run_commands` (`src/gfx/commands.cpp`) records a few commands, submits them and waits. That is fine while loading and must never happen while drawing.

**An image has a layout.** The GPU arranges an image's memory differently depending on what is being done with it, and has to be told when that changes. A texture goes through three:

| Layout | Used for |
| --- | --- |
| `TransferDstOptimal` | being copied into |
| `TransferSrcOptimal` | being copied out of |
| `ShaderReadOnlyOptimal` | being read by shaders, where it stays |

### Mipmaps

A texture seen from far away covers few pixels on screen. Reading the full-size picture then skips most of its pixels, and which ones are skipped changes as the camera moves, so the surface shimmers. The cure is to store smaller copies as well, each half the size of the one before, down to one pixel. These are *mip levels*; level 0 is the full picture. The GPU picks the level that matches the size on screen. All the copies together take a third more memory.

We make them on the GPU when the texture is created. Each level is made from the one above by a *blit*, a copy that can change size and averages as it shrinks:

1. All levels: `TransferDstOptimal`. Copy the staging buffer into level 0.
2. For each further level: switch the level above to `TransferSrcOptimal` and blit from it.
3. All levels: `ShaderReadOnlyOptimal`.

### sRGB

Picture files store colours in sRGB, where the numbers are spaced the way eyes see and not by brightness (`docs/notes/assets.md`). A texture holding colour is created with the format `R8G8B8A8Srgb`. The bytes in memory are the same as in the file; the format tells the GPU to convert to real brightness each time a shader reads the texture, and to do the averaging for mipmaps on real brightness too. A texture holding data that is not colour uses `R8G8B8A8Unorm`, which converts nothing.

The tests show the difference with a picture that is half black and half white. Its one-pixel mip level is 128 as plain numbers, and 188 as sRGB: half the light, which sRGB writes as 188.

### Cube maps

A `CubeTexture` is a picture of everything round a point, which a shader reads with a direction and not a place on a flat picture. It is how the surroundings reach a shader as light ([materials.md](materials.md), "Light from the surroundings").

To Vulkan it is an ordinary image with two things different, both in `Image` (`ImageOptions::cube`):

- **Six layers.** An image can be a stack of pictures of one size, called *array layers*. A cube map is a stack of six, one a face, always in the order +X, -X, +Y, -Y, +Z, -Z.
- **A flag and a view.** The image is created with `CubeCompatible`, and its view is of type `Cube` and not `2D`. The view is what makes a shader see one cube and not six pictures.

Three more differences from a `Texture`:

- **Its mip levels are given, not made.** A texture's smaller copies are averages of the picture. A cube map of the surroundings holds a differently blurred picture at each level, worked out beforehand, so every level is copied in from the staging buffer: one copy command a level, each taking all six faces at once.
- **Its pixels are half-floats** (`R16G16B16A16Sfloat`). Light can be far brighter than white, which a byte cannot hold. A full float for each of four channels would be 16 bytes a pixel, and GPUs are not required to blend between such pixels. A *half-float* is the same idea in 16 bits: fewer digits, and a largest value of 65504. Every GPU blends them. C++ has no such type that both our compilers offer, so `half_float` and `from_half_float` in `texture.cpp` convert by hand.
- **Nothing reads it in a shader yet.** That is the next step.

### Giving a shader a texture (`src/gfx/material.cpp`)

![The test texture on one of the squares](../images/texture.png)

A shader cannot be handed a texture the way it is handed a matrix. Push constants hold a few bytes of numbers; a texture is an object on the GPU. Objects reach shaders through **descriptors**, and there are four pieces to it:

| Piece | What it is | Ours |
| --- | --- | --- |
| Descriptor | A reference to one GPU object that a shader can read | A texture together with its sampler |
| Descriptor set | A group of descriptors bound together with one command | `Material`: the pictures one surface is drawn with |
| Descriptor set layout | The shape of a set: what kind of thing is at each numbered binding, and which shader stage reads it | `create_material_layout`: bindings 0 to 2, each a texture and sampler, for the fragment shader |
| Set number | Which of the pipeline's sets this is; a pipeline can have several bound at once | 1 (set 0 is the frame's, below) |
| Descriptor pool | Where sets are allocated from | One small pool inside each `Material`, for now |

The pipeline is built knowing the layout, so it knows what its shaders will be given. Then for each draw: bind the material, push the constants, draw. In the shader each texture is declared with the same two numbers, binding and set:

```slang
[[vk::binding(0, 1)]] Sampler2D base_colour;
[[vk::binding(1, 1)]] Sampler2D metal_rough;
[[vk::binding(2, 1)]] Sampler2D normal_map;
```

A material holds three pictures (`gfx::MaterialPictures`): the surface's colour, what it is made of at each place on it, and which way it faces there ([materials.md](materials.md), "Pictures of the numbers" and "Bumps"). A set is filled in once, when the material is made: each binding is pointed at its picture with a *write*, and all the writes go in one call (`updateDescriptorSets`). Binding the set for a draw then hands the shader both at once.

There is one pipeline, so every draw is given all three. Something that lacks a picture is given a single white pixel in its place. For the first two, what the picture would have been multiplied with is left unchanged; the third is not read at all unless the draw says how strongly to apply it. A shader does not have to read everything a set holds: `effects.slang` declares only the first.

A **sampler** is separate from the texture: it is the rules for reading one. Ours blends between neighbouring pixels and between mip levels, repeats the picture beyond its edge, and uses *anisotropic filtering*, which takes several samples along the direction of view so that a surface seen at a shallow angle (the ground from a low-flying airship) stays sharp instead of smearing.

### Values for the whole frame (`src/gfx/frame.cpp`)

Some values are the same for everything drawn in a frame: the camera's matrix, where the camera is, and where the sun is. Sending them again with every draw as push constants would work, but push constants are small (128 bytes guaranteed) and the matrix, colour and material of the thing being drawn already use 112.

Such values go in a **uniform buffer**: an ordinary `gfx::Buffer`, created with the `eUniformBuffer` usage, that a shader reads as a struct. It reaches the shader the same way a texture does, through a descriptor set, so the four pieces in the table above appear again:

- `gfx::FrameConstants` is the struct, and `shaders/mesh.slang` declares the same one as a `ConstantBuffer<FrameConstants>`.
- `create_frame_layout` describes a set with the uniform buffer at binding 0, the picture of the surroundings at binding 1, and the sun's map at binding 2 (both below). Binding 3 is the table of the air in front of the scene, a 3D picture ([sky.md](sky.md), "The air in front of the scene"), pointed at like the surroundings. Binding 4 is how much of the sun gets through the clouds to each piece of ground ([clouds.md](clouds.md), "Their shadows"), pointed at once, like the sun's map. It is two pictures at the one binding, a wide one and a fine one: a binding can hold a list of things of one kind (`descriptorCount = 2` in the layout, and two entries in the one write that fills it), which the shader declares as a list (`Sampler2D cloud_shade[2]`) and picks from by number. The pool the set comes from has to be sized by how many pictures there are, not by how many bindings.
- `gfx::FrameUniforms` owns the buffer and the set that points at it. The set is filled in once. After that, each frame only copies new values into the buffer.

A pipeline can have several sets bound at once, each with a number. Ours has two: **set 0 is the frame's, set 1 the material's.** The order is deliberate. Binding a set leaves the lower-numbered ones in place, so what changes least often takes the lowest number: the frame's set is bound once, and the materials change after it without disturbing it.

With the camera's matrix in the frame's set, the push constant's matrix is only the *model matrix*: where this one thing is in the world. The vertex shader applies the two in turn.

There is one such buffer for each frame slot ("Frames in flight" above). A frame writes its slot's buffer after waiting for the frame that read it last, so the write never reaches a buffer the GPU is still reading.

**The surroundings travel with the frame too.** The light from all round a scene ([materials.md](materials.md), "Light from the surroundings") is the same for everything drawn in a frame, so it goes in the frame's set and not in a set of its own. `gfx::SkyLight` (`src/gfx/sky_light.cpp`) holds it on the GPU in two forms:

- **The picture and its blurred copies**, a `CubeTexture` with a sampler that blends between pixels and between copies. The set's binding 1 points at it, and the shader declares it as a `SamplerCube`. `FrameUniforms::show` points the binding at another sky.
- **Nine colours for matt surfaces**, which are plain numbers and so ride in `FrameConstants` with everything else, beside the number of the roughest copy.

**So does the sun's map** ([shadows.md](shadows.md)). It is one image for as long as the renderer lives, so the set's binding 2 is pointed at it once, when the set is made, with the map's own sampler. That sampler is of a kind not met before: one that **compares**. A shader hands it a place on the image and a number, and it answers not with what the image holds there but with whether the number is at least that, as 1 or 0; set to blend, it asks that of the four nearest pixels and blends the four answers. Any depth format a shader can read can be read this way: Vulkan has required it since 1.3, so `open_device` asks only that the depth format can be read by a shader. The map is in fact several maps of one size ([shadows.md](shadows.md), "Several maps at once"), kept as one image with several **array layers**: `ImageOptions::stack`. An image's view can show one layer, as a plain picture, or all of them as a stack that a shader reads by a place and a layer's number. Here each map has a pass of its own, which draws to a view of that one layer; the set is pointed at the view of them all. The shader declares that as a `Sampler2DArrayShadow`. Where the map is in the world, and how big its pixels are, are plain numbers and ride in `FrameConstants`.

**And so does anything the debug panel changes for every surface at once.** `gfx::View::bump_strength`, the panel's "Bumps" slider ([materials.md](materials.md), "Bumps"), is one number in `FrameConstants` that the fragment shader multiplies each material's own strength by. A new value costs nothing but the copy into the buffer that every frame makes anyway.

Only `mesh.slang` reads them. The effects shaders share the declarations and use neither; a shader's declaration of something it does not use is dropped when it is compiled, and a set may offer more than a shader takes.

When a frame's surroundings differ from the last frame's, the renderer makes a new `SkyLight`. The old one may still be in use by the frame in flight, so it is retired ("Destroying things later" above), and each slot's set is pointed at the new one when that slot's turn next comes, after the wait for the frame that used it last.

## Lighting (`shaders/lighting.slang`, `src/gfx/frame.cppm`)

![The airship and the squares lit by the sun](../images/sun.png)

Without light every part of the airship is one flat colour and only its outline can be read. With it, each face is brighter or darker by the way it faces, and the shape appears.

There is one light, `gfx::Sun`: far enough away that its rays are parallel, so it is a direction and a colour and has no position. The fragment shader works out, for each pixel:

```
colour = surface colour × (ambient + sun colour × max(0, n · l))
```

- **n** is the *normal*: the direction the surface faces, one unit long. Each vertex carries one; the model file supplies them.
- **l** is the direction from the surface towards the sun, also one unit long.
- **n · l** is their dot product, which for unit vectors is the cosine of the angle between them: 1 when the surface faces the sun squarely, 0 when it is edge-on, negative when it faces away. Light spread over a tilted surface is thinner in exactly that proportion. Negative values are cut off at 0, since a surface cannot be lit from behind. This is *diffuse* or *Lambert* shading, the simplest model that looks right for matt surfaces.
- **ambient** (now `Sun::surroundings`) stands in for all the light that does not come straight from the sun: the sky, and light bounced off everything else. It is one constant colour added everywhere. Without it the side away from the sun would be black.

That was the whole of it when the sun was added, and it is still most of what a matt surface shows. The shader now also works out what bounces off the top of a surface, which is what makes one thing look like metal and another like cloth: see [materials.md](materials.md).

Things worth knowing about how it is done:

- **Linear light.** Adding and multiplying light only gives the right answer on real brightness, not on sRGB numbers (`docs/notes/assets.md`). Textures are converted when they are read and the window's image converts back when it is written, so the shader's arithmetic is all linear without doing anything itself.
- **Normals are turned with the model.** The vertex shader multiplies each normal by the top left three by three part of the model matrix, which holds its turning and scaling but not its movement. That is correct while a model is scaled the same in every direction. Stretching one would need a different matrix (the inverse transpose); nothing is stretched yet. A model that is mirrored (a negative scale) is allowed for: mirroring swaps which side of each triangle the GPU calls the front, so the vertex shader turns the normal round when the matrix's determinant is negative, and the rule in the next point still gives the side that is seen.
- **Flat or smooth.** The airship's envelope shows its facets because each of its triangles has its own corners, all with the triangle's normal. Shared corners with averaged normals would shade it smoothly. That is decided in the model file, not in the renderer.
- **Both sides are lit.** Triangles are drawn whichever way they face, and for the back of one the shader turns the normal round (`SV_IsFrontFace`). The GPU decides which side is the front by the order of the corners on screen: anticlockwise is the front. The two test squares had theirs clockwise, which never showed until now.
- **The sun can be moved.** The debug panel has a "Sun" page: its compass bearing, its height above the horizon, and the colours of the sunlight and of the surroundings: overhead, at the horizon and below. The two angles are easier to set than a vector's three numbers; `gfx::sky_angles` and `gfx::direction_towards` convert between them (the compass is in `docs/notes/maths.md`).
- **Nothing brighter than white.** The sun and the ambient light add up to 1 at most, because a result above 1 is simply cut off. Bright light that rolls off gracefully needs HDR and tone mapping, which are planned for M2, as are shadows.

## Compute passes (`src/gfx/compute.cpp`)

Everything else here draws: triangles go in, and the GPU works out a colour for each pixel of an image they cover. A **compute pass** draws nothing. Its shader is simply run a number of times, each run told which one it is, and reads and writes whatever its descriptor set points at, wherever it chooses. `gfx::ComputePass` is the pipeline for one, and its first use is the table of the air in front of the scene ([sky.md](sky.md), "The air in front of the scene").

- **Groups.** The shader declares how many runs make a group (`[numthreads(8, 8, 1)]`: 8 across, 8 down, 1 in), and `dispatch` asks for a number of groups each way. The table is 32 by 32 rows, so it asks for 4 by 4 groups of 8 by 8.
- **A picture it writes to is a storage image.** It is declared in the shader with its format (`RWTexture3D<float4>`, `rgba16f`) and written by a pixel's number, with no sampler. While it is being written that way it is in the layout called "general", the one layout that allows it, and a barrier moves it to the reading layout afterwards.
- **Not while drawing.** A compute pass is recorded between one `endRendering` and the next `beginRendering`.
- **3D pictures.** An `Image` can now be a block of slices (`ImageOptions::depth`), read by a place across, down and in. Unlike a stack of pictures, a read between two slices blends them.

Compute needs no feature switched on, and every Vulkan GPU can write to a picture of four 16-bit floats. What does have to be checked is the queue. Commands are submitted to a queue, queues come in families that can each do some kinds of work and not others, and Vulkan does not promise that a family that draws also runs compute shaders. It only promises that, where anything draws, some family on some GPU does both. We submit everything to one queue, so `Device` takes a family that draws, runs compute shaders and can show images in the window, and turns down a GPU that has none.

## GPU memory (`src/gfx/memory.cpp`)

Vulkan separates a thing from the memory it lives in. Creating a buffer gives a handle with no storage; the program must then ask the driver for memory of a suitable kind and bind the two together. Doing that by hand for every buffer is a poor idea for three reasons:

- Drivers limit the number of separate allocations, often to about 4000. A game has far more buffers and images than that.
- Each allocation is slow, a request to the operating system.
- A GPU offers several *memory types* (on the graphics card, in system memory, visible to the CPU or not, cached or not), and picking the right one for each use takes a page of code.

So programs ask for a few large blocks and cut them up themselves. **Vulkan Memory Allocator** (VMA), a library from AMD that almost every Vulkan program uses, does exactly that. `Device` creates one allocator when it opens the GPU. VMA is a "single header" C library: `memory.cpp` is the only file that includes it, and the rest of the module sees an untyped pointer.

`gfx::Buffer` is a buffer together with its memory. Destroying it gives the memory back. `gfx::memory_usage(device)` reports the totals, in two sizes: the bytes buffers occupy, and the bytes of the blocks VMA has taken from the driver to hold them. The second is much larger at first, because the first block is sized for what is to come.

**Where buffers live, for now.** Unless it asks otherwise, a buffer is created in memory the CPU can write to directly ("host-visible") and is kept *mapped*, which means the memory has an address in our program and writing to the buffer is a plain copy. On a computer with a separate graphics card that memory is usually in system RAM, and the card reads it across the connection between them each time it draws, which is slower than reading its own memory. For a handful of small meshes this cannot be measured. The usual fix is to copy the data once into memory on the card through a temporary "staging" buffer; that arrives with the first data large enough to need it, the glTF models.

The exception is a buffer that only the GPU itself fills, which asks for the card's own memory (`BufferMemory::GpuOnly`). It is not mapped, so our program can neither write nor read it, and it needs no staging buffer because nothing is copied in from our side. What the GPU builds for following rays is kept there (see "Following rays").

## Validation layers

Vulkan drivers do almost no error checking, for speed: a wrong call can do anything from nothing to a crash. The validation layers are an optional component that sits between the program and the driver and checks every call against the specification. Each problem is reported through a callback (`on_validation_message`), which we print and count.

They are installed separately from the driver (`vulkan-validation-layers` on Arch, the Vulkan SDK on Windows), so players will not have them. `Validation::IfAvailable` uses them when present. Tests ask for `Validation::Required`, and a correct program produces no messages at all.

## The features we switch on

Dynamic rendering and synchronization2 became a guaranteed part of Vulkan in version 1.3, so any 1.4 driver has them. The rest are optional in Vulkan, and come in two kinds. Shader draw parameters and sampler anisotropy we cannot do without, so a GPU without them is rejected when the device is chosen; in practice every desktop GPU has both. Swapchain maintenance and ray queries are switched on where the GPU has them and done without where it has not, so no GPU is rejected for lacking them.

- **Shader draw parameters.** Lets a shader read which vertex and which instance it is being run for, counted from the start of the draw call. The Slang compiler uses it for something as ordinary as a vertex's index, so nearly every vertex shader we write needs it.
- **Dynamic rendering.** Lets drawing commands name the images they draw into directly. The original design needed "render pass" and "framebuffer" objects set up in advance, which is a lot of ceremony for no benefit on desktop GPUs.
- **Synchronization2.** A cleaner version of the calls that tell the GPU when one piece of work must wait for another.
- **Sampler anisotropy.** Lets a sampler use anisotropic filtering (see "Giving a shader a texture"). Optional in Vulkan, present on every desktop GPU, and checked when the device is chosen.
- **Swapchain maintenance** (`VK_EXT_swapchain_maintenance1`). Present fences: see "Replacing the swapchain". Used when present and done without when not, so no GPU is rejected for lacking it.
- **Ray queries** (`VK_KHR_ray_query`, `VK_KHR_acceleration_structure`, and `bufferDeviceAddress` from Vulkan 1.2). See "Following rays", below. Also used when present and done without when not.

### Following rays

Everything else here draws triangles: each is laid on the screen and the pixels it covers are coloured. Some questions are not about what the camera sees. "Is anything between this place and the sun?" is one, and the usual answer, a picture of depths drawn from the sun (see [shadows.md](shadows.md)), is only as fine as that picture's pixels. A **ray query** asks the question itself: a shader gives a place to start, a direction and a distance, and the GPU says what the line meets first, exactly.

A GPU cannot search every triangle for every pixel, so the scene is sorted first, into boxes inside boxes with a few triangles in the smallest, and a line is tested only against the boxes it passes through. Vulkan calls the sorted scene an **acceleration structure**, and builds it on the GPU when asked. Building one is described by where its triangles are kept, as an address in the GPU's memory and not as a buffer object, which is what the third feature allows.

It comes in two levels (`src/gfx/solid.cpp`). One mesh's triangles, sorted, are a **bottom-level** structure, here a `Solid`: built once from a mesh, in the mesh's own space, and kept in the GPU's own memory. The scene is a **top-level** structure, here a `SolidScene`: a list of solids, each with the matrix that places it in the world, sorted in turn. That is what a shader's query is asked of. A solid used twenty times is built once and listed twenty times, and since the list is short the scene is built again every frame, which is how something that moves is where it is now. Both are built by commands, like drawing, and both need a little working memory while they are built, whose address the GPU may want rounded to a multiple of some size (`working_memory`).

The renderer keeps a scene of solids for each frame in flight and builds it first thing in the frame's commands (`Renderer::record`), before any pass, because building is not allowed inside one. The frame's set of values has a sixth place that points at it (`FrameUniforms::show_solids`), which only exists on a GPU that follows rays.

Graphics cards have had hardware for this since about 2018: Nvidia's RTX 20 series and later, AMD's RX 6000 and later, Intel's Arc, and the integrated graphics of recent laptops. Older cards, and some drivers, do not. So the device switches the group on when all of it is there (`Device::traces_rays`) and whatever uses it must have another way. Mesa's software GPU, which the tests run on in CI, has it too. `DeviceOptions::trace_rays` set to false leaves it off, which is how a machine that has it tests the other way.

## Vulkan-Hpp and `vk::raii`

Vulkan itself is a C API. Vulkan-Hpp is the official C++ wrapper around it, and we use it as a C++ module: `import vulkan;`. Three things about it show up in the code:

- **`vk::raii` types** such as `vk::raii::Device` destroy their Vulkan object in their destructor. An object built from `nullptr` is empty and gets a real value assigned later. Vulkan objects must be destroyed in the reverse of the order they were created in, which is what C++ does with class members anyway, so the member order in `Device` matters.
- **Structs with designated initialisers.** `vk::ApplicationInfo{.apiVersion = ...}` fills in a Vulkan struct by field name; fields not named are zero. We build the module with `VULKAN_HPP_NO_STRUCT_CONSTRUCTORS` to allow this.
- **Errors are exceptions.** A Vulkan call that returns an error code throws a `vk::SystemError`. `airship.gfx` catches these at its boundary and rethrows `airship::gfx::Error`, so no other module needs to know about Vulkan's types.

`vk::StructureChain` is the last oddity. Vulkan extends a struct by linking further structs to it through a `pNext` pointer. `StructureChain<A, B>` holds both and does the linking; `get<A>()` returns the first one, ready to pass to Vulkan.

## Timing the GPU

How long a frame takes on the CPU says little about how long it takes on the GPU: the CPU records commands and hands them over, and the GPU works through them later, at its own pace. To time the GPU's work, the GPU itself writes down the time.

A **query pool** is a small table the GPU writes into and the CPU reads back. One of the "timestamp" kind holds times: `writeTimestamp2` in a command buffer has the GPU write its clock into one row when it gets that far. The stage given with it says how far "that far" is: `eNone` writes as soon as the command is reached, `eAllCommands` once everything recorded before it has finished. `gfx::PassTimer` writes one before a frame's first pass and one after each pass, and a pass's time is the difference between two.

Some things to know about it:

- **The clock counts in ticks**, and how long a tick lasts is the device's `timestampPeriod`, in nanoseconds. A queue family also says how many bits of a time it fills in (`timestampValidBits`); the rest are not to be read. Either being zero means the GPU cannot time its work at all, and then nothing is written.
- **A row must be cleared before it is written** (`resetQueryPool`, recorded in the frame's own commands) and must not be read before it has been cleared once.
- **The times are ready only once the GPU has done the frame.** Reading them sooner either waits or finds nothing. So they are read when the frame's slot comes round again, after its fence has been waited for, which the renderer does anyway: nothing waits for the times, and what is shown is a couple of frames old. Each slot has its own rows, so a frame's times are not written over by the next frame before they are read.
- **A pass that a frame does without** (no shadows, or smooth edges off) is still ended, and its time is nothing.
