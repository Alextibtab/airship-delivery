# Building and running

## Build

- CMake 4.5, Ninja, and [vcpkg](https://vcpkg.io) with `VCPKG_ROOT` pointing at it.
- **Linux:** Clang 23, a Vulkan 1.4 driver and the Vulkan validation layers.
- **Windows:** MSVC from Visual Studio 2026, from an "x64 Native Tools" command prompt. The presets are `windows-dev` and `windows-release`.

```sh
cmake --workflow --preset dev      # configure, build, run the tests (Debug)
cmake --workflow --preset release  # optimised
```

Or take a package from the [releases page](https://github.com/Alextibtab/airship-delivery/releases). The [README](https://github.com/Alextibtab/airship-delivery#building) has the rest: formatting, clang-tidy, packaging.

## Run

```sh
./build/dev/app/airship-delivery --scene all-together
```

| Option | |
|---|---|
| `--scene <name>` | Start in that test scene: `sunlight`, `day-and-night` or `all-together` ([what each is for](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/scenes.md)) |
| `--list-scenes` | Print the scenes' names and stop |
| `--note <file>` | Start from a saved note or play a recording; `--still` stops time |
| `--save-frames <folder>` | Write every frame drawn as a PNG |
| `--no-smooth-edges` | Start with smooth edges off |
| `--frames <count>` | Stop after that many frames |
| `--headless` | No window and no drawing |

The rest are for the tests; the game prints them all when given an option it does not know.

## Keys

| | |
|---|---|
| Right mouse button held | Look |
| W, A, S, D | Move |
| Q; E or Space | Down; up |
| Left Shift | Faster |
| F | Fly the airship, in `all-together`; F again gives the keys back to the camera |
| G | Drop a crate from the airship into the sea, in `all-together` |
| Escape | Quit |

Flying the airship: W and S move the throttle, which stays where it is left; A and D turn; Q and E go down and up; Left Shift is four times the speed. The camera follows, and the right mouse button carries it round the airship.

## The debug panel

![Three of the debug panel's pages](https://raw.githubusercontent.com/Alextibtab/airship-delivery/main/docs/images/debug-panel-pages.png)

The scene is picked at the top; the pages are down the left, and a page with nothing to do in the scene shown is fainter. Nothing a dial changes is kept when the game closes, unless a note is saved ([the panel](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/ui.md)).
