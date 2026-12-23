# Reports

A report is a look at one fault or one question, written once and kept: what was seen, what was measured, and what it was put down to. The notes under [`docs/notes/`](../notes/) say how the game works now and are rewritten as it changes. A report is of its day and is left as it was, so that a later fix can be held up against it.

Each report is a PDF named by its date and subject. What it was made from sits in a folder of the same name: the notes and recordings saved from the game's debug panel, and whatever did the measuring.

| Date | Report | About | Where it stands |
|---|---|---|---|
| 22 December 2026 | [Shadow edges, still and moving](2026-12-22-shadow-edges.pdf) | The soft edge of a shadow is clean when nothing moves and noisy while the shadow moves. Measured frame by frame from a recording of 977 frames. | Open: [#302](https://github.com/Alextibtab/airship-delivery/issues/302). Nothing planned yet. |

## Adding one

1. Save a note or a recording of the fault from the debug panel's Note page, with a title and a few words on what is wrong.
2. Put the PDF here and what it was made from in a folder beside it, and add a row to the table.
3. When the fault is fixed, change the last column to say so and name the pull request. Leave the report alone.

## Shadow edges, 22 December 2026

In [`2026-12-22-shadow-edges/`](2026-12-22-shadow-edges/):

- `shadow-still.note` and `shadow-noise-when-moving.note`, as the owner saved them. The second is a recording.
- `measure.py`, which finds the grey shadow in a folder of frames and prints the two numbers the report uses. It needs numpy and Pillow.

To get the report's numbers again, play each file back with the frames written out, and measure them. The pictures were 3840 by 2160; the report's numbers are in those pixels.

```sh
airship-delivery --note shadow-noise-when-moving.note --save-frames moving --frames 977
python3 measure.py moving

airship-delivery --note shadow-still.note --still --save-frames still --frames 140
python3 measure.py still --skip 40 --region 1500,900,2500,1600
```

The first should print about 0.94 px and 1.5%. The second leaves out the forty frames the picture takes to settle, and should print about 0.31 px and 0.5%.

`--note` and `--save-frames` arrive with the notes and recordings themselves ([#291](https://github.com/Alextibtab/airship-delivery/issues/291), [#297](https://github.com/Alextibtab/airship-delivery/issues/297), [#298](https://github.com/Alextibtab/airship-delivery/issues/298)); until those are merged, a build of that branch is needed. To run the game without a window on the desktop, see the `run` skill.
