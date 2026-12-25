#!/usr/bin/env python3
"""Says whether the sea's fine pattern in one frame lands on itself in the next, or on its own gaps.

    python3 flips.py FOLDER [--first 43] [--bands] [--odd-from OTHER]

FOLDER holds frames written by `airship-delivery --save-frames`, 3840 by 2160, with the sea
filling the lower half of the picture as it does in the owner's recording.

With --odd-from, the odd-numbered frames are taken from OTHER, a second playback of the same
frames. That is for a trial whose noise is the same in every frame of one playback: two
playbacks with different noise, taken turn about, stand in for noise that changes each frame.

What is measured, between frame FIRST and the one after it:

  the match   Take away each pixel's surroundings (the average of the 15 rows around it), so
              that only the fine pattern is left: light where the pixel is a little lighter
              than its surroundings and dark where it is a little darker. Multiply the two
              frames' patterns together pixel by pixel and scale the sum so that a pattern
              laid over itself gives +1. Then 0 is two patterns that have nothing to do with
              each other, and -1 is one laid exactly over the other's gaps: every light stripe
              where a dark one was. It is worked out for bands of 40 rows down the picture.

  on its gaps The same two patterns multiplied together and averaged, but not scaled, and
              then the root of how far below zero that is: how much of the pattern landed on
              its own gaps, in steps of the screen's 255. The match says which way the pattern
              fell and this says how much of it there was to fall. It is the one to read when
              a remedy is tried: a fade can shrink the pattern and leave what remains still
              landing on its gaps, and noise that differs between the two frames pulls the
              match towards 0 whatever lies under it, and leaves this where it was.

  sideways    The same as the match, but with the surroundings taken along the row (31 pixels) and not
              down it. The steps between one 8-bit colour and the next run level across the
              picture and are the same all along a row, so this leaves them out and keeps
              only what the waves and ripples draw.

  what is left of the pattern when frames are added up
              The eye does not see 240 frames a second one by one: it adds neighbours
              together. The size of the pattern (how far a pixel is from its surroundings,
              root mean square, in steps of the screen's 255) in one frame, in two added
              and halved, and in four.

  clean steps How often a run of 64 pixels along a row is, all of it together, more than half
              a step of the 255 lighter or darker than the run above it: an edge between two
              8-bit colours lying bare.

It needs numpy and Pillow.
"""
import argparse, os
import numpy as np
from PIL import Image

TOP, BOTTOM = 900, 2160          # the rows looked at: from just above the horizon to the foot
LEFT, RIGHT = 1400, 3320         # and the columns: clear of the cloud on the left
BAND = 40

def grey(folder, i):
    im = Image.open(os.path.join(folder, f"frame-{i:05d}.png")).convert("L")
    if im.size != (3840, 2160):
        raise SystemExit(f"{folder}: frames must be 3840 by 2160, not {im.size[0]} by {im.size[1]}")
    return np.asarray(im).astype(np.float64)[TOP:BOTTOM, LEFT:RIGHT]

def colour(folder, i):
    return np.asarray(Image.open(os.path.join(folder, f"frame-{i:05d}.png")).convert("RGB")).astype(np.float64)

