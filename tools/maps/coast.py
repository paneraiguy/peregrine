"""Make ocean polygons from directed OSM coastlines, before splitting into tiles."""

import itertools
import lzma
from pathlib import Path

import shapely as geo


def background(bounds, choice):
    if choice != "auto":
        return int(choice == "sea")
    west, south, east, north = bounds
    x = int((180 + (west + east) / 2) * 40)
    y = int((90 - (south + north) / 2) * 40)
    mask = Path(__file__).with_name("land.xz")
    with lzma.open(mask) as data:
        data.seek(y * 1800 + x // 8)
        land = data.read(1)[0] & (128 >> (x % 8))
    return int(not land)


def sea_faces(coasts, extent):
    # Keep coast outside the requested tiles, too. In particular, a tile
    # offshore might have no intersections on any of its four edges.
    chains = geo.line_merge(geo.MultiLineString(coasts), directed=True)
    left, top, right, bottom = geo.total_bounds([chains, geo.box(*extent)])
    pad = 1e-5
    left, top, right, bottom = left - pad, top - pad, right + pad, bottom + pad
    frame = geo.box(left, top, right, bottom)

    def extend(p):
        # Extracts often stop partway along a coast. Carry only dangling
        # ends to the frame. Don't draw a chord across an estuary or bay.
        x, y = p
        return min(
            [(left, y), (right, y), (x, top), (x, bottom)], key=lambda q: abs(x - q[0]) + abs(y - q[1])
        )

    lines = [frame.exterior]
    forward = {}
    for chain in geo.get_parts(chains):
        coords = list(chain.coords)
        if coords[0] != coords[-1]:
            coords = [extend(coords[0]), *coords, extend(coords[-1])]
        forward.update(itertools.pairwise(coords))
        lines.append(geo.LineString(coords))
    # Node the intersections with the frame. In screen coordinates Y grows
    # south, so OSM's water-on-the-right is mathematically on the LEFT.
    # orient_polygons puts the interior on the left of every ring, including
    # holes. A frame surrounding an island is identified by its inner ring.
    faces = geo.polygonize(geo.get_parts(geo.union_all(lines)))
    for face in geo.get_parts(geo.orient_polygons(faces)):
        if water_side(face, forward):
            yield face


def water_side(face, forward):
    for ring in [face.exterior, *face.interiors]:
        points = iter(ring.coords)
        a = next(points)
        for b in points:
            if forward.get(a) == b:
                return True
            if forward.get(b) == a:
                return False
            a = b
    raise ValueError("Cannot resolve coastline. Try a larger extract with complete ways.")
