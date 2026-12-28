# /// script
# requires-python = ">=3.10"
# ///
"""Turn a folder of tiles from make_tiles.py into one .pmap file for the SD card (layout: src/field/pack.h).

  uv run tools/maps/pack.py card/maps isle-of-wight.pmap

Copy the .pmap into a folder called maps on the card. Needs nothing beyond Python."""
import os
import struct
import sys
import zlib
from pathlib import Path

HEAD, BLOCK = 512, 4096


def squeeze(block):
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    out = c.compress(block) + c.flush()
    return out if len(out) < BLOCK else block


def pack(tiles, info, out):
    """tiles: {(z, x, y): bytes of one tile, or a function giving them}"""
    zooms = sorted({z for z, _, _ in tiles})
    if not zooms or zooms != list(range(zooms[0], zooms[-1] + 1)) or len(zooms) > 8:
        raise ValueError("Need 1 to 8 zoom levels without a gap")
    table, order = b"", []
    for z in zooms:
        xs, ys = {x for a, x, _ in tiles if a == z}, {y for a, _, y in tiles if a == z}
        x0, y0, w, h = min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1
        if len(order) + w * h > 500_000:
            raise ValueError("Over 500,000 tiles between the outermost ones: split the area")
        table += struct.pack("<IIIHH", x0, y0, len(order), w, h)
        order += [(z, x, y) for y in range(y0, y0 + h) for x in range(x0, x0 + w)]
    entries, at = [], HEAD + 4 * len(order)
    part = Path(str(out) + ".tmp")
    with open(part, "wb") as f:
        f.seek(at)
        for key in order:
            data = tiles.get(key)
            data = data() if callable(data) else data
            if data is None:
                entries.append(0)
            elif len(data) == 1 or data == data[:1] * 32768 and data[0] >> 4 == data[0] & 15:
                entries.append(0x80000000 | data[0] & 15)
            elif len(data) == 32768:
                blocks = [squeeze(data[i:i + BLOCK]) for i in range(0, 32768, BLOCK)]
                body = struct.pack("<8H", *map(len, blocks)) + b"".join(blocks)
                f.write(body)
                entries.append(at)
                at += len(body)
            else:
                raise ValueError(f"Tile {key} has {len(data)} bytes")
        if at > 0x7FFFFFFF:
            raise ValueError("Over 2 GB: split the area")
        name = info["name"].encode("ascii", "replace")[:43]
        head = struct.pack("<4sBBBxIII4i44s", b"PMAP", 1, zooms[0], zooms[-1], int(info["made"].replace("-", "")), len(order), at,
                           *(round(float(info[k]) * 1e6) for k in ("west", "south", "east", "north")), name) + table
        f.seek(0)
        f.write(head.ljust(HEAD, b"\0") + struct.pack(f"<{len(entries)}I", *entries))
        f.truncate(at)
    os.replace(part, out)
    return len(order), at


def folder(root):
    info = dict(line.split("=", 1) for line in (root / "info.txt").read_text(encoding="utf-8").splitlines())
    return {(int(p.parent.parent.name), int(p.parent.name), int(p.stem)): p.read_bytes for p in root.glob("*/*/*.t4")}, info


if __name__ == "__main__":
    if len(sys.argv) != 3 or not sys.argv[2].endswith(".pmap"):
        sys.exit(__doc__)
    count, size = pack(*folder(Path(sys.argv[1])), sys.argv[2])
    print(f"{count:,} tiles, {size / 1e6:.1f} MB")
