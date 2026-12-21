---
name: model
description: "Make, change or judge a 3D model: write it as a Blender script, render it without a window, look at the pictures and improve it. Use when asked to create, improve, review or critique a model under assets/models, or to do anything with Blender."
---

# Making a model

A model here is written by a script under `tools/blender/`, and the `.glb` in `assets/models/` is that script's output. The script is what gets reviewed and changed; the file is committed with it. Never hand-edit such a `.glb`, and never leave the only copy of a shape you made in a `.blend` file. The one exception is a model the owner made by hand in Blender, which no script wrote: "Getting a live model into the repository", at the end, says what happens to it.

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

## In the game

Blender's pictures say how a model is shaped, not how the game will draw it: the game has its own light and its own shading of each material's colour, metal, roughness, bumps and glow (`docs/notes/materials.md`). When a test scene shows the model (`docs/notes/scenes.md`), look at the game's picture as well, before showing the owner anything.

The game draws the file in `assets/models/`, not the one in `build/model-preview/`. So first write the model being worked on over it, by running the script without the path. Nothing needs committing: the tool builds the working tree as it stands. Keep a copy of the file that was there, which may itself be a version that was accepted and not yet committed. The copy is made once, before the first try, and is not replaced by later ones:

```sh
[ -e build/model-preview/<name>/before.glb ] || cp assets/models/<name>.glb build/model-preview/<name>/before.glb
blender --background --factory-startup --python tools/blender/make-<name>.py
tools/screenshot.sh --scene <scene> build/model-preview/<name>/in-game.png
```

If the model is then turned down, copy `before.glb` back over it. Do not use `git checkout` for this: it brings back the committed file, which is not always the one that was there. Once the owner has accepted or turned down the work, delete `before.glb`, so that the next piece of work starts with a copy of its own.

The tool runs the game out of sight (the `run` skill, step 3) and takes several minutes the first time in a checkout. A model that no scene shows yet cannot be looked at this way; say so, and do not change the code to show it without being asked.

## When it is good enough

1. Write it into `assets/models/` by running the script without the path.
2. Run the script twice and compare the two files with `cmp`. They must be identical, so that `git status` shows whether the committed file is up to date. What breaks this: a Python `set` of Blender's faces or edges (use `dict.fromkeys`), Blender's ready-made cube and ball, and its bevel and inset tools, which leave faces in an order that changes from run to run. The cure for the last is to sort each part's points and faces by position just before it is turned into an object.
3. Check the file has nothing the game's loader refuses (`docs/notes/assets.md`, "What is not read yet"), and that a test under `tests/assets/` loads it and passes. A new model needs a new test: add it to a test file that is already there, or list a new test file in `tests/CMakeLists.txt`, where no file is found without being named.
4. List the file in `assets/CREDITS.md`, in `assets/CMakeLists.txt` (a file not listed there is not copied beside the game or packaged) and in the asset list of `tools/check-package.sh`.
5. Put a sheet in the pull request, under `docs/images/`.

## Conventions

Metres. In Blender, the nose points along +Y, right is +X and up is +Z; the exporter turns that into the game's +Y up and −Z forward. The origin is the middle of the model's base. A part that will move is an object of its own, named, with its origin where it turns.

Keep the look open. The game's art direction is not decided, so a model is one proposal: put its colours and proportions in named constants at the top of the script, where they are cheap to change.

## With the owner watching: a live Blender session

The owner can open Blender themselves, on a workspace of their choosing, and connect it to Claude Code (`docs/notes/assets.md`, "A live Blender session"). If tools whose names begin with `mcp__blender__` are available, that session exists:

- `look` and `get_scene_info` show what the owner is looking at. Use them to answer "what is wrong with this?" about a model they have open.
- `execute_blender_code` changes the scene in front of them. Use it to try something they ask for, where they can see it happen.

Never start Blender with a window yourself to get such a session. If the tools are not there, use the loop above and say that the live session is not connected. Claude Code finds these tools only when a conversation starts, so a conversation that was open before the owner connected Blender does not have them and will not get them: say that a new conversation will.

### The work stays where the owner can see it

The point of the live session is that the owner watches. Every modelling step goes into their Blender through `execute_blender_code`. Do not move the work to a hidden Blender (`--background`) or to script files because it is quicker or because a script was refused. Anything that runs out of the owner's sight during a live session is asked for first, each time. Two things are worth asking for: a final render of a saved copy, because the live session renders on the processor and a hidden Blender can use the graphics card; and writing a finished model into a script, below, which uses the hidden loop at the top of this page.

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

An error while a script runs is a different thing from a refusal: everything before the failing line has already happened, which inside a loop means some turns of it and not others, and the script's variables are gone. Do not send the whole script again, and do not guess where it stopped. Read the scene to see what exists, then send a script that makes what is missing.

### Getting a live model into the repository

A model in the owner's Blender is not in the repository. When the owner says a live model is the one to keep, what happens depends on how it was made.

**Made by scripts sent during the session.** The rule at the top holds: the script is the source, and no `.blend` file is committed, because one cannot be read in a review.

1. Ask the owner before starting: steps 3 and 4 run in a hidden Blender, as the loop at the top does.
2. Read the model out of the scene with `execute_blender_code`: each object's name, parent, place, size, materials, and vertex and triangle counts.
3. Write or change `tools/blender/make-<name>.py` to build the same thing from the scripts sent during the session. They were written to safe mode's rules, which an ordinary script does not need, so tidy as you go.
4. Run the script and check its result against the live scene, object by object. The names, parents, places, sizes and counts from step 2 must be the same numbers; a preview sheet beside `look` from the same sides is the second check, not the only one.
5. These checks show that the two agree in size, count and look, not that every point is the same. So the owner decides: import the script's `.glb` into their Blender beside the live model with `execute_blender_code`, in a collection of its own named `Comparison`, and ask. When they have answered, ask before removing that collection, and remove it: a copy left in the scene would go out with the model in a later export. Their yes is what makes the script's result the model. Then finish as under "When it is good enough".

**Made or changed by hand,** by the owner in Blender or from an imported file. No script made it, so no script can be its source, and copying its vertices into one would be a `.blend` file in a worse form. Do not rebuild it from its measurements and call the result the same model. Export the `.glb` from the live scene as it is, only the objects the owner names as the model and not whatever else is in the scene, and ask the owner how the `.blend` it came from is to be kept: this has not come up yet and is theirs to decide. Two things first. If any of it came from an imported file, that file is somebody else's work: find its source, author and licence, record them in `assets/CREDITS.md`, and do not commit it unless it may be passed on. And if the model had a script, that script no longer makes it and would overwrite the hand-made file the next time it is run: delete the script in the same pull request. Then finish with steps 3 to 5 of "When it is good enough", which hold for any model however it was made: the loader check and a test that loads the file, the three lists, and a sheet. In `assets/CREDITS.md` say that the model was made by hand, and by whom.
