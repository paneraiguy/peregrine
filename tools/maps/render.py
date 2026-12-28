"""Render in 4 by 4 tile blocks. All coordinates are snapped on the world grid."""

import marshal
import unicodedata
from collections import defaultdict

import shapely as geo
from PIL import Image, ImageDraw, ImageFilter, ImageFont

from tiles import merge, pack, read_tile

BLOCK = 4
SPAN = BLOCK * 256
PAD = 8


def lettering(name):
    # Pillow's embedded font has a limited Latin repertoire.
    text = unicodedata.normalize("NFKD", name.upper()).encode("ascii", "ignore").decode()
    return " ".join(text.split())[:22]


def labels(db, z, box):
    scale = 256 << z
    font = ImageFont.load_default(size=11)
    buckets, occupied = defaultdict(list), defaultdict(list)
    left, top, right, bottom = (v * 256 for v in box)
    rows = db.execute(
        """SELECT priority, x, y, name FROM labels WHERE z <= ?
                         ORDER BY priority, rowid""",
        (z,),
    )
    for priority, nx, ny, name in rows:
        x, y = round(nx * scale), round(ny * scale)
        if not (left - 160 <= x <= right + 160 and top - 32 <= y <= bottom + 32):
            continue
        poi, road = 20 <= priority < 30, priority >= 30
        text = lettering(name)
        if not text or (road and len(text) > 15):
            continue
        l, t, r, b = font.getbbox(text, mode="1")
        w, h = r - l, b - t
        tx, ty = (x + 7 if poi else x - w // 2), y - h // 2
        if road:
            ty -= 9
        # Measured as it is drawn, without smoothing: smoothed letters are narrower and the last one was cut off.
        # Collision decisions span the entire zoom, even across block edges.
        x0, y0, x1, y1 = (x - 5 if poi else tx - 2), ty - 3, tx + w + 2, ty + h + 3
        cx, cy = x // 192, y // 96
        crowded = False
        for i in range(cx - 1, cx + 2):
            for j in range(cy - 1, cy + 2):
                for a, b0, c, d, old, rank in occupied.get((i, j), ()):
                    dx, dy = max(a - x1, x0 - c), max(b0 - y1, y0 - d)
                    if (
                        (dx < 12 and dy < 9)
                        or (priority < 20 and rank < 20 and dx < 45 and dy < 27)
                        or (poi and 20 <= rank < 30 and dx < 22 and dy < 18)
                        or (road and rank >= 30 and dx < 65 and dy < 45)
                        or (old == text and dx < (32 if poi else 95) and dy < 48)
                    ):
                        crowded = True
        if crowded:
            continue
        occupied[cx, cy].append((x0, y0, x1, y1, text, priority))
        for i in range(x0 // SPAN, x1 // SPAN + 1):
            for j in range(y0 // SPAN, y1 // SPAN + 1):
                buckets[i, j].append((x, y, tx - l, ty - t, text, poi))
    return font, buckets


def draw_labels(image, draw, font, items, ox, oy):
    for x, y, tx, ty, text, poi in items:
        if poi:
            x, y = x - ox, y - oy
            draw.polygon([(x, y - 5), (x + 5, y), (x, y + 5), (x - 5, y)], 15, 14)
            draw.point((x, y), 14)
        # FreeType's stroked glyphs can introduce intermediate palette
        # indices even in monochrome mode. Dilate a binary ink mask instead.
        l, t, r, b = font.getbbox(text, mode="1")
        mask = Image.new("1", (r - l + 2, b - t + 2))
        ImageDraw.Draw(mask).text((1 - l, 1 - t), text, fill=1, font=font)
        pos = (tx + l - 1 - ox, ty + t - 1 - oy)
        image.paste(14, pos, mask.filter(ImageFilter.MaxFilter(3)))
        image.paste(13, pos, mask)


def polygon(image, draw, rings, ink):
    if len(rings) == 1:
        draw.polygon(rings[0], ink)
    else:
        # Knock holes out of a mask instead of painting them land. This
        # preserves woodland and other underlying detail on lake islands.
        mask = Image.new("1", image.size)
        stencil = ImageDraw.Draw(mask)
        for i, ring in enumerate(rings):
            stencil.polygon(ring, int(i == 0))
        image.paste(ink, mask=mask)


def block(db, z, bx, by, water, base, font, items):
    scale = 256 << z
    ox, oy = bx * SPAN - PAD, by * SPAN - PAD
    side = SPAN + 2 * PAD
    rect = ox / scale, oy / scale, (ox + side) / scale, (oy + side) / scale
    image = Image.new("L", (side, side), base)
    draw = ImageDraw.Draw(image)

    def pixels(ring):
        return [(round(x * scale) - ox, round(y * scale) - oy) for x, y in ring]

    for face in water:
        clipped = geo.clip_by_rect(face, *rect)
        for part in geo.get_parts(clipped):
            if not part.is_empty and part.geom_type == "Polygon":
                polygon(image, draw, [pixels(r.coords) for r in [part.exterior, *part.interiors]], 1)

    # Drive the query from the R-tree, not a scan of the county for each block.
    rows = db.execute(
        """SELECT layer, ink, rings FROM bounds CROSS JOIN shapes
        ON shapes.rowid=bounds.id WHERE r>=? AND b>=? AND l<=? AND t<=? AND z<=?
        ORDER BY layer, shapes.rowid""",
        (*rect, z),
    )
    widths = {
        1: 1 if z < 14 else 2,
        5: 1,
        6: 1 if z < 15 else 2,
        7: 2 if z < 14 else 3,
        8: 2 if z < 12 else 3,
        9: 3 if z < 13 else 4,
        10: 2 if z >= 14 else 1,
        11: 1,
    }
    for layer, ink, data in rows:
        rings = marshal.loads(data)
        if layer < 4:
            polygon(image, draw, [pixels(r) for r in rings], ink)
        else:
            draw.line(pixels(rings[0]), ink, width=widths[ink], joint="curve")
    draw_labels(image, draw, font, items, ox, oy)
    return image


def render(db, root, z, box, water, base):
    font, by_block = labels(db, z, box)
    left, top, right, bottom = box
    count = total = 0
    for bx in range(left // BLOCK, (right - 1) // BLOCK + 1):
        for by in range(top // BLOCK, (bottom - 1) // BLOCK + 1):
            image = block(db, z, bx, by, water, base, font, by_block[bx, by])
            for x in range(max(left, bx * BLOCK), min(right, (bx + 1) * BLOCK)):
                folder = root / str(z) / str(x)
                folder.mkdir(exist_ok=True, parents=True)
                for y in range(max(top, by * BLOCK), min(bottom, (by + 1) * BLOCK)):
                    a, b = (x % BLOCK) * 256 + PAD, (y % BLOCK) * 256 + PAD
                    tile = image.crop((a, b, a + 256, b + 256))
                    path = folder / f"{y}.t4"
                    if path.exists():
                        tile = merge(read_tile(path), tile)
                    data = pack(tile)
                    temp = path.with_suffix(".t4.tmp")
                    temp.write_bytes(data)
                    temp.replace(path)
                    total += len(data)
                    count += 1
    print(f"Zoom {z}: {count:,} tiles, {total:,} bytes", flush=True)
    return total
