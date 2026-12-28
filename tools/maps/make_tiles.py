# /// script
# requires-python = ">=3.10"
# dependencies = ["osmium>=4", "pillow>=10.1", "shapely>=2.1", "numpy>=1.24"]
# ///
"""Render an offline SD map from a local OpenStreetMap extract."""

import argparse
import contextlib
import datetime
import math
import sqlite3
import sys
import time
from pathlib import Path

from tiles import LIMIT, SIZE, tile_box

ATTRIBUTION = "Map data (c) OpenStreetMap contributors, ODbL"
KEYS = ("west", "south", "east", "north")


def bounds(value):
    try:
        w, s, e, n = map(float, value.split(","))
        if -180 <= w < e <= 180 and -LIMIT <= s < n <= LIMIT:
            return w, s, e, n
    except ValueError:
        pass
    raise argparse.ArgumentTypeError(
        "Use W,S,E,N in degrees, west < east and south < north (longitude ±180, latitude ±85.05112878)"
    )


def zooms(value):
    try:
        low, _, high = value.partition("-")
        first, last = int(low), int(high or low)
        if 0 <= first <= last <= 22:
            return range(first, last + 1)
    except ValueError:
        pass
    raise argparse.ArgumentTypeError("Use e.g. 12 or 10-15 (allowed range 0-22)")


def metadata(args, path):
    name, box = args.name.strip(), args.bbox
    first, last = args.zoom[0], args.zoom[-1]
    if not name or len(name.splitlines()) != 1 or "\0" in name:
        raise ValueError("Give the map a one-line name")
    if path.exists():
        old = dict(line.split("=", 1) for line in path.read_text(encoding="utf-8").splitlines())
        try:
            if name not in old["name"].split(" + "):
                name = old["name"] + " + " + name
            else:
                name = old["name"]
            box = [op(float(old[key]), val) for op, key, val in zip((min, min, max, max), KEYS, box)]
            first, last = min(first, int(old["minzoom"])), max(last, int(old["maxzoom"]))
        except (KeyError, ValueError) as exc:
            raise ValueError(f"Cannot merge incomplete {path}") from exc
    info = dict(
        name=name,
        **dict(zip(KEYS, box)),
        minzoom=first,
        maxzoom=last,
        made=datetime.date.today(),
        attribution=ATTRIBUTION,
    )
    return "".join(f"{k}={v}\n" for k, v in info.items())


def estimate(root, boxes, max_mb):
    count = sum((r - l) * (b - t) for l, t, r, b in boxes.values())
    total = count * SIZE
    if root.exists():
        for path in root.glob("*/*/*.t4"):
            z, x, y = int(path.parent.parent.name), int(path.parent.name), int(path.stem)
            l, t, r, b = boxes.get(z, (0, 0, 0, 0))
            if not (l <= x < r and t <= y < b):
                total += path.stat().st_size
    print(
        f"{count:,} requested tiles, at most {total:,} tile bytes "
        f"({total / 1e6:.2f} MB including existing coverage)",
        flush=True,
    )
    if total > max_mb * 1e6:
        raise ValueError(
            f"Estimate exceeds --max-mb {max_mb:g}. Reduce the box or maximum "
            "zoom, or increase --max-mb if the card has room."
        )


def build(args):
    root = args.out / "maps"
    boxes = {z: tile_box(args.bbox, z) for z in args.zoom}
    estimate(root, boxes, args.max_mb)
    if args.estimate:
        return
    if args.extract is None or not args.extract.is_file():
        raise ValueError("Provide a local .osm.pbf or .osm file")
    info_path = root / "info.txt"
    info = metadata(args, info_path)
    from coast import background, sea_faces
    from features import index_extract
    from render import render

    # Include complete border tiles, plus room for labels anchored just outside.
    extent = tuple(
        op((box[i] + sign) / (1 << z) for z, box in boxes.items())
        for i, (op, sign) in enumerate(((min, -1), (min, -1), (max, 1), (max, 1)))
    )
    start = time.monotonic()
    print("Indexing the extract...", flush=True)
    with contextlib.closing(sqlite3.connect("")) as db:
        coasts = index_extract(db, args.extract, extent, args.zoom[-1])
        water, base = [], 0
        if coasts:
            water = list(sea_faces(coasts, extent))
            del coasts
        else:
            base = background(args.bbox, args.background)
            print(
                f"No coastline in extract. Using {('land', 'sea')[base]} as the background "
                "(--background land or sea to override)."
            )
        total = sum(render(db, root, z, box, water, base) for z, box in boxes.items())
    temp = info_path.with_suffix(".txt.tmp")
    temp.write_text(info, encoding="utf-8", newline="\n")
    temp.replace(info_path)
    print(f"Wrote {total:,} tile bytes in {time.monotonic() - start:.1f}s to {root}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("extract", type=Path, nargs="?", help="Local .osm.pbf or .osm file")
    parser.add_argument("--bbox", required=True, type=bounds, metavar="W,S,E,N")
    parser.add_argument("--zoom", type=zooms, default="10-15", metavar="MIN-MAX")
    parser.add_argument("--name", default="Offline map")
    parser.add_argument("--out", type=Path, default=Path("."))
    parser.add_argument("--estimate", action="store_true", help="Check size only. No extract needed.")
    parser.add_argument("--max-mb", type=float, default=2000, help="Tile byte limit in decimal MB")
    parser.add_argument(
        "--background",
        choices=("auto", "land", "sea"),
        default="auto",
        help="Base if the extract contains no coastline",
    )
    argv = sys.argv[1:]
    # argparse mistakes a comma-separated list beginning with a minus for a flag.
    if "--bbox" in argv:
        i = argv.index("--bbox")
        if i + 1 < len(argv) and argv[i + 1].startswith("-"):
            argv[i : i + 2] = ["--bbox=" + argv[i + 1]]
    args = parser.parse_args(argv)
    if not math.isfinite(args.max_mb) or args.max_mb <= 0:
        parser.error("--max-mb must be positive")
    try:
        build(args)
    except (ValueError, RuntimeError, OSError, sqlite3.Error) as exc:
        parser.error(str(exc))
    except ModuleNotFoundError as exc:
        parser.error(f"{exc}. Install osmium pillow shapely numpy or use uv run make_tiles.py")


if __name__ == "__main__":
    main()
