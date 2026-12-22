#!/usr/bin/env python3
"""Measures the edge of a round shadow on flat ground in a folder of frames.

    measure.py <folder> [--skip N] [--region x0,y0,x1,y1] [--jobs N] [--out measures.json]

The folder holds frame-00000.png, frame-00001.png and so on, as the game's
--save-frames writes them. For each frame it finds the grey shadow, and says

- how far its edge strays from a smooth oval ("rough", in pixels), and
- how grainy its soft band is ("grain", as a share of the step from shadow to
  light).

It prints the average of each over all the frames, and with --out writes
every frame's numbers to a file. --skip leaves out the first frames, which
for a still view are the ones drawn before the picture has settled. --region
keeps the search for the shadow to one part of the picture, for a view with
more than one grey shadow in it.

It works on four frames at a time unless --jobs says otherwise. Each frame at
3840 by 2160 takes about 150 MB while it is measured, and a job for every
processor made the machine it was written on stop answering.

It needs numpy and Pillow. It was written for the report beside it and knows
only that scene's colours: dark grey on pale ground. Another scene would need
another way of finding the shadow (`shadow_box`).
"""

import argparse
import glob
import json
import multiprocessing

import numpy as np
from PIL import Image

LINES = 720  # how many lines outwards from the shadow's middle the edge is looked for on


def load(path):
    """A picture's colours, and its brightness alone."""
    rgb = np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)
    return rgb, 0.2126 * rgb[..., 0] + 0.7152 * rgb[..., 1] + 0.0722 * rgb[..., 2]


def shadow_box(rgb, brightness, region):
    """The box round the grey shadow on the ground, (x0, y0, x1, y1), or None.

    Grey is what tells the shadow measured from the others in the scene, which
    are tinted. Every fourth pixel is looked at, which is plenty to find it.
    """
    red, green, blue = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    grey = (brightness < 120) & (np.abs(green - red) < 14) & (np.abs(green - blue) < 22)
    if region:
        keep = np.zeros_like(grey)
        keep[region[1] : region[3], region[0] : region[2]] = True
        grey &= keep
    ys, xs = np.nonzero(grey[::4, ::4])
    if len(xs) < 200:
        return None
    near = (np.abs(xs - np.median(xs)) < 110) & (np.abs(ys - np.median(ys)) < 110)
    xs, ys = xs[near], ys[near]
    return int(xs.min() * 4), int(ys.min() * 4), int(xs.max() * 4 + 4), int(ys.max() * 4 + 4)


def between_pixels(picture, x, y):
    """The picture at places between its pixels, blended from the four round each."""
    x0 = np.clip(np.floor(x).astype(int), 0, picture.shape[1] - 2)
    y0 = np.clip(np.floor(y).astype(int), 0, picture.shape[0] - 2)
    fx, fy = x - x0, y - y0
    return (
        picture[y0, x0] * (1 - fx) * (1 - fy)
        + picture[y0, x0 + 1] * fx * (1 - fy)
        + picture[y0 + 1, x0] * (1 - fx) * fy
        + picture[y0 + 1, x0 + 1] * fx * fy
    )


def crossing(along_lines, level, distances):
    """How far out each line first rises through `level`, and whether it does."""
    above = along_lines >= level
    first = np.argmax(above, axis=1)
    found = above.any(axis=1) & (first > 0)
    at = np.clip(first, 1, along_lines.shape[1] - 1)
    rows = np.arange(along_lines.shape[0])
    before, after = along_lines[rows, at - 1], along_lines[rows, at]
    part = np.where(after > before, (level - before) / np.maximum(after - before, 1e-6), 0.0)
    return distances[at - 1] + part * (distances[1] - distances[0]), found


