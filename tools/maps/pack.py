# /// script
# requires-python = ">=3.10"
# ///
"""Turn a folder of tiles from make_tiles.py into one .pmap file for the SD card (layout: src/field/pack.h).

  uv run tools/maps/pack.py card/maps isle-of-wight.pmap --date 2026-12-31

Copy the .pmap into a folder called maps on the card. Needs nothing beyond Python."""
import argparse
from datetime import date
import hashlib
import os
import struct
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tiles", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--date", type=date.fromisoformat, required=True, metavar="YYYY-MM-DD",
                        help="Map version stored in the pack. It must increase when updating a published map.")
    parser.add_argument("--source", help="Exact extract URL and version or checksum to include in the notice")
    args = parser.parse_args()
    if args.out.suffix != ".pmap" or not 2000 <= args.date.year <= 2099:
        parser.error("Use a .pmap filename and a date from 2000 to 2099")
    try:
        tiles, info = folder(args.tiles)
        info["made"] = args.date.isoformat()
        count, size = pack(tiles, info, args.out)
        with args.out.open("rb") as image:
            sha = hashlib.sha256()
            for block in iter(lambda: image.read(1024 * 1024), b""):
                sha.update(block)
            digest = sha.hexdigest()
        notice = Path(__file__).with_name("ATTRIBUTION.txt").read_text(encoding="utf-8")
        source = f"Source extract: {args.source}\n" if args.source else ""
        args.out.with_suffix(".pmap.license.txt").write_text(
            f"{info['name']}\nMap version: {info['made']}\nSHA-256: {digest}\n{source}\n{notice}",
            encoding="utf-8", newline="\n",
        )
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"{count:,} tiles, {size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
