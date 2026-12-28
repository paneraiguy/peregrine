"""Shared XYZ projection and the Cardputer's four-bit SD format."""

import math

from PIL import Image

LIMIT = 85.0511287798066
SIZE = 32768
PALETTE = [
    (30, 42, 54),
    (38, 84, 124),
    (38, 70, 54),
    (52, 62, 72),
    (84, 94, 104),
    (168, 140, 96),
    (150, 162, 172),
    (214, 198, 130),
    (236, 166, 66),
    (238, 132, 108),
    (130, 120, 150),
    (120, 96, 140),
    (90, 80, 64),
    (240, 244, 246),
    (18, 26, 34),
    (96, 220, 190),
]


def world(lon, lat):
    """Fraction of a world, with the north-west corner at (0, 0)."""
    lat = max(-LIMIT, min(LIMIT, lat))
    return (lon / 360 + 0.5, 0.5 - math.asinh(math.tan(math.radians(lat))) / (2 * math.pi))


def tile_box(bounds, zoom):
    """Half-open tile range. Exact south/east edges exclude the next tile."""
    w, s, e, n = bounds
    scale = 1 << zoom
    x, y = world(w, n)
    r, b = world(e, s)
    left, top = max(0, math.floor(x * scale)), max(0, math.floor(y * scale))
    return (
        left,
        top,
        min(scale, max(left + 1, math.ceil(r * scale))),
        min(scale, max(top + 1, math.ceil(b * scale))),
    )


def read_tile(path):
    data = path.read_bytes()
    if data in (b"\0", b"\x11"):
        return Image.new("L", (256, 256), data[0] & 15)
    if len(data) != SIZE:
        raise ValueError(f"Invalid tile {path} ({len(data)} bytes)")
    # P;4 unpacks high nibble first. Keep indices, not palette luminances.
    raw = Image.frombytes("P", (256, 256), data, "raw", "P;4")
    return Image.frombytes("L", raw.size, raw.tobytes())


def pack(image):
    import numpy as np

    low, high = image.getextrema()
    if low == high and low <= 1:
        return bytes([low * 17])
    pixels = np.asarray(image)
    return ((pixels[:, ::2] << 4) | pixels[:, 1::2]).tobytes()


def merge(previous, current):
    # Retain the topmost cartographic layer, even outside the requested box.
    # Land never erases a feature. Text ink and markers beat a second halo.
    import numpy as np

    order = [0, 3, 2, 1, 4, 7, 8, 9, 10, 11, 6, 5, 4, 13, 12, 14]
    priorities = np.array(order, dtype="uint8")
    a, b = np.asarray(previous), np.asarray(current)
    return Image.fromarray(np.where(priorities[a] >= priorities[b], a, b))
