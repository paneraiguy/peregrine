# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow>=10.1"]
# ///
"""Decode one tile, or crop a device screen from a local map folder."""

import argparse
import math
from pathlib import Path

from PIL import Image

from tiles import LIMIT, PALETTE, read_tile, world


def device(root, lat, lon, zoom):
    if not (-LIMIT <= lat <= LIMIT and -180 <= lon <= 180 and 0 <= zoom <= 22):
        raise ValueError("Check latitude, longitude and zoom")
    x, y = world(lon, lat)
    left, top = math.floor(x * (256 << zoom)) - 120, math.floor(y * (256 << zoom)) - 67
    view = Image.new("L", (240, 135), 14)
    for i in range(left // 256, (left + 239) // 256 + 1):
        for j in range(top // 256, (top + 134) // 256 + 1):
            path = root / str(zoom) / str(i) / f"{j}.t4"
            if path.is_file():
                view.paste(read_tile(path), (i * 256 - left, j * 256 - top))
            elif i == (left + 120) // 256 and j == (top + 67) // 256:
                raise ValueError(f"No tile at the centre of this view ({path})")
    return view


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Tile file, or the maps folder for --view")
    parser.add_argument("--view", metavar="LAT,LON,ZOOM")
    parser.add_argument("--out", required=True, type=Path, help="PNG file")
    args = parser.parse_args()
    try:
        if args.view:
            lat, lon, z = args.view.split(",")
            image = device(args.source, float(lat), float(lon), int(z))
        else:
            image = read_tile(args.source)
        image.putpalette([c for rgb in PALETTE for c in rgb])
        image.convert("RGB").save(args.out, "PNG")
    except (ValueError, OSError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    main()
