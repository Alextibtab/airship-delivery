#!/usr/bin/env python3
"""Writes a recording of a straight climb from the first frame of a saved recording.

  climb.py cloud-jittering.note climb.note [--speed 200] [--frames 120] [--smooth-edges-off]

The camera keeps the recording's place and heading and rises at the given speed, in metres a
second, at 240 frames a second. Play the result with the game's --note switch.
"""
import sys

def main():
    source, out = sys.argv[1], sys.argv[2]
    def value(flag, default):
        return float(sys.argv[sys.argv.index(flag) + 1]) if flag in sys.argv else default
    speed, frames = value("--speed", 200.0), int(value("--frames", 120))
    head = open(source).read().split("\n# The ")[0]
    first = head.split("\n")[0]
    head = head.replace(first, f"# A recording of a view in motion: {frames} frames over {frames / 240:.1f} seconds "
                               "(docs/notes/view-notes.md). Play it with --note.")
    if "--smooth-edges-off" in sys.argv:
        head = head.replace("display.smooth_edges = yes", "display.smooth_edges = no")
    place = next(line for line in head.split("\n") if line.startswith("camera.position"))
    x, y, z = (float(v) for v in place.split("=")[1].split())
    clock = float(next(line for line in head.split("\n") if line.startswith("time.seconds")).split("=")[1])
    lines = [head, "", f"# The {frames - 1} frames after the first. Under each line of dashes are the settings "
                       "that differ from the frame before."]
    for frame in range(2, frames + 1):
        clock += 1 / 240
        y += speed / 240
        lines += [f"--- frame {frame}", f"time.seconds = {clock:.5f}", f"camera.position = {x:.5f} {y:.4f} {z:.4f}"]
    open(out, "w").write("\n".join(lines) + "\n")

if __name__ == "__main__":
    main()
