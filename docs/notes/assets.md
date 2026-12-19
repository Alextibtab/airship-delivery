# Asset notes

An asset is any file the game loads while running that is not code: pictures now, models and sounds later. `airship.assets` reads them into plain data in memory. It never touches the GPU; `airship.gfx` is handed the result.

## Where assets live

| Place | Path |
| --- | --- |
| In the repository | `assets/` |
| Next to a game you built | `build/<preset>/app/assets/` |
| In a package | `assets/`, beside the executable |

The game always looks in the folder called `assets` next to its own executable, so a build and a package behave the same. The build copies the files there (`cmake/CopyAssets.cmake`), and copies one again whenever it changes.

Assets are listed one by one in `assets/CMakeLists.txt`, like source files. A file that is not listed is not copied and not shipped. To add one:

1. Put it under `assets/`.
2. Add it to the list in `assets/CMakeLists.txt`.
3. Add a row to `assets/CREDITS.md`: where it came from, who made it, and its licence. The repository is public, so only files that may be redistributed can go in.

## Images

`assets::load_image` reads a PNG file into an `assets::Image`: a size and a block of bytes, four per pixel (red, green, blue, alpha), row after row from the top. Whatever the file holds (grey, no alpha, 16 bits per channel) comes out in that one layout, so nothing later has to care.

