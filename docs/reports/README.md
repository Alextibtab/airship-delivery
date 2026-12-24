# Reports

A report is a look at one fault or one question, written once and kept: what was seen, what was measured, and what it was put down to. The notes under [`docs/notes/`](../notes/) say how the game works now and are rewritten as it changes. A report is of its day and is left as it was, so that a later fix can be held up against it.

Each report is a PDF named by its date and subject. What it was made from sits in a folder of the same name: the notes and recordings saved from the game's debug panel, and whatever did the measuring.

| Date | Report | About | Where it stands |
|---|---|---|---|
| 22 December 2026 | [Shadow edges, still and moving](2026-12-22-shadow-edges.pdf) | The soft edge of a shadow is clean when nothing moves and noisy while the shadow moves. Measured frame by frame from a recording of 977 frames. | Open: [#302](https://github.com/Alextibtab/airship-delivery/issues/302). Nothing planned yet. |
| 24 December 2026 | [Stripes in the far clouds](2026-12-24-cloud-stripes.pdf) | Far clouds are covered in level stripes, and from inside the cloud layer a level line splits each one into a striped part and a falsely smooth part. The cloud walk's steps are hundreds of metres long at that distance. Measured frame by frame from a recording of 2,791 frames. | Fixed: four times the steps is how a layer of clouds now comes ([#375](https://github.com/Alextibtab/airship-delivery/issues/375)), with a dial for it on the debug panel's Clouds page. That cures it seen from below the layer and from inside it; seen from above, the stripes are halved and some remain. To see the fault as the report shows it, set the step rate to 1. |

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

## Stripes in the far clouds, 24 December 2026

In [`2026-12-24-cloud-stripes/`](2026-12-24-cloud-stripes/):

- `cloud-noise.note`, the recording as the owner saved it.
- `grain.py`, which says how far a frame's clouds are from a careful drawing of the same frame. Its opening comment says how. It needs numpy and Pillow.
- `four-times.patch`, `careful.patch` and `step-back.patch`: the three changes to `shaders/clouds.slang` that the report tried. The first is the remedy it suggests, the second is the careful drawing every number is measured against, and the third is the walk that steps back when it finds a cloud. None of them is in the game. They are written for the cloud layer as it was on the day (the branch `try/everything` at 8517f7d, which is #368 with the camera's dials).

To get the report's numbers again, play the recording four times with every frame written out: as the game was, as a careful drawing, with four times the steps, and with no clouds. Each playback writes about 18 GB of pictures at 3840 by 2160.

The patches are for `shaders/clouds.slang` as it was when the report was written. Since then the step rate is a setting of the clouds ([#378](https://github.com/Alextibtab/airship-delivery/issues/378)) and a note can say it, so the patches are no longer needed: the game as it was is a step rate of 1, `four-times.patch` is 4 and `careful.patch` is 8. The recording was saved before the setting existed and says none, so it plays at whatever the game's own is, which is 4 now.

```sh
for rate in 1 8 4; do
  sed "s/^clouds.glow = .*/&\nclouds.step_rate = $rate/" cloud-noise.note > rate-$rate.note
done
airship-delivery --note rate-1.note --save-frames frames --frames 2791
airship-delivery --note rate-8.note --save-frames careful --frames 2791
airship-delivery --note rate-4.note --save-frames four --frames 2791

sed 's/^clouds.cover = 0.4$/clouds.cover = 0/' cloud-noise.note > clear.note
airship-delivery --note clear.note --save-frames clear --frames 2791

python3 grain.py recording frames careful clear --other four
```

The last line it prints should be `average grain from frame 60 on: 0.70, 0.06`: the game's drawing, then four times the steps. It looks at every third frame with four workers; `--every` and `--jobs` change that.

The stills were made from the recording's last frame with one line of the note changed (the height in `camera.position`, `display.smooth_edges`, `display.cloud_detail`, `clouds.cover`), each played with `--still` and captured as a picture of the window, so the debug panel is in a corner of them; `grain.py still clear.png careful.png frame.png` leaves that corner out. A still catches whichever frame of the walk's speckle the capture lands on, so two careful captures of one view differ by about 0.12 and a still's number repeats to about a tenth.

The cloud pass's times are the "Clouds" row of the debug panel's pass-by-pass list, the least of nine readings each.