def measure(job):
    path, region = job
    rgb, brightness = load(path)
    box = shadow_box(rgb, brightness, region)
    if box is None:
        return {"frame": path}
    x0, y0, x1, y1 = box
    height, width = brightness.shape
    cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    reach = 0.5 * max(x1 - x0, y1 - y0)
    dark = float(np.median(brightness[int(cy) - 20 : int(cy) + 20, int(cx) - 20 : int(cx) + 20]))

    # The brightness along each line outwards from the middle, every half pixel.
    angles = np.linspace(0, 2 * np.pi, LINES, endpoint=False)
    distances = np.arange(0.25 * reach, 1.35 * reach, 0.5)
    xs = cx + np.outer(np.cos(angles), distances)
    ys = cy + np.outer(np.sin(angles), distances)
    in_picture = (xs > 2) & (xs < width - 3) & (ys > 2) & (ys < height - 3)
    along = between_pixels(brightness, np.clip(xs, 0, width - 1.001), np.clip(ys, 0, height - 1.001))
    light = float(np.median(along[:, -8:]))
    step = light - dark

    # Where each line is half way from shadow to light is the edge. A tenth and
    # nine tenths of the way give the soft band's width.
    half, found_half = crossing(along, dark + 0.5 * step, distances)
    tenth, found_tenth = crossing(along, dark + 0.1 * step, distances)
    most, found_most = crossing(along, dark + 0.9 * step, distances)
    good = (
        found_half
        & found_tenth
        & found_most
        & in_picture.all(axis=1)
        & (np.abs(along[:, -1] - light) < 0.12 * step)
    )
    if not good.all():
        # Something else crosses the shadow, or it runs off the picture.
        return {"frame": path, "box": box}
    px = cx + half * np.cos(angles)
    py = cy + half * np.sin(angles)

    # A smooth oval through the edge: the best fit of
    # a x^2 + b xy + c y^2 + d x + e y + f = 0, with x and y brought to about
    # one for the arithmetic. A round thing's shadow on flat ground is such a
    # curve however the camera looks at it.
    u, v = (px - cx) / reach, (py - cy) / reach
    terms = np.stack([u * u, u * v, v * v, u, v, np.ones_like(u)], axis=1)
    fit = np.linalg.svd(terms, full_matrices=False)[2][-1]
    slope = np.hypot(2 * fit[0] * u + fit[1] * v + fit[3], fit[1] * u + 2 * fit[2] * v + fit[4])
    off = terms @ fit / np.maximum(slope, 1e-9) * reach  # pixels off the oval, all the way round

    # Anything that takes more than a sixth of the way round to come and go is
    # the shadow's shape and not its edge, and is left out.
    waves = np.fft.rfft(off)
    waves[:7] = 0
    fine = np.fft.irfft(waves, n=LINES)

    # Grain: how far each pixel of the soft band is from the mean of the nine
    # round it.
    margin = 40
    top, bottom = max(y0 - margin, 1), min(y1 + margin, height - 1)
    left, right = max(x0 - margin, 1), min(x1 + margin, width - 1)
    patch = brightness[top - 1 : bottom + 1, left - 1 : right + 1]
    nine = sum(
        patch[1 + dy : patch.shape[0] - 1 + dy, 1 + dx : patch.shape[1] - 1 + dx]
        for dy in (-1, 0, 1)
        for dx in (-1, 0, 1)
    ) / 9.0
    middle = patch[1:-1, 1:-1]
    band = (middle > dark + 0.25 * step) & (middle < dark + 0.75 * step)
    return {
        "frame": path,
        "box": box,
        "rough": float(np.sqrt(np.mean(fine**2))),
        "largest_bump": float(np.abs(fine).max()),
        "band_width": float(np.median(most - tenth)),
        "grain": float(np.abs(middle - nine)[band].mean() / step),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("folder")
    parser.add_argument("--skip", type=int, default=0, help="leave out this many frames at the start")
    parser.add_argument("--region", help="x0,y0,x1,y1: look for the shadow only here")
    parser.add_argument("--jobs", type=int, default=4, help="how many frames to measure at once (4)")
    parser.add_argument("--out", help="write every frame's numbers to this file")
    options = parser.parse_args()
    region = [int(value) for value in options.region.split(",")] if options.region else None
    paths = sorted(glob.glob(f"{options.folder}/frame-*.png"))[options.skip :]
    with multiprocessing.Pool(max(1, options.jobs)) as pool:
        rows = pool.map(measure, [(path, region) for path in paths], chunksize=4)
    if options.out:
        with open(options.out, "w") as file:
            json.dump(rows, file, indent=1)
    measured = [row for row in rows if "rough" in row]
    print(f"{len(measured)} of {len(rows)} frames measured")
    if measured:
        for name, unit, times in (("rough", "px", 1), ("largest_bump", "px", 1), ("band_width", "px", 1), ("grain", "%", 100)):
            values = np.array([row[name] for row in measured]) * times
            print(f"{name:13} {values.mean():6.2f} {unit}   (from {values.min():.2f} to {values.max():.2f})")


if __name__ == "__main__":
    main()