Decoding is done by [stb_image](https://github.com/nothings/stb) (public domain). It is a "single-header library": one `.h` file holds the declarations and the code, and the code is only compiled in the one file that defines `STB_IMAGE_IMPLEMENTATION` before including it. For us that is `src/assets/image.cpp`, and nothing else includes the header. It is built for PNG only; the other formats it knows are switched off.

Two things are checked before any pixels are decoded: that the bytes are a PNG at all, and that the size in the header is no more than 8192 pixels each way. A damaged file should produce an error message that names it, not a crash or a request for gigabytes of memory.

A third limit applies while decoding. A PNG's pixels are stored compressed, and nothing in the file says how much they unpack to, so a file of a megabyte can claim to be one pixel and unpack to a gigabyte. The decoder is therefore given a memory limit worked out from the size in the header and the length of the file (`allocation_limit` in `image.cpp`), and a file that goes past it is refused. stb_image takes its memory through three macros; `src/assets/stb_image_allocator.h` points them at functions that enforce the limit, and explains why that one file has to be a header and not a module.

None of this makes the loader fit for pictures from strangers. The limit is on each block of memory, not on the total, and decoding the largest picture accepted can take about 1.75 GiB for a moment. The checks are there so that a damaged file among the game's own assets gives an error message that names it.

### The numbers in a PNG are not brightness

A PNG stores colours in **sRGB**: the numbers are spaced the way eyes see, with more of them given to dark shades. 128 is not half as bright as 255; it is about a fifth. Lighting maths needs real brightness ("linear" values).

`load_image` does not convert. It returns the bytes as they are in the file, and the GPU does the conversion when a texture is created with an sRGB format, exactly and for free each time the texture is read. That is the next step (`docs/notes/vulkan.md` will cover it).

## Models

`assets::load_model` reads a 3D model into an `assets::Model`: plain vectors of vertices and triangles, with no GPU involved. The file format is [glTF 2.0](https://www.khronos.org/gltf/), the open standard that Blender and the free asset packs export.

A glTF model can be a `.gltf` text file with its data in files beside it, or a single `.glb` that holds everything. Only `.glb` is read: one file per model is simpler to ship and to credit.

**What a glTF file holds, and what we call it.**

| In the file | Meaning | In `assets::Model` |
| --- | --- | --- |
| Buffer, buffer view, accessor | A block of numbers; a range of bytes in it; "so many values of this type starting here" | Read through, not kept |
| Primitive | A set of triangles drawn with one material | `ModelMesh` |
| Mesh | A list of primitives | The `meshes` list of a `ModelNode` |
| Node | A named part with a position, turn and size relative to its parent, and perhaps a mesh | `ModelNode`, if it has a mesh |
| Scene | The nodes at the top of the tree | Where the walk starts |
| Material | How a surface looks | `ModelMaterial`: base colour and its picture, how metallic and how rough and the picture of those two, a picture of bumps, and light given off. No other pictures |
| Texture, image | A picture and the rules for reading it; the picture's file | `Model::images`, decoded; the rules are not read |

**What comes out.** Every vertex has a position, a normal and a texture coordinate, and a tangent if the file gives one. Every node that has a mesh is listed with one matrix that already includes its parents' transforms, so the parts are a flat list. The tree itself is not kept; it will be when something has to move, such as a propeller.

**Which way round.** glTF's conventions are the game's (docs/PLAN.md, section 7): one unit is one metre, +Y is up, and triangles are anticlockwise seen from the front. The one difference is the front. The glTF standard says the front of a model faces +Z; the game's own models are made with the front towards −Z, the way the camera looks, so that nothing has to be turned when they are placed. The loader leaves a model as it finds it, so one from elsewhere that follows the standard needs half a turn about the upright axis when it is placed. Texture coordinates start at the picture's top left, as ours do.

**Materials.** A material comes out as a base colour and, if it has one, a picture to wrap over the surface (`ModelMaterial`). The colour is real brightness, not sRGB; the picture is decoded as any PNG is and stays sRGB. It also carries three things as plain numbers: how metallic the surface is and how rough, each from 0 to 1, and any light it gives off. A file that leaves the first two out means 1 for both, which is the format's rule, and a file with either outside 0 to 1 is refused. [materials.md](materials.md) says what the renderer does with them.

A material may also have a picture of those two numbers for each place on the surface (glTF's `metallicRoughnessTexture`; `ModelMaterial::metal_rough_image`): green is how rough and blue how metallic, each multiplied with the material's plain number. It is decoded like any other picture, but what it holds are plain numbers, not colours. Nothing in the picture says so. The material that uses it does, and `demo::model_source`, which hands a loaded model to the renderer, marks each texture by its use (`gfx::ColourSpace`). A picture that one material uses for its colour and another for its numbers becomes two textures.

A material may have a picture of bumps too (glTF's `normalTexture`; `ModelMaterial::normal_image`, with `normal_scale` for how strongly it is applied): which way the surface faces at each place on it, relative to the mesh's own normal. These are plain numbers as well, and marked so in the same way. Such a picture is laid on the surface by the mesh's **tangents** (glTF's `TANGENT`; `ModelVertex::tangent`): for each corner, which way the picture's left-to-right runs on the surface, and a fourth number, 1 or −1, that says whether it is laid on mirrored. [materials.md](materials.md), "Bumps", has the rest.

- **A mesh with a bump map and no tangents is refused.** The format lets a file leave tangents out and have the reader work them out, by a method that needs a library of its own (MikkTSpace). We do not, yet, as with normals: export the model with tangents. In Blender that is the "Tangents" box under Data → Mesh in the glTF exporter.
- **A tangent of no length, or whose fourth number is neither 1 nor −1, is refused.** The shader divides by the one and multiplies by the other.

glTF materials can say more still (a picture of where light does not reach, a picture of the light given off), neither of which is read. Every picture in the file must be a PNG stored inside the `.glb`, whether a material uses it or not; only those a material uses in one of the three ways above are decoded.

**One side or both.** A glTF material says whether its surface is to be seen from behind (`doubleSided`), and unless it says so, it is not. The loader reads it (`ModelMaterial::double_sided`), and a lit mesh whose material is single-sided is drawn with a pipeline that skips triangles seen from behind (`Look::LitFrontOnly`). So a closed shape's insides are never drawn: from inside the airship's envelope one sees out through it, as Blender shows it with back-face culling on. Drawn, those insides were lit in a stripe wherever the envelope was side-on to the sun, because the envelope has no thickness and the shadow test leans towards "lit" where a surface is side-on to the sun. The shadow maps still take in every triangle, from whichever side.

**Cameras and lights.** A node may place a camera or a light, and those in the scene are read, placed by their nodes as meshes are (`Model::cameras`, `Model::lights`). A camera looks along its own -Z with +Y up; only cameras with perspective are read (`ModelCamera`: its field of view, near and far, and shape if the file says), and an orthographic one is left out. Lights are not part of glTF itself but of an extension to it, `KHR_lights_punctual`, which Blender writes and which the loader switches on: directional, point and spot lights, each with a colour and a brightness (`ModelLight`), shining along their own -Z. The brightness is in the extension's units, lux for a directional light and candela for the others, and nothing yet says how that compares to the game's light. A camera that cannot see anything, or a light of less than no colour or brightness, is refused.

**What is not read yet.** Animation and skins are ignored. A file is refused, with a message naming it, if it has a mesh without normals, a mesh not made of separate triangles, data kept in another file or written out as text in the description (a `data:` URI), or a need for one of the format's optional extensions other than `KHR_lights_punctual`.

**How large.** A file may be up to 256 MiB (`max_model_file_bytes`), and what is decoded from it may take up to four times that (`max_model_decoded_bytes`). The second limit is needed because the first does not bound it: several meshes may use the same vertices in the file and each gets its own copy when decoded, every node that uses a mesh gets its own list of that mesh's parts, and a picture unpacks to far more than the bytes it has in the file, so a small file could otherwise ask for any amount of memory. A picture is counted once it has been decoded, which is when its size is known; the limits on a single picture (above) apply before that.

Reading is done by [fastgltf](https://github.com/spnda/fastgltf) (MIT), included only by `src/assets/model.cpp`. It unpacks the file and checks that it follows the format. It does not check everything a damaged file can get wrong: a description that claims more data than the file holds, or nodes that hang from each other in a loop, passed its checks when tried, it accepts indices stored as fractions, its checker follows a few indexes of its own without looking first (a sparse accessor's buffer views, an animation's samplers), and it decodes data written as text in the description without checking the text's length, which is why a file with any is refused before fastgltf is given it. So `model.cpp` checks every index and every range of bytes itself before following it. As with images, this is to turn a damaged file among the game's own assets into an error message; it is not a memory budget for files from strangers.

## The placeholder airship

`assets/models/airship.glb` is a greybox: an envelope 30 m long and 8 m across, a gondola under it, four tail fins, a rudder, and an engine with a propeller on each side. It is about 500 triangles in five flat colours, with no pictures.

It is written by a script, not drawn by hand:

```sh
blender --background --factory-startup --python tools/blender/make-airship.py
```

Blender does not open a window for this. The same Blender writes the same bytes every time, so after changing the script, run it and commit both. (Blender's ready-made ball was the one shape that did not come out the same twice, which is why the script builds the envelope a ring at a time.)

The model follows the rules for the game's own models (docs/PLAN.md, section 7): metres, +Y up, nose towards −Z, and the origin at the middle of the model's base. For the airship that is the point straight below the middle of the envelope, at the height of the gondola's underside; the gondola itself sits a metre ahead of it. The parts that will move are separate named nodes with their origins where they turn: `PropellerLeft` and `PropellerRight` at their hubs, `Rudder` at the foot of its hinge. `tests/assets/airship.test.cpp` checks all of this against the file, and is also the test that a file from a real exporter loads.

The game loads it at startup and draws it behind the two test squares (`add_distant_airship` in `src/demo/demo.cpp` places it; see [scenes.md](scenes.md)). `model_source` in the same file is where the loader's `assets::Model` becomes the renderer's `gfx::ModelSource`: each node's meshes become parts, and each material's base colour becomes its mesh's colour.

![The placeholder airship behind the test squares](../images/airship.png)

## The detailed airship

`assets/models/airship-mk2.glb` is a second airship, made to find out how far a model written as a script can go once each change is looked at (the next section). It is about 17,800 triangles in twelve flat colours, still with no pictures: a gas bag sewn from sixteen panels with battens at the nose, a boat-shaped gondola with a cabin, portholes and a railed deck of crates, an engine on an outrigger each side with a three-bladed propeller, four fins with a rudder and elevators, and the wires and ropes between them.

![The detailed airship from six directions](../images/airship-mk2.png)

```sh
blender --background --factory-startup --python tools/blender/make-airship-mk2.py
```

It follows the same rules as the placeholder, and `tests/assets/airship.test.cpp` checks them against the file: the size, the origin, which way is forward, and the nodes that will move with their origins where they turn (`PropellerLeft`, `PropellerRight`, `Rudder`, `Elevators`). Three things in the script are worth knowing before changing it:

- **The look is a proposal.** The game's art direction is not decided. The colours are one table at the top of the script (`MATERIALS`) and the proportions are named constants below it, so both are cheap to change.
- **Every part goes through `finish()`**, which joins doubled points, turns the faces outwards, and sorts the points and faces by position. The sorting is what makes two runs write the same bytes: Blender's bevel and inset tools leave faces in an order that changes from run to run, and so does a Python `set` of them.
- **One part with several materials becomes several meshes** in the game, one per material. The gondola alone is ten.

The game shows it in a test scene of its own, `--scene detailed-airship` ([scenes.md](scenes.md)). The scene the game starts in still has the placeholder, which the smoke test's expected colours are taken from. This is that scene as the game draws it, taken out of sight with `tools/screenshot.sh`:

![The detailed airship drawn by the game](../images/airship-mk2-in-game.png)

It is still flatter than the sheet. The brass and steel have only a sky of one colour to reflect, the lamp's glow does not spread, and nothing casts a shadow.

## Looking at a model

A model written by a script is written blind unless something draws it. `tools/blender/preview-model.py` loads a finished `.glb`, the same file the game loads, and renders it from six directions onto one sheet. Blender does not open a window for it, and it takes a few seconds:

```sh
blender --background --factory-startup --python tools/blender/preview-model.py -- \
    assets/models/airship.glb build/model-preview/airship
```

![The placeholder airship from six directions](../images/model-preview.png)

That writes `build/model-preview/airship/shaded.png`, the sheet above, and prints each part's triangles and materials and the model's size. `--style clay` draws everything in one grey, to judge the shapes alone, and `--style wire` draws the edges over it. `--views front-left,side` writes those views as single larger pictures, and `--focus Gondola` fills the pictures with one named part. The script's first lines list every option.

The pictures are for judging a model. Blender lights and shades them, so they say nothing about how the game will draw it; `tools/screenshot.sh` is for that.

Blender draws these with EEVEE, its fast renderer, which uses the graphics card and works without a window on this machine's driver. On a machine with no graphics card it would need Blender's slower renderer, Cycles; the script does not switch by itself.

The steps for making a model with this, and what to look for in the pictures, are in the `model` skill (`.claude/skills/model/SKILL.md`).

## A live Blender session

The loop above needs no open program. The other way is for you to have Blender open and let Claude Code see and change the scene in it, which suits looking at a model together: you point at what is wrong, and watch the change being made.

That is done by [MCP for Blender](https://github.com/ahujasid/mcp-for-blender) (GPL-3.0, not part of this repository). It has two halves: an add-on inside Blender that listens on this machine only, on port 9876, and a small server that Claude Code starts and talks to. Set-up, once:

```sh
uvx mcp-for-blender install-addon
claude mcp add blender --scope local -e DISABLE_TELEMETRY=true -e BLENDER_MCP_SAFE_MODE=1 -- uvx mcp-for-blender
```

Then, in Blender: Edit, Preferences, Add-ons, enable "MCP for Blender". The add-on starts listening whenever Blender is open; its panel is in the 3D view's sidebar (press `N`). Claude Code finds the tools when a conversation starts, so a conversation that was already open does not get them, and `claude --continue` will not restart one that still has work running in the background. The simple way is a new conversation: run `claude` in this folder and ask what is in your Blender scene.

What the two settings are for:

- **`DISABLE_TELEMETRY=true`.** Without it the project's server sends its author a usage record for every tool call (a random id for the installation, the tool's name, how long it took, versions, operating system). Prompts, code and pictures are only sent if you tick a box in the add-on's preferences.
- **`BLENDER_MCP_SAFE_MODE=1`.** Without it, Python sent to Blender can do anything you can: read and write any file, start programs, use the network. With it, scripts that do those things are refused, and modelling, materials, rendering, saving and import and export still work.

`--scope local` keeps the entry in your own Claude Code settings for this folder, not in the repository.

Two things to know. Safe mode is a check made by the server that Claude Code starts, on what Claude Code sends. The add-on itself asks nobody who they are: any program on this machine that connects to port 9876 while Blender is open can run Python in it, unchecked, with your access to your files. So leave the add-on listening on `localhost`, use this only on a machine whose other programs you trust, and stop the add-on's server from its panel, or close Blender, when you are done. And a model changed in the live session exists only in that Blender: what is worth keeping has to be brought into the repository, as a script where scripts made it (the `model` skill says how).

These steps were followed on 11 December 2026 with Blender 5.3, version 2.3 of the add-on and version 2.5.2 of the server, and worked as written. Three things that using it showed:

- **Safe mode refuses more than it sounds like.** It does not judge what a script does; it only allows a script built from pieces it can follow. So it refuses ordinary Python such as `lambda`, a class, or calling a function through another name, as well as the dangerous things. A refused script is not run at all. The rules are in the `model` skill, so that scripts are written to them the first time.
- **Rendering there is slow.** The open Blender renders with the processor unless you choose a graphics card under Edit, Preferences, System. A Blender started without a window can choose the card for itself, which is why a final render may be done that way, from a saved copy, once you have agreed to it.
- **Nothing made there is in the repository.** There is no button for it. When a live model is the one to keep and it was built by scripts Claude sent, Claude writes those into a script under `tools/blender/`, and checks the script's result against the live model, by its numbers and with the preview sheet. That part runs in a Blender without a window, so Claude asks first. The script and the `.glb` it writes are what gets committed, not a `.blend` file. A model you made or changed by hand is a different case, because no script can be its source: its `.glb` is exported as it is, and how the `.blend` behind it is kept is yours to decide when that first happens.

## The test texture

`assets/textures/uv-checker.png` is a grey checkerboard whose corner cells are red (top left), green (top right), blue (bottom left) and yellow (bottom right). If a texture ever appears mirrored or upside down, the corners show it at once. It is made by `tools/make-test-texture.py`; change the script and run it again instead of editing the picture.
