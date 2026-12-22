# Looking around

## The camera

| | |
|---|---|
| Hold the right mouse button and move the mouse | Look |
| W, A, S, D | Move |
| Q, E | Down, up |
| Shift | Move faster |
| Escape | Quit |

## Test scenes

The game starts in a test scene: a small world made to try one thing the renderer can do. They are not levels. Pick another from the list at the top of the debug panel, or name one when starting:

```sh
./build/dev/app/airship-delivery --scene shadows
```

`--list-scenes` prints the names. What each is for is in [`docs/notes/scenes.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/scenes.md), and the first twelve, which replay how the renderer was built up, are walked through in [`docs/notes/renderer-stages.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/renderer-stages.md).

## The debug panel

![Three of the debug panel's pages](https://raw.githubusercontent.com/Alextibtab/airship-delivery/main/docs/images/debug-panel-pages.png)

- **Across the top:** how long the last frame took, a trace of the last few seconds, and the list of scenes.
- **Down the left:** the pages. A page that has nothing to do in the scene shown is fainter.
- **The page:** the dials that belong together: the time of day, the sky, the lights, how the picture is taken, how long each pass takes on the GPU.

Nothing a dial changes is kept when the game closes. How the panel is made is in [`docs/notes/ui.md`](https://github.com/Alextibtab/airship-delivery/blob/main/docs/notes/ui.md).

## From the command line

| | |
|---|---|
| `--scene <name>` | Start in that scene |
| `--list-scenes` | Print the scenes' names and stop |
| `--no-smooth-edges` | Start with smooth edges off |
| `--frames <count>` | Stop after that many frames |
| `--headless` | No window and no drawing: start, run and stop |

The rest are for the tests; the game prints them all when given an option it does not know.
