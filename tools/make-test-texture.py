#!/usr/bin/env python3
"""Writes assets/textures/uv-checker.png, the texture used to test texturing.

A grey checkerboard, 256 pixels square with 32-pixel cells, whose four corner
cells are coloured so that a flipped or rotated texture is obvious at a glance:

    red    . . .  green
     .              .
    blue   . . .  yellow

Run it from anywhere; it needs only Python's standard library:

    tools/make-test-texture.py
"""

import pathlib
import struct
import zlib

SIZE = 256
CELL = 32
CELLS = SIZE // CELL

LIGHT = (200, 200, 200)
DARK = (90, 90, 90)
CORNERS = {
    (0, 0): (230, 60, 60),  # top left: red
    (CELLS - 1, 0): (60, 200, 80),  # top right: green
    (0, CELLS - 1): (60, 90, 230),  # bottom left: blue
    (CELLS - 1, CELLS - 1): (240, 210, 60),  # bottom right: yellow
}


def colour(x: int, y: int) -> tuple[int, int, int]:
    cell = (x // CELL, y // CELL)
    if cell in CORNERS:
        return CORNERS[cell]
    return LIGHT if (cell[0] + cell[1]) % 2 == 0 else DARK


def chunk(kind: bytes, data: bytes) -> bytes:
    """One PNG chunk: length, type, data, and a checksum of the type and data."""
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def main() -> None:
    rows = bytearray()
    for y in range(SIZE):
        rows.append(0)  # Each row starts with its filter type; 0 is "none".
        for x in range(SIZE):
            rows.extend(colour(x, y))

    # 8 bits per channel, colour type 2 (red, green, blue with no alpha).
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(bytes(rows), 9))
        + chunk(b"IEND", b"")
    )

    output = pathlib.Path(__file__).resolve().parent.parent / "assets/textures/uv-checker.png"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(png)
    print(f"wrote {output} ({len(png)} bytes)")


if __name__ == "__main__":
    main()
