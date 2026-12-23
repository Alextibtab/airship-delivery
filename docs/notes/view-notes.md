# Notes of a view

When something on screen looks wrong, the picture alone is not enough to fix it: the same thing has to be seen again, from the same place, with the same settings. A note of a view (`demo::Note`, `src/demo/note.cppm`) is everything needed for that, in a text file.

## What a note holds

- A title and a description: what looked wrong, in the words of whoever saw it.
- The scene's name.
- The camera: where it is, which way it faces, and how wide it sees.
- How long the scene had been shown, which places whatever moves in it.
- Every setting the debug panel can change: the time of day, the sun, the sky and its air, the moon, the stars, each light, the exposure and tone-mapping curve, smooth edges, the strength of bumps, and the colouring of shadow maps.

A file looks like this, with a line for every setting:

```
title = The shadow under the gondola
description = Steps along its edge.\nWorse as the sun gets low.
scene = day-and-night
camera.position = 14 9 16
camera.orientation = 0.9238795 -0.1 0.3826834 0
camera.vertical_fov = 0.6
time.seconds = 40
cycle.hours = 18.6
...
```

The names are the names of the fields in the code, so a line can be found by searching for it. That also means the units are the code's: angles in radians, colours linear, the camera's direction as a quaternion (w, x, y, z). The debug panel shows some of these in friendlier units.

## Saving one

The debug panel's last page, "Note", has a box for a title, a box for a description, and a button.

![The Note page of the debug panel, after a note has been saved](../images/debug-panel-note.png)

*The page at its real size, 1920 by 1080, on a GeForce RTX 4090.*

"Save note" writes the note to the folder the game keeps for its user: `~/.local/share/airship-delivery/notes` on Linux, and `AppData\Roaming\airship-delivery\notes` on Windows. It is the same folder whichever copy of the game is run and wherever from (`platform::user_directory`), so a note saved from one checkout is found from another. The page then says which file it wrote, or why it could not; "Copy path" puts the file's whole path on the clipboard; and the picture saved with the note is shown underneath, so that what was caught can be seen. The picture on the page is the renderer's own copy on the GPU, set aside for the page (`Renderer::set_capture_aside`) and handed to ImGui as a texture, not the file read back.

The file is named for when it was saved, in UTC, and its title: `2026-12-22-141503-the-shadow-under-the-gondola.note`. A file is never written over. It starts with a few lines of comment that are not settings: when it was saved, the window's size in pixels, the GPU, and the direction the camera faces as three plain numbers.

Typing in the boxes does not fly the camera or quit the game: while a box has the keyboard, key presses go to it and not to the game (`ui::Overlay::wants_keyboard`).

The panel only collects the words (`ui::NoteForm`). `app/main.cpp` owns the scene, the camera and the settings, so it fills in the note and saves it (`save_note`).

## A picture of the frame

A note says where the camera was, not what was on screen. For that the renderer can keep the frame it is drawing as a picture (`gfx::Capture`, `src/gfx/capture.cppm`), when asked with `Renderer::capture_next_frame`.

What the GPU draws stays on the GPU; to have it as numbers it has to be fetched:

1. The last pass, the one that brings the scene to the window's colours, is drawn a second time, into an image of the capture's own. Not read from the window's image: that has the debug panel drawn over it, and a window's images need not allow being copied from.
2. That image is copied into a buffer the CPU can read (`copyImageToBuffer`). An image's memory is on the graphics card; a buffer of this kind is in memory both sides can reach.
3. The copy is one of the frame's commands, and commands only run some time after they are handed over. So for this one frame the renderer waits for the GPU to say the frame is done (its "fence") before reading the buffer. An ordinary frame never waits like that, which is why a picture is asked for one frame at a time.
4. A window's images usually keep blue first in each pixel and a file keeps red first, so the bytes are put in a file's order on the way out (`Capture::pixels`).

The image stays on the GPU afterwards, in a layout a shader can read, so the same picture can be shown in the debug panel without being sent back up.

Saving a note keeps the frame it is of and writes it beside the note as a PNG with the same name (`assets::save_png`, on a thread of its own, so the game does not stop while the picture is packed), so `…-moonset.note` has a `…-moonset.png`. The picture has no debug panel in it. Where the window's format is one that cannot be kept (ten bits a colour, or HDR), the note is saved without one.

`--save-frames <folder>` writes every frame drawn as `frame-00000.png`, `frame-00001.png` and so on. It is for looking at a run of frames one by one: with `--note <file> --still --frames 8`, say, it gives eight frames of the noted moment as the renderer drew them, which is how the shimmer of smooth edges or a shadow's edge crawling can be measured. Every frame then waits for the GPU, and its picture is packed as a PNG on another thread, a few at a time, so the game runs slower while it is on: about 40 ms more a frame at 1920 by 1080 in a debug build.

## Starting from a note

```sh
airship-delivery --note <file> [--still]
```

`--note` starts the game in the note's scene, with the camera and every setting as the note has them. A setting the file does not name stays as the scene has it, so a note can be a few lines written by hand. What could not be applied is printed:

- A value that makes no sense, or that the renderer would refuse: a field of view of 0, a sun in no direction, a clock at `nan`. The setting stays as the scene has it. The limits stand beside the settings in `each_setting`; the panel's sliders stay within them.
- A name this version of the game has no setting for: a dial that was renamed since, or a moon in a scene that has none.
- A setting the time of day decides. In a scene with a day and a night, `sun.towards`, `moon.towards`, `sun.surroundings_tint` and `display.exposure_stops` follow `cycle.hours` every frame, so a note that says something else of them is not listened to. A note the game wrote agrees with its own time of day, and nothing is printed.

`--note` and `--scene` do not go together, since a note names its own scene.

`--still` makes time stand still: the scene's clock stays where the note has it, and the time of day does not move on. Without it a scene with a day and a night has moved on by the time a picture is taken a few seconds after starting. With it, two pictures taken seconds apart are the same but for the debug panel's own numbers. The camera can still be moved.

## One list, read both ways

A note has about ninety settings. Writing one function to save them and another to load them would mean two lists that have to agree, and a setting added to one and forgotten in the other would be lost without anyone noticing.

So there is one list, `each_setting` in `src/demo/note.cpp`. It is a function template that takes an `io` and calls it once for each setting, with the setting's name and the setting itself:

```cpp
io("camera.position", note.camera_position);
io("cycle.hours", note.cycle->hours);
```

`io` is one of two small types. A `Writer` puts each setting into the file's values. A `Reader` fills each setting from them, if they name it. Each has one `operator()` for every kind of setting (a number, a yes or no, three numbers, a piece of text), and the compiler picks the right one from the setting's type.

## A setting that is forgotten

The list is still written by hand, so a dial added to, say, `gfx::Moon` would be missing from every note until someone added it to the list. C++26's static reflection could write the list from the type, but the compilers this project builds with do not all have it yet.

Until then there is a tripwire at the top of `note.cpp`. Each of those types is nothing but floats, so its size counts its settings:

```cpp
static_assert(floats_in<gfx::Moon> == 15);
```

Adding a setting changes the size and stops the build at that line, where a comment says what to do: add it to `each_setting`, then correct the count. The sun and the display hold more than floats, so they are checked another way: each must be exactly as big as the members the list names, added up.
