#!/usr/bin/env python3
"""How far a frame's clouds are from a careful drawing of the same frame.

Three pictures of one frame are needed: the frame as the game draws it, the same frame
drawn carefully (the cloud walk given eight times the steps, each an eighth as long), and
the same frame with no clouds. A pixel is cloud where both of the first two differ from
the third. The frame and the careful drawing are subtracted; the smooth part of the
difference (its average over 31 by 31 pixels) is taken away, so that a cloud that is a
little lighter or darker all over does not count; and what is left is averaged over the
cloud pixels. The answer is in percent of full brightness, and is called grain here.

  grain.py still <clear.png> <careful.png> <frame.png>...
  grain.py recording <frames> <careful frames> <clear frames> [--other <frames>]... [--every 3] [--jobs 4]

`recording` prints one line for each frame looked at: its number, the cloud pixels, and
for the frames and then each --other folder of frames the grain and the whole difference
(the same without the smooth part taken away). It ends with the average grain of each,
on the error stream. It needs numpy and Pillow, and starts at most six workers.
"""
import argparse, os, sys
import numpy as np
from PIL import Image

WEIGHTS = np.array([0.2126, 0.7152, 0.0722], dtype=np.float32)
PANEL = (540, 690)   # of 3840 by 2160: the corner a still's debug panel covers, left out

def rgb(path):
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float32)

def box(M, r):
    n = 2 * r + 1
    for ax in (0, 1):
        pad = [(r, r) if a == ax else (0, 0) for a in (0, 1)]
        c = np.cumsum(np.insert(np.pad(M, pad, mode="edge"), 0, 0.0, axis=ax), axis=ax)
        hi = [slice(None)] * 2; lo = [slice(None)] * 2
        hi[ax] = slice(n, None); lo[ax] = slice(None, -n)
        M = (c[tuple(hi)] - c[tuple(lo)]) / n
    return M

def cloud_mask(pictures, clear, panel):
    cloud = np.ones(clear.shape[:2], dtype=bool)
    for p in pictures:
        cloud &= np.abs(p - clear).max(axis=2) > 14.0
    if panel:
        h, w = cloud.shape
        cloud[: PANEL[1] * h // 2160, : PANEL[0] * w // 3840] = False
    return cloud

def grain(frame, careful, cloud):
    D = (frame - careful) @ WEIGHTS / 255.0 * 100.0
    return float(np.abs(D - box(D, 15))[cloud].mean()), float(np.abs(D)[cloud].mean())

def one(job):
    i, folders = job
    name = f"frame-{i:05d}.png"
    frame, careful, clear, *others = [rgb(os.path.join(f, name)) for f in folders]
    cloud = cloud_mask([frame, careful] + others, clear, panel=False)
    n = int(cloud.sum())
    if n < 2000:
        return i, n, []
    return i, n, [grain(p, careful, cloud) for p in [frame] + others]

if __name__ == "__main__":
    p = argparse.ArgumentParser()
    sub = p.add_subparsers(dest="what", required=True)
    s = sub.add_parser("still"); s.add_argument("clear"); s.add_argument("careful"); s.add_argument("frames", nargs="+")
    r = sub.add_parser("recording"); r.add_argument("frames"); r.add_argument("careful"); r.add_argument("clear")
    r.add_argument("--other", action="append", default=[]); r.add_argument("--every", type=int, default=3)
    r.add_argument("--jobs", type=int, default=4)
    o = p.parse_args()
    if o.what == "still":
        clear, careful = rgb(o.clear), rgb(o.careful)
        for f in o.frames:
            frame = rgb(f)
            cloud = cloud_mask([frame, careful], clear, panel=True)
            g, whole = grain(frame, careful, cloud)
            print(f"{os.path.basename(f)},{int(cloud.sum())},{g:.4f},{whole:.4f}")
    else:
        count = len([f for f in os.listdir(o.frames) if f.endswith(".png")])
        jobs = [(i, [o.frames, o.careful, o.clear] + o.other) for i in range(0, count, o.every)]
        from multiprocessing import Pool
        with Pool(min(o.jobs, 6)) as pool:
            print("frame,cloud_pixels,grain,whole" + "".join(f",grain_{k},whole_{k}" for k in range(len(o.other))))
            settled = []   # the grain of each frame from the 60th on, once the playback's picture has settled
            for i, n, values in pool.imap(one, jobs, chunksize=4):
                print(f"{i},{n}" + "".join(f",{g:.4f},{w:.4f}" for g, w in values), flush=True)
                if i >= 60 and values:
                    settled.append([g for g, _ in values])
            if settled:
                means = np.mean(np.array(settled), axis=0)
                print("average grain from frame 60 on: " + ", ".join(f"{m:.2f}" for m in means), file=sys.stderr)