def surroundings(a, n, axis):
    """The average of the n pixels around each one, along one direction."""
    pad = [(0, 0), (0, 0)]; pad[axis] = (n // 2, n // 2)
    c = np.cumsum(np.pad(a, pad, mode="edge"), axis=axis)
    c = np.concatenate([np.zeros_like(np.take(c, [0], axis=axis)), c], axis=axis)
    size = a.shape[axis]
    return (np.take(c, range(n, n + size), axis=axis) - np.take(c, range(0, size), axis=axis)) / n

def up_and_down(a): return a - surroundings(a, 15, 0)
def sideways(a): return a - surroundings(a, 31, 1)

def match(a, b):
    out = []
    for y in range(0, a.shape[0] - BAND + 1, BAND):
        p, q = a[y:y + BAND], b[y:y + BAND]
        out.append(float((p * q).sum() / np.sqrt((p * p).sum() * (q * q).sum() + 1e-12)))
    return np.array(out)

def overlap(a, b):
    """The two patterns multiplied together and averaged, band by band, in steps of 255 squared.

    Unlike `match` it is not scaled, so it says how much pattern there is as well as which way
    it fell: above zero it landed on itself, below zero on its own gaps. Noise that differs
    between the two frames leaves it where it was, on average, which is not true of `match`:
    noise makes any two frames look less alike, whatever lies under it."""
    return np.array([float((a[y:y + BAND] * b[y:y + BAND]).mean()) for y in range(0, a.shape[0] - BAND + 1, BAND)])

def on_gaps(values):
    """An overlap as a strength in steps of 255: the root of how far below zero it is."""
    return float(np.sqrt(max(-float(np.mean(values)), 0.0)))

def which(folder, other, i):
    """The folder frame i is read from: the other playback for odd frames, if there is one."""
    return other if other and i % 2 else folder

def measure(folder, first, other=None):
    a, b = grey(which(folder, other, first), first), grey(which(folder, other, first + 1), first + 1)
    down = match(up_and_down(a), up_and_down(b))
    side = match(sideways(a), sideways(b))
    size = [float(up_and_down(b)[y:y + BAND].std()) for y in range(0, b.shape[0] - BAND + 1, BAND)]
    return {"rows": [TOP + y for y in range(0, b.shape[0] - BAND + 1, BAND)],
            "match": down.tolist(), "sideways": side.tolist(), "size": size,
            "overlap": overlap(up_and_down(a), up_and_down(b)).tolist()}

SEA = slice(5, 30)                # the bands from row 1100 to row 2100: open sea in every frame

def added(folder, last, other=None, box=(2200, 1120, 2800, 1420)):
    """The pattern's size in a piece of the far sea: in frame `last`, in it and the one before
    added, and in the four that end with it."""
    x0, y0, x1, y1 = box
    def piece(i):
        a = colour(which(folder, other, i), i)[y0 - 41:y1 + 41, x0:x1]
        return (a - surroundings(a.reshape(a.shape[0], -1), 41, 0).reshape(a.shape))[41:-41]
    f = [piece(last - 3 + k) for k in range(4)]
    return float(f[3].std()), float(((f[2] + f[3]) / 2).std()), float((sum(f) / 4).std())

def clean_steps(folder, i, rows=(1000, 1250), run=64):
    a = colour(folder, i)[rows[0]:rows[1], LEFT:RIGHT]
    n = a.shape[1] // run
    means = a[:, :n * run].reshape(a.shape[0], n, run, 3).mean(axis=2)
    return float((np.abs(np.diff(means, axis=0)) > 0.5).mean() * 100)

def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("folder")
    ap.add_argument("--first", type=int, default=43, help="the first of the two frames (default 43)")
    ap.add_argument("--bands", action="store_true", help="print every band of 40 rows, not only the summary")
    ap.add_argument("--odd-from", metavar="OTHER", help="a second playback, to take the odd-numbered frames from")
    args = ap.parse_args()
    m = measure(args.folder, args.first, args.odd_from)
    if args.bands:
        print("rows       match  sideways  size  overlap")
        for r, d, s, z, o in zip(m["rows"], m["match"], m["sideways"], m["size"], m["overlap"]):
            print(f"{r:4d}-{r + BAND:<4d}  {d:+.2f}    {s:+.2f}    {z:.2f}  {o:+.4f}")
    down = np.array(m["match"])[SEA]
    print(f"match between frame {args.first} and the next, rows 1100 to 2100: "
          f"{down.mean():+.2f} on average, {down.min():+.2f} in the worst band")
    over = np.array(m["overlap"])[SEA]
    print(f"how much of the pattern lands on its own gaps: {on_gaps(over):.2f} steps of 255 over those rows, "
          f"{on_gaps(over.min()):.2f} in the worst band")
    one, two, four = added(args.folder, args.first + 1, args.odd_from)
    print(f"the pattern in a piece of the far sea: {one:.2f} steps of 255 in one frame, "
          f"{100 * two / one:.0f}% of that with two frames added, {100 * four / one:.0f}% with four")
    print(f"clean one-step edges in the far sea: {clean_steps(args.folder, args.first + 1):.1f}% of runs")

if __name__ == "__main__":
    main()
