"""Rebuild the optional no-coast fallback from Natural Earth's ne_10m_land.zip.
uv run --with pyshp --with pillow python build_mask.py ne_10m_land.zip
"""

import lzma
import sys
from pathlib import Path

import shapefile
from PIL import Image, ImageDraw

# One bit per 1/40 degree. Used only to classify the centre of a coast-free
# region. A directed OSM coastline always takes precedence.
mask = Image.new("1", (14400, 7200))
draw = ImageDraw.Draw(mask)
with shapefile.Reader(sys.argv[1]) as data:
    for shape in data.iterShapes():
        geo = shape.__geo_interface__
        polygons = geo["coordinates"]
        if geo["type"] == "Polygon":
            polygons = [polygons]
        for polygon in polygons:
            for i, ring in enumerate(polygon):
                draw.polygon([((180 + x) * 40, (90 - y) * 40) for x, y in ring], fill=int(i == 0))
Path(__file__).with_name("land.xz").write_bytes(lzma.compress(mask.tobytes()))
