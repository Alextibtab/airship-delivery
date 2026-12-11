---
name: model
description: "Make, change or judge a 3D model: write it as a Blender script, render it without a window, look at the pictures and improve it. Use when asked to create, improve, review or critique a model under assets/models, or to do anything with Blender."
---

# Making a model

A model here is written by a script under `tools/blender/`, and the `.glb` in `assets/models/` is that script's output. The script is what gets reviewed and changed; the file is committed with it. Never hand-edit a `.glb`, and never leave the only copy of a shape in a `.blend` file.

**A model made without looking at it is a guess.** The first airship was written blind and it shows. Every change to a model's script goes through the loop below, more than once.

## The loop

1. Change the script, and write its output into `build/`, not into `assets/`:

   ```sh
   blender --background --factory-startup --python tools/blender/make-<name>.py -- build/model-preview/<name>/<name>.glb
   ```

2. Render it, and read the picture it writes (`shaded.png`, six views on one sheet):

   ```sh
   blender --background --factory-startup --python tools/blender/preview-model.py -- \
       build/model-preview/<name>/<name>.glb build/model-preview/<name>
   ```

   It also prints each part's triangles and materials and the model's size. Read those too: a part with no triangles, or a model 300 m long, is found there first.

3. Look closer where it matters. `--focus Gondola` fills the pictures with one part and what hangs from it. `--views front-left,side --size 1400` writes single large views. `--style clay` shows the shapes without their colours, and `--style wire` shows how the surface is built.

4. Say what is wrong, in words, before changing anything. Then fix the worst thing and go round again.

`--background` matters: without it Blender opens a window on the owner's desktop.

## What to look for

- **The outline from far away.** Does it read as what it is at the size of a thumbnail? The sheet's small views are that test.
- **Proportions.** Parts that are right alone and wrong together: a cabin too small for its hull, engines too small to see.
- **Parts that float, or run through each other.** Struts that stop short, a roof inside the gas bag, details half buried in the surface they sit on. The close-ups show these; the sheet does not.
- **Faces that are inside out** show as holes or as dark patches. A shape that is not closed (a lone disc, an open tube) is where they come from.
- **Colour.** Do neighbouring parts differ enough to be told apart? Is anything glowing white that should not be?
- **Thin things.** A rope 2 cm across vanishes at a distance and flickers when it does not.

## When it is good enough

1. Write it into `assets/models/` by running the script without the path.
2. Run the script twice and compare the two files with `cmp`. They must be identical, so that `git status` shows whether the committed file is up to date. What breaks this: a Python `set` of Blender's faces or edges (use `dict.fromkeys`), Blender's ready-made cube and ball, and its bevel and inset tools, which leave faces in an order that changes from run to run. The cure for the last is to sort each part's points and faces by position just before it is turned into an object.
3. Check the file has nothing the game's loader refuses (`docs/notes/assets.md`, "What is not read yet"), and that the tests that load it pass.
4. List the file in `assets/CREDITS.md` and in `assets/CMakeLists.txt`.
5. Put a sheet in the pull request, under `docs/images/`.

## Conventions

Metres. In Blender, the nose points along +Y, right is +X and up is +Z; the exporter turns that into the game's +Y up and −Z forward. The origin is the middle of the model's base. A part that will move is an object of its own, named, with its origin where it turns.

Keep the look open. The game's art direction is not decided, so a model is one proposal: put its colours and proportions in named constants at the top of the script, where they are cheap to change.

## With the owner watching: a live Blender session

The owner can open Blender themselves, on a workspace of their choosing, and connect it to Claude Code (`docs/notes/assets.md`, "A live Blender session"). If tools whose names begin with `mcp__blender__` are available, that session exists:

- `look` and `get_scene_info` show what the owner is looking at. Use them to answer "what is wrong with this?" about a model they have open.
- `execute_blender_code` changes the scene in front of them. Use it to try something they ask for, where they can see it happen.
- Whatever is worth keeping goes back into the model's script, and the script is run and previewed as above. The live scene is a sketchpad.

Never start Blender with a window yourself to get such a session. If the tools are not there, use the loop above and say that the live session is not connected.
