# Notes of a view

When something on screen looks wrong, a picture is not enough to fix it: the same thing has to be seen again, from the same place, with the same settings. A note (`demo::Note`, `src/demo/note.cppm`) is everything needed for that, in a text file: a title and description, the scene's name, the camera, how long the scene had been shown, and every setting the debug panel can change. It does not keep the airship: where it has been flown to, or its throttle. Taking a note up gives the keys back to the camera and stops the airship's engines.

```
title = The shadow under the gondola
description = Steps along its edge.\nWorse as the sun gets low.
scene = day-and-night
camera.position = 14 9 16
camera.orientation = 0.9238795 -0.1 0.3826834 0
time.seconds = 40
cycle.hours = 18.6
...
```

The names are the fields' names in the code, and so are the units: radians, linear colours, a quaternion as w, x, y, z.

## Saving one

The panel's last page, "Note", has a title, a description and "Save note". It writes to the folder the game keeps for its user (`platform::user_directory`): `~/.local/share/airship-delivery/notes` on Linux, `AppData\Roaming\airship-delivery\notes` on Windows. That is the same folder whichever copy of the game is run, so a note saved from one checkout is found from another. "Copy path" puts the file's path on the clipboard.

The file is named for when it was saved, in UTC, and its title, and is never written over. It starts with comment lines: when, the window's size, the GPU.

![The Note page after a note has been saved](../images/debug-panel-note.png)

## The picture beside it

Saving a note also writes the frame as a PNG with the same name, without the debug panel in it. The renderer keeps a frame as a picture when asked (`gfx::Capture`, `Renderer::capture_next_frame`):

1. The last pass is drawn a second time, into an image of the capture's own. Not read from the window's image: that has the panel over it, and a window's images need not allow copying.
2. That image is copied into a buffer the CPU can read.
3. For this one frame the renderer waits for the GPU to finish (its fence) before reading. An ordinary frame never waits like that.
4. A window's images usually keep blue first in each pixel and a file red first, so the bytes are reordered on the way out.

Where the window's format cannot be kept (ten bits a colour, or HDR), the note is saved without a picture.

## Starting from a note

```sh
airship-delivery --note <file> [--still] [--save-frames <folder>] [--frames <count>]
```

`--note` starts in the note's scene with the camera and every setting as the note has them. A setting the file does not name stays as the scene has it, so a note can be a few lines written by hand. `--note` and `--scene` do not go together.

What could not be applied is printed:

- A value the renderer would refuse (a field of view of 0, a clock at `nan`). The limits stand beside the settings in `each_setting`.
- A name this version has no setting for. A few names that were removed are passed over without a word, because old notes have them (`settings_gone` in `src/demo/note.cpp`).
- A setting the time of day decides. In a scene with a day and a night, `sun.towards`, `moon.towards` and `display.exposure_stops` follow `cycle.hours`.

`--still` makes time stand still, so that two pictures taken seconds apart are the same. `--save-frames` writes every frame drawn as `frame-00000.png` and so on; every frame then waits for the GPU, so the game runs slower. Together they give a run of frames of the noted moment, which is how a shimmer or a crawling edge is measured.

## A view in motion

Some things only show while the picture moves. On the Note page, "Record" keeps a note of every frame until "Stop", and "Save recording" writes them. A recording stops by itself at 7200 frames, and picking another scene drops it.

The file is a note's file with more after it: the first frame whole, then for each later frame a line of dashes with its number and only the settings that differ, about 300 bytes a frame.

```
--- frame 2
camera.position = -2.0961015 2.2 -8.914301
time.seconds = 19.108932
cycle.hours = 23.143518
```

It holds no pictures and not how long each frame took.

`--note <file>` plays a recording: each frame drawn is the next frame of the file, and after the last it starts again. A frame is shown for as long as a frame takes to draw, so at another frame rate it runs faster or slower, but every frame is the same picture. `--still` holds its first frame.

Played frames are in the same place as recorded ones but not the same pixels: smooth edges shift the picture by part of a pixel each frame in a repeating pattern, and a playing does not start at the same point in it. Two playings of one file match byte for byte.

## One list, read both ways

A note has about ninety settings. Two functions, one to save and one to load, would be two lists that have to agree. So there is one, `each_setting` in `src/demo/note.cpp`: a function template that calls its `io` once for each setting.

```cpp
io("camera.position", note.camera_position);
io("cycle.hours", note.cycle->hours);
```

`io` is a `Writer` or a `Reader`, each with an `operator()` for every kind of setting.

The list is still written by hand, so a new dial would be missing from every note. Static reflection could write it, but the compilers here do not all have it. Until then there is a tripwire at the top of `note.cpp`: types that are nothing but floats are counted by size,

```cpp
static_assert(floats_in<gfx::Moon> == 15);
```

so adding a setting stops the build at a line whose comment says what to do.
