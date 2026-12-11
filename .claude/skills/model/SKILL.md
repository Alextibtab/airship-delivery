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

Never start Blender with a window yourself to get such a session. If the tools are not there, use the loop above and say that the live session is not connected.

### The work stays where the owner can see it

The point of the live session is that the owner watches. Every modelling step goes into their Blender through `execute_blender_code`. Do not move the work to a hidden Blender (`--background`) or to script files because it is quicker or because a script was refused: ask first. The one use of a hidden Blender agreed so far is a final render of a saved copy, said before it is started, because the live session renders on the processor and a hidden one can use the graphics card.

Keep `look` pictures small (`max_size`) in a long session: they stay in the conversation.

### What safe mode refuses

The server checks each script before sending it (`BLENDER_MCP_SAFE_MODE=1`), and a refusal throws the whole script away: nothing of it has run. Write scripts to these rules the first time.

- **Nothing carries over between calls.** Every script imports what it uses and defines its own helpers again.
- **A call must be to something the checker can name:** a `def` in the script, a builtin, or an attribute of an imported module. `V = Vector` and then `V(...)` is refused; write `def V(p): return Vector(p)`. Calling a function that was passed in as an argument is refused for the same reason.
- **Not allowed at all:** `lambda`, classes, `global`, `globals()`, `eval`, `exec`, `open`, and importing `os`, `sys`, `subprocess` or anything else that reaches files, programs or the network. `import random` and `import math` are fine.
- **`getattr`, `setattr` and `hasattr` need the attribute's name written out** as a string in the call. A name from a loop variable is refused; use one `try` per attribute.
- **Nothing that outlives the script:** handlers, timers, drivers, registering classes, Blender's text blocks, and add-on preferences.
- **Files only through Blender's own operators.** Import, export, render and save work. Appending or linking from another `.blend` does not.
- **Size:** 200,000 bytes and 20,000 syntax nodes a script. A whole model goes over in parts.

An error while a script runs is a different thing from a refusal: everything before the failing line has already happened. Send the rest, not the whole script again.

### Getting a live model into the repository

A model in the owner's Blender is not in the repository, and a `.blend` file is not committed: it cannot be read in a review, and the rule at the top still holds, the script is the source. When the owner says a live model is the one to keep:

1. Read it out of the scene with `execute_blender_code`: each object's name, parent, place, size, materials and triangle count.
2. Write or change `tools/blender/make-<name>.py` to build the same thing, reusing the scripts sent during the session. They were written to safe mode's rules, which an ordinary script does not need, so tidy as you go.
3. Run the script and compare its preview sheet with `look` at the live scene from the same sides, part by part, until they agree. Then finish as under "When it is good enough".
