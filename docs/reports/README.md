# Reports

A report is a look at one fault or one question, written once and kept: what was seen, what was measured, and what it was put down to. The notes under [`docs/notes/`](../notes/) say how the game works now and are rewritten as it changes. A report is of its day and is left as it was, so that a later fix can be held up against it.

Each report is a PDF named by its date and subject. What it was made from sits in a folder of the same name: the notes and recordings saved from the game's debug panel, and whatever did the measuring.

| Date | Report | About | Where it stands |
|---|---|---|---|
| 22 December 2026 | [Shadow edges, still and moving](2026-12-22-shadow-edges.pdf) | The soft edge of a shadow is clean when nothing moves and noisy while the shadow moves. Measured frame by frame from a recording of 977 frames. | Open: [#302](https://github.com/Alextibtab/airship-delivery/issues/302). Nothing planned yet. |
| 24 December 2026 | [Stripes in the far clouds](2026-12-24-cloud-stripes.pdf) | Far clouds are covered in level stripes, and from inside the cloud layer a level line splits each one into a striped part and a falsely smooth part. The cloud walk's steps are hundreds of metres long at that distance. Measured frame by frame from a recording of 2,791 frames. | Fixed: four times the steps is how a layer of clouds now comes ([#375](https://github.com/Alextibtab/airship-delivery/issues/375)), with a dial for it on the debug panel's Clouds page. That cures it seen from below the layer and from inside it; seen from above, the stripes are halved and some remain. To see the fault as the report shows it, set the step rate to 1. |
| 24 December 2026 | [Clouds that shake when the camera is high](2026-12-24-cloud-shake.pdf) | With the camera standing still 5,378 m up, the whole cloud picture sits up to 10 pixels higher or lower from one frame to the next, and every frame's far clouds are drawn in level slabs. The line of sight is worked out by taking the camera's place from a point 20 cm in front of it, and at that height the numbers have lost the digits that matter. The sky does the same sum and draws a square sun. Measured from a recording of 470 frames. | Fixed ([#381](https://github.com/Alextibtab/airship-delivery/issues/381)): the sky, the clouds and the haze now find a pixel's line of sight without the camera's place in the sum, which is the tidier form of the cure the report suggests ([maths.md](../notes/maths.md), "Far from the middle of the world"). To see the fault as the report shows it, build `main` as it was when the report went in, at 76b68ff. |
| 25 December 2026 | [Bands on the sea when the camera tilts](2026-12-25-sea-bands.pdf) | Tilting the camera from 1,374 m up brings level bands onto the sea. No frame has them in it: the sea is drawn with faint level stripes 5 to 10 rows apart (the crests of the smallest waves and ripples still drawn and, fainter, the edges between one 8-bit colour and the next), and each report of the mouse moves the picture about half that, so the stripes of one frame land on the gaps of the last. Measured from a recording of 1,926 frames. It also times the earlier far-sea fix ([#402](https://github.com/Alextibtab/airship-delivery/issues/402)), which cured a different fault and costs nothing measurable. | Open: [#426](https://github.com/Alextibtab/airship-delivery/issues/426). The report tries three remedies in scratch shaders: wave trains and ripples faded sooner, and noise before the picture is rounded to 8 bits. Measured, and not yet seen moving by the owner. |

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

## Clouds that shake when the camera is high, 24 December 2026

In [`2026-12-24-cloud-shake/`](2026-12-24-cloud-shake/):

- `cloud-jittering.note`, the recording as the owner saved it. The camera does not move in it.
- `moves.py`, which says how many pixels up or down a part of the picture sits in each frame, against one frame of the same run. Its opening comment says how. It needs numpy and Pillow.
- `model.py`, which does the game's sums for a pixel's line of sight again, in 32-bit numbers and in 64-bit, and says how far apart they land. It needs numpy.
- `far-point.patch`, the change the report tried: one number in `shaders/clouds.slang` and the same number in `shaders/sky.slang`. It is not in the game, which was cured another way since (the row above), and it no longer applies to the shaders as they are. It is written for them as they were on the day (`main` at 0c36fdf, and it still applies at 76b68ff). The playbacks themselves were made from the branch of #380 at b2189c0, which is that `main` with the step rate's default made 4, as the recording asks for itself; the shaders are the same in both.
- `climb.py`, which writes a recording of a straight climb from the first frame of another.

To get the report's numbers again, play the recording with every frame written out and measure the frames. The pictures were 3840 by 2160, and the report's numbers are in those pixels. A playback of all 470 frames writes about 3 GB.

```sh
airship-delivery --note cloud-jittering.note --save-frames frames --frames 470
python3 moves.py frames frames.csv
```

It should say the far part has a swing of 10 px, the middle 8 and the near 8. It looks at 160 frames from the 64th on, with four workers; `--first`, `--count` and `--jobs` change that. It searches 24 pixels each way and says so if any frame's best move is at that limit, which would make the swing it prints too small. None of the report's runs reached it: the furthest were 23 pixels (a climb) and 22 (the place 40 km out).

The other playbacks are the same file with one line changed, each played the same way:

```sh
sed 's/^display.smooth_edges = yes/display.smooth_edges = no/' cloud-jittering.note > smooth-off.note
sed 's/^clouds.step_rate = 4/clouds.step_rate = 8/' cloud-jittering.note > rate-8.note
sed 's/^display.cloud_detail = half/display.cloud_detail = full/' cloud-jittering.note > full.note
sed 's/^smoothing.spread = 4/smoothing.spread = 40/' cloud-jittering.note > loose.note
sed 's/^camera.position = .*/camera.position = -267.23932 12000 -1684.3765/' cloud-jittering.note > high.note
sed 's/^camera.position = .*/camera.position = 40000 5378.4863 -1684.3765/' cloud-jittering.note > far-out.note
```

The heights and the place far out were played for 64 frames and measured with `--first 16 --count 48 --busiest`, which looks at whichever part of the view has the most cloud edge in it. The remedy's numbers are the same playbacks from a build with `far-point.patch` applied.

The climb is a recording written from the owner's, played with smooth edges off:

```sh
python3 climb.py cloud-jittering.note climb.note --smooth-edges-off
airship-delivery --note climb.note --save-frames climb --frames 120
python3 moves.py climb climb.csv --first 8 --count 104 --busiest
```

`python3 model.py` prints the table on the report's fifth page. Its eight answers are not the game's eight, only the same size, for two reasons. It turns the matrix inside out in a plain order of its own, where the game uses glm's, and the order changes the rounding: `python3 model.py --glm-order` follows glm's sum for sum and gives a swing of 12.5 pixels where the table has 8.9 (the playback measured 8 to 10). And a graphics card rounds the shader's part of the sums in its own way.

The sun's pictures are the recording's first frame with `camera.orientation = 0.673087 0.108866 -0.722122 0.116797`, which faces the note's `sun.towards`.

## Bands on the sea when the camera tilts, 25 December 2026

In [`2026-12-25-sea-bands/`](2026-12-25-sea-bands/):

- `sea-lines-stripes-when-moving-camera.note`, the recording as the owner saved it.
- `cut.py`, which cuts a stretch out of a recording, with settings changed or the first frame held if asked. Its opening comment says how.
- `flips.py`, which says whether the sea's fine pattern in one frame lands on itself in the next or on its own gaps, and how much of it. Its opening comment says how. It needs numpy and Pillow.
- `noise.patch` and `fade.patch`: the changes the report tried, to `shaders/display.slang` and to two lines of `shaders/sea.slang` (one for the wave trains and one for the ripples). Neither is in the game.

The recording has the sea's waves in it, which are not in `main` yet: it was saved from, and every playback was made with, the branch `feat/sea-boxes` at 66e871b, and the patches are written for the shaders as they are there.

To get the report's numbers again, cut the stretch out, play it with every frame written out, and measure. The pictures were 3840 by 2160 and the numbers are in those pixels and rows. The tilt is frames 230 to 289 and the climb 1180 to 1269; the two frames compared are the 44th and 45th of each (`--first 43`, which is what `flips.py` does unasked).

```sh
python3 cut.py sea-lines-stripes-when-moving-camera.note tilt.note 230 60
mkdir tilt
airship-delivery --note tilt.note --save-frames tilt --frames 60
python3 flips.py tilt
```

It should say the match is -0.39 on average and -0.57 in the worst band, that 0.49 of a step lands on its own gaps (0.69 in the worst band), and that the far sea's pattern is 0.62 of a step in one frame, 60% of that with two frames added and 48% with four.

The other playbacks are the same stretch with something changed, each played and measured the same way:

```sh
python3 cut.py sea-lines-stripes-when-moving-camera.note rest.note 274 45 HOLD=1
python3 cut.py sea-lines-stripes-when-moving-camera.note climb.note 1180 90
python3 cut.py sea-lines-stripes-when-moving-camera.note smooth-off.note 230 60 display.smooth_edges=no
python3 cut.py sea-lines-stripes-when-moving-camera.note clouds-off.note 230 60 clouds.cover=0
python3 cut.py sea-lines-stripes-when-moving-camera.note not-moved.note 230 60 sea.moved_by_waves=no
python3 cut.py sea-lines-stripes-when-moving-camera.note plain.note 230 60 clouds.cover=0 display.smooth_edges=no sea.ripples=0 waves.steepness=0
```

`rest.note` is frame 274 held for 45 frames, the view "at rest"; play it with `--frames 45`. With smooth edges off in both (`display.smooth_edges=no` on that line too), the 45th frame of the tilt and the last frame of the view at rest are the same picture over the sea, pixel for pixel.

The remedies' numbers are the tilt played from a build with a patch applied. `fade.patch` is both fades at four times as early; for one fade alone leave the other line as it was, and for twice as early use `PATCH_SPREAD = 2.0` and `smoothstep(0.0625, 0.25, ...)`. The trial noise of `noise.patch` is the same in every frame, which makes any two frames look more alike than they would with a noise that changes. So it was played twice, the second time with 1931 added to `at` as the patch's comment says, and the two taken turn about:

```sh
python3 flips.py noise-a --odd-from noise-b
```

With both patches that should say that 0.00 of a step lands on its own gaps, and 0.04 in the worst band.

The low view is the sea scene's own (`scene = sea`, `time.seconds = 12`, played with `--still --frames 40`), and the pieces shown are columns 1000 to 2000 and rows 960 to 1560 of its last frame.

The sea pass's times are the "Sea" row of the debug panel's pass-by-pass list, averaged over 600 frames of the view held, by a scratch build that printed the average on leaving. They compare `main`'s `sea.spv` with the one from `fix/sea-far-streaks` in the same build, three runs each, turn about.
