# Assets

`airship.assets` reads files into plain data in memory. It never touches the GPU; `airship.gfx` is handed the result.

## Where they live

The game looks in the folder called `assets` next to its own executable, in a build and in a package alike. The build copies them there (`cmake/CopyAssets.cmake`).

To add one: put it under `assets/`, add it to the list in `assets/CMakeLists.txt` (a file not listed is not shipped), and add a row to `assets/CREDITS.md`. The repository is public, so only files that may be redistributed can go in.

## Images

`assets::load_image` reads a PNG into an `assets::Image`: a size and four bytes a pixel (red, green, blue, alpha), row after row from the top, whatever the file held.

Decoding is [stb_image](https://github.com/nothings/stb), a single-header library whose code is compiled only in `src/assets/image.cpp`, built for PNG alone.

- **Checked before decoding**: that the bytes are a PNG, and that it is no more than 8192 pixels each way.
- **A memory limit while decoding** (`allocation_limit`), because nothing in a PNG says how much its pixels unpack to. stb_image takes its memory through three macros, which `src/assets/stb_image_allocator.h` points at functions that enforce the limit; that file says why it has to be a header.
- **This does not make the loader fit for pictures from strangers.** The checks are so that a damaged file among the game's own gives an error that names it.
- **The bytes are returned as they are, in sRGB.** The GPU converts when a texture has an sRGB format ([vulkan.md](vulkan.md)).

## Models

`assets::load_model` reads a [glTF 2.0](https://www.khronos.org/gltf/) `.glb` into an `assets::Model`. Only `.glb` is read: one file a model is simpler to ship and to credit.

| In the file | In `assets::Model` |
| --- | --- |
| Primitive: triangles drawn with one material | `ModelMesh` |
| Node with a mesh | `ModelNode`, with one matrix that already includes its parents' |
| Material | `ModelMaterial`: base colour and its picture, metallic and roughness and their picture, a picture of bumps, light given off |
| Image | `Model::images`, decoded |
| Camera, light (`KHR_lights_punctual`) | `Model::cameras`, `Model::lights`. Nothing uses them now |

- **The tree is not kept**: the parts are a flat list. It will be kept when something has to move, such as a propeller.
- **Which way round.** glTF's units and axes are the game's ([maths.md](maths.md)). The standard says a model's front faces +Z; the game's own models face −Z, the way the camera looks. The loader leaves a model as it finds it, so one from elsewhere needs half a turn when placed.
- **A picture does not say whether it holds colours or plain numbers**; the material that uses it does. `demo::model_source`, which hands a loaded model to the renderer, marks each texture by its use (`gfx::ColourSpace`), and a picture used both ways becomes two textures ([materials.md](materials.md)).
- **A mesh with a bump map and no tangents is refused.** Working tangents out needs a library of its own (MikkTSpace). Export with tangents: the "Tangents" box under Data → Mesh in Blender's glTF exporter.
- **One side or both.** Unless a material says `doubleSided`, its mesh is drawn with a pipeline that skips triangles seen from behind (`Look::LitFrontOnly`). Drawn, the insides of the airship's envelope were lit in a stripe where it was side-on to the sun. The shadow maps still take in every triangle.
- **Refused, with a message naming the file**: a mesh without normals or not made of separate triangles, data kept in another file or as a `data:` URI, a required extension other than `KHR_lights_punctual`. Animation and skins are ignored.
- **How large.** A file may be up to 256 MiB (`max_model_file_bytes`) and what is decoded from it four times that (`max_model_decoded_bytes`), since several meshes may share vertices in the file and each gets its own copy.

Reading is [fastgltf](https://github.com/spnda/fastgltf), included only by `src/assets/model.cpp`. It does not catch everything a damaged file gets wrong: a description that claims more data than the file holds, or nodes hanging from each other in a loop, passed its checks. So `model.cpp` checks every index and every range of bytes itself before following it.

## The airships

Both are written by scripts, not drawn by hand, and the same Blender writes the same bytes every time. After changing a script, run it and commit both.

```sh
blender --background --factory-startup --python tools/blender/make-airship.py
blender --background --factory-startup --python tools/blender/make-airship-mk2.py
```

- `assets/models/airship.glb` is a greybox of about 500 triangles, 30 m long. The `sunlight` scene has it, and the smoke test's expected colours are taken from it.
- `assets/models/airship-mk2.glb` is about 17,800 triangles in twelve flat colours, with no pictures. Its look is a proposal; the art direction is not decided.

![The detailed airship from six directions](../images/airship-mk2.png)

The game's own models are in metres, +Y up, nose towards −Z, with the origin at the middle of the base. Parts that will move are separate named nodes with their origins where they turn (`PropellerLeft`, `PropellerRight`, `Rudder`, `Elevators`). `tests/assets/airship.test.cpp` checks this against the files.

Two things in the scripts:

- **Every part of the detailed airship goes through `finish()`**, which sorts points and faces by position. That is what makes two runs write the same bytes: Blender's bevel and inset tools leave faces in an order that changes from run to run.
- **One part with several materials becomes several meshes** in the game.

`tools/blender/preview-model.py` renders a finished `.glb` from six directions onto one sheet, without a window; its first lines list the options. Blender lights those pictures, so they say nothing about how the game draws the model. The steps for making a model are in the `model` skill (`.claude/skills/model/SKILL.md`).

## A live Blender session

[MCP for Blender](https://github.com/ahujasid/mcp-for-blender) (not part of this repository) lets Claude Code see and change the scene in an open Blender. Set-up, once:

```sh
uvx mcp-for-blender install-addon
claude mcp add blender --scope local -e DISABLE_TELEMETRY=true -e BLENDER_MCP_SAFE_MODE=1 -- uvx mcp-for-blender
```

Then enable "MCP for Blender" under Edit, Preferences, Add-ons, and start a new Claude Code conversation.

- **`DISABLE_TELEMETRY=true`**: without it the server sends its author a usage record for every tool call.
- **`BLENDER_MCP_SAFE_MODE=1`**: without it, Python sent to Blender can do anything you can. With it, scripts that touch files, programs or the network are refused. It also refuses ordinary Python it cannot follow, such as `lambda` or a class; the `model` skill has the rules.
- **Safe mode is a check by the server Claude Code starts.** The add-on itself asks nobody who they are: any program on this machine that connects to port 9876 while Blender is open can run Python in it. Stop the add-on's server or close Blender when done.
- **Nothing made there is in the repository.** What is worth keeping is written as a script under `tools/blender/`, and the script and its `.glb` are committed, not a `.blend`.

## The test texture

`assets/textures/uv-checker.png` is a checkerboard whose corner cells are red (top left), green (top right), blue (bottom left) and yellow (bottom right), so a texture drawn mirrored or upside down shows at once. `tools/make-test-texture.py` makes it.
