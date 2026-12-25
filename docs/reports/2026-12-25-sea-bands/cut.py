#!/usr/bin/env python3
"""Cuts a stretch out of a recording saved from the debug panel's Note page.

    python3 cut.py IN.note OUT.note FIRST COUNT [KEY=VALUE ...] [KEY=DROP ...] [HOLD=1]

OUT.note is a recording of COUNT frames whose first frame is frame FIRST of IN.note, with
every setting carried in as it stood at that frame.

  KEY=VALUE   gives a setting that value in every frame, for playing the same stretch with
              one thing changed: display.smooth_edges=no
  KEY=DROP    leaves a setting out, for a build that does not know it
  HOLD=1      repeats frame FIRST for every frame: the camera put there and left alone

Frames are counted from 1, as the "--- frame N" lines of a recording do.

A recording lists, for each frame after the first, only the settings that differ from the
frame before. So this reads the whole file, keeps what every setting is at every frame, and
writes the stretch out again in the same form.
"""
import re, sys

def frames_of(text):
    """Every frame of a recording as a dictionary of its settings, and the order the settings came in."""
    head, *blocks = re.split(r"^--- frame \d+\n", text, flags=re.M)
    state, order, frames = {}, [], []
    for block in [head] + blocks:
        for line in block.split("\n"):
            if " = " in line and not line.startswith("#"):
                key, value = line.split(" = ", 1)
                if key not in state: order.append(key)
                state[key] = value
        frames.append(dict(state))
    return frames, order

def main():
    if len(sys.argv) < 5: sys.exit(__doc__)
    source, out, first, count = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
    changes = dict(a.split("=", 1) for a in sys.argv[5:])
    held = changes.pop("HOLD", "0")
    if held not in ("0", "1"): sys.exit(f"HOLD is 1 to hold frame FIRST, or 0 or left out not to; it was given as '{held}'.")
    hold = held == "1"
    frames, order = frames_of(open(source).read())
    if count < 1: sys.exit(f"COUNT is how many frames to write, so at least 1; it was given as {count}.")
    if not 1 <= first <= len(frames):
        sys.exit(f"FIRST must be from 1 to {len(frames)}, the recording's last frame; it was given as {first}. "
                 "Frames are counted from 1, as the recording's '--- frame N' lines do.")
    if not hold and first + count - 1 > len(frames):
        sys.exit(f"{count} frames from frame {first} on would end at frame {first + count - 1}, past the recording's last, {len(frames)}. "
                 "Frames are counted from 1, as the recording's '--- frame N' lines do.")
    order += [key for key in changes if key not in order]      # a setting the recording does not have goes last
    chosen = [dict(frames[first - 1]) for _ in range(count)] if hold else [dict(f) for f in frames[first - 1:first - 1 + count]]
    for frame in chosen:
        frame.update(changes)
        for key in [k for k, v in frame.items() if v == "DROP"]: del frame[key]
    lines = [f"# cut from frame {first}, {count} frames"] + [f"{k} = {chosen[0][k]}" for k in order if k in chosen[0]] + [""]
    for number, (before, frame) in enumerate(zip(chosen, chosen[1:]), start=2):
        lines.append(f"--- frame {number}")
        lines += [f"{k} = {frame[k]}" for k in order if frame.get(k) != before.get(k)]
    open(out, "w").write("\n".join(lines) + "\n")
    print(len(frames), "frames in all; wrote", len(chosen))

if __name__ == "__main__":
    main()
