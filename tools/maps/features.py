"""Stream OSM data into a temporary spatial index, keeping just drawable detail."""

import itertools
import marshal
import math

import osmium

from tiles import world

# Palette index and first visible zoom.
ROADS = {
    "motorway": (9, 0),
    "trunk": (8, 0),
    "primary": (8, 8),
    "secondary": (7, 10),
    "tertiary": (7, 11),
    "unclassified": (6, 12),
    "residential": (6, 13),
    "living_street": (6, 13),
    "service": (6, 15),
    "pedestrian": (5, 14),
    "bridleway": (5, 14),
    "cycleway": (5, 14),
    "path": (5, 14),
    "track": (5, 14),
    "footway": (5, 15),
    "steps": (5, 15),
}
PLACES = {
    "city": 0,
    "town": 9,
    "village": 11,
    "suburb": 12,
    "hamlet": 13,
    "neighbourhood": 14,
    "locality": 15,
}
POIS = {
    "drinking_water": "WATER",
    "spring": "SPRING",
    "hospital": "HOSP",
    "pharmacy": "MEDS",
    "police": "POLICE",
    "fire_station": "FIRE",
    "shelter": "SHELTER",
    "toilets": "WC",
    "fuel": "FUEL",
}


def line_style(tags):
    road = tags.get("highway", "").removesuffix("_link")
    if road in ROADS and tags.get("area") != "yes":
        if tags.get("service") in ("parking_aisle", "driveway") or tags.get("footway") == "sidewalk":
            return None
        return ROADS[road]
    if tags.get("railway") in ("rail", "light_rail", "narrow_gauge") and not tags.get("service"):
        return 10, 11
    if tags.get("boundary") == "administrative":
        return 11, 10
    water = tags.get("waterway")
    if water in ("river", "canal", "stream"):
        return 1, 14 if water == "stream" else 11
    return None


def fill_style(tags):
    natural, use = tags.get("natural"), tags.get("landuse")
    if tags.get("building") not in (None, "no"):
        return 4, 15
    if natural == "water" or use in ("reservoir", "basin") or tags.get("waterway") == "riverbank":
        return 1, 0
    if (
        natural == "wood"
        or use == "forest"
        or tags.get("leisure") in ("park", "nature_reserve", "garden")
    ):
        return 2, 9
    if use in ("residential", "retail", "commercial", "industrial"):
        return 3, 9
    return None


def coords(nodes):
    return [world(p.lon, p.lat) for p in nodes]


def bbox(points):
    xs, ys = zip(*points)
    return min(xs), min(ys), max(xs), max(ys)


def index_extract(db, path, extent, maxzoom):
    db.executescript("""
        PRAGMA journal_mode=OFF;
        PRAGMA synchronous=OFF;
        PRAGMA cache_size=-16384;
        CREATE VIRTUAL TABLE bounds USING rtree(id, l, r, t, b);
        CREATE TABLE shapes (layer, ink, z, rings, way);
        CREATE TABLE labels (priority, z, x, y, name);
        CREATE TABLE members (way, ink, PRIMARY KEY(way, ink)) WITHOUT ROWID;
    """)
    left, top, right, bottom = extent

    def label(priority, z, x, y, name):
        if z <= maxzoom and left <= x <= right and top <= y <= bottom:
            db.execute("INSERT INTO labels VALUES(?,?,?,?,?)", (priority, z, x, y, name))

    def shape(style, rings, way=None, line=False):
        ink, z = style
        l, t, r, b = bbox(rings[0])
        if r < left or l > right or b < top or t > bottom or z > maxzoom:
            return
        # Index each outer independently. At a lower zoom, skip patches
        # smaller than a few pixels and avoid reading their geometry.
        if not line:
            z = max(z, math.ceil(math.log2(3 / (256 * max(r - l, b - t, 1e-12)))))
            if z > maxzoom:
                return
        layer = [1, 11, 10, 5, 6, 7, 8, 9].index(ink) + 4 if line else [3, 2, 1, 4].index(ink)
        row = db.execute(
            "INSERT INTO shapes VALUES(?,?,?,?,?)", (layer, ink, z, marshal.dumps(rings), way)
        )
        db.execute("INSERT INTO bounds VALUES(?,?,?,?,?)", (row.lastrowid, l, r, t, b))

    coasts = []
    skipped = 0
    keys = osmium.filter.KeyFilter(
        "highway",
        "railway",
        "amenity",
        "natural",
        "place",
        "waterway",
        "landuse",
        "leisure",
        "building",
        "boundary",
    )
    source = osmium.FileProcessor(str(path)).with_locations().with_areas().with_filter(keys)
    for obj in source:
        tags = obj.tags
        poi = POIS.get(tags.get("amenity") or tags.get("natural"))
        poi_rank = 20 if poi in ("WATER", "SPRING", "HOSP") else 21
        if obj.is_node():
            place = PLACES.get(tags.get("place"))
            if place is not None and tags.get("name"):
                label(place, place, *world(obj.lon, obj.lat), tags["name"])
            if poi:
                label(poi_rank, 14, *world(obj.lon, obj.lat), poi)
        elif obj.is_way():
            coast = tags.get("natural") == "coastline"
            style = line_style(tags)
            if not coast and (not style or style[1] > maxzoom):
                continue
            try:
                points = coords(obj.nodes)
            except osmium.InvalidLocationError:
                skipped += 1
                continue
            if len(points) < 2:
                continue
            if coast:
                coasts.append(points)
                continue
            shape(style, [points], line=True)
            ink = style[0]
            if 6 <= ink <= 9 and maxzoom >= 14:
                ref = tags.get("ref")
                name = ref or tags.get("name")
                if name:
                    a, b = max(itertools.pairwise(points), key=lambda ab: math.dist(*ab))
                    l, t, r, bottom_y = bbox(points)
                    length = max(r - l, bottom_y - t, 1e-12)
                    z = max(14 if ref else 15, math.ceil(math.log2(32 / (256 * length))))
                    label(40 - ink, z, (a[0] + b[0]) / 2, (a[1] + b[1]) / 2, name)
        elif obj.is_area():
            style = fill_style(tags)
            if not poi and (not style or style[1] > maxzoom):
                continue
            for ring in obj.outer_rings():
                points = coords(ring)
                if poi:
                    l, t, r, b = bbox(points)
                    label(poi_rank, 14, (l + r) / 2, (t + b) / 2, poi)
                if style:
                    holes = [coords(inner) for inner in obj.inner_rings(ring)]
                    shape(style, [points, *holes], None if not obj.from_way() else obj.orig_id())
        elif obj.is_relation() and tags.get("type") == "multipolygon":
            style = fill_style(tags)
            if style:
                # An outer way may carry the same tag as its parent lake.
                # Drawing both would fill the islands back in.
                db.executemany(
                    "INSERT OR IGNORE INTO members VALUES(?,?)",
                    ((m.ref, style[0]) for m in obj.members if m.type == "w" and m.role == "outer"),
                )
    db.execute("DELETE FROM shapes WHERE way IS NOT NULL AND (way,ink) IN members")
    db.commit()
    if skipped:
        print(f"Warning: {skipped} ways with missing nodes skipped. Check extract coverage.")
    return coasts
