"""How far up or down a part of the picture sits in each frame, against one frame of the same run.

  moves.py <frames folder> <out.csv> [--first N] [--count M] [--jobs J] [--busiest]

For three parts of the picture (far, middle and near clouds) and each frame from N on, it finds
the whole number of pixels down that best lays the frame over frame N (least mean squared
difference in brightness, searched 24 pixels each way), and the difference before and after
that move as a root mean square share of full brightness. A frame that really sits further off
than 24 pixels would be counted as 24, so it says when any frame's best move is at that limit.

With --busiest it looks at one part instead: the 800 by 320 pixels of frame N with the most
going on in them (the widest spread of brightness), for a view whose clouds are somewhere else.
"""
import sys, os, csv, numpy as np
from concurrent.futures import ProcessPoolExecutor
from PIL import Image

PARTS = {'far': (1500, 780, 2300, 1100), 'middle': (1500, 1180, 2300, 1500), 'near': (1000, 1720, 1800, 2040)}
REACH = 24

def lum(path, box):
    return np.asarray(Image.open(path).convert('RGB').crop(box), dtype=np.float32).mean(axis=2) / 255.0

def one(args):
    path, ref_path, parts = args
    row = [os.path.basename(path)]
    for box in parts.values():
        ref, frame = lum(ref_path, box), lum(path, box)
        h = ref.shape[0]
        errs = [float(((ref[REACH:h - REACH] - frame[REACH + d:h - REACH + d]) ** 2).mean()) for d in range(-REACH, REACH + 1)]
        best = int(np.argmin(errs))
        row += [best - REACH, float(np.sqrt(errs[REACH])), float(np.sqrt(errs[best]))]
    return row

def busiest(path):
    whole = np.asarray(Image.open(path).convert('RGB'), dtype=np.float32).mean(axis=2) / 255.0
    best = max(((float(whole[y:y + 320, x:x + 800].std()), (x, y, x + 800, y + 320))
                for y in range(40, whole.shape[0] - 360, 80) for x in range(0, whole.shape[1] - 800, 160)))
    return best[1]

def main():
    folder, out = sys.argv[1], sys.argv[2]
    arg = lambda k, d: int(sys.argv[sys.argv.index(k) + 1]) if k in sys.argv else d
    first, count, jobs = arg('--first', 64), arg('--count', 160), arg('--jobs', 4)
    names = sorted(n for n in os.listdir(folder) if n.endswith('.png'))[first:first + count]
    paths = [os.path.join(folder, n) for n in names]
    if '--busiest' in sys.argv:
        box = busiest(paths[0])
        PARTS.clear(); PARTS['busiest'] = box
        print('looking at', box)
    with ProcessPoolExecutor(jobs) as pool:
        rows = list(pool.map(one, [(p, paths[0], dict(PARTS)) for p in paths], chunksize=8))
    with open(out, 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['frame'] + [f'{p}_{k}' for p in PARTS for k in ('down', 'apart', 'apart_moved')])
        w.writerows(rows)
    a = np.array([r[1:] for r in rows], dtype=np.float64).reshape(len(rows), len(PARTS), 3)
    for i, p in enumerate(PARTS):
        d = a[:, i, 0]
        print(f'{p:7s} sits {d.min():+.0f} to {d.max():+.0f} px from the first frame; swing {d.max() - d.min():.0f} px; '
              f'mean step between frames {np.abs(np.diff(d)).mean():.2f} px; apart {100 * a[1:, i, 1].mean():.2f}% of full brightness')
        at_limit = int((np.abs(d) >= REACH).sum())
        if at_limit:
            print(f'{p:7s} {at_limit} frames are at the {REACH} px limit of the search: the swing is at least this')

if __name__ == '__main__':
    main()
