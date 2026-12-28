# /// script
# requires-python = ">=3.10"
# dependencies = ["osmium>=4", "pillow>=10.1", "shapely>=2.1", "numpy>=1.24"]
# ///
"""Run with uv run tools/maps/test_maps.py. No network or real extract required."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import shapely as geo
from PIL import Image

from coast import sea_faces
from preview import device
from tiles import pack, read_tile, tile_box

HERE = Path(__file__).parent
FIXTURE = HERE / "tests/coast.osm"
BOX = "-0.009,-0.009,0.02,0.009"


class MapTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = Path(folder.name)
        self.maps = self.out / "maps"
        self.empty = self.out / "empty.osm"
        self.empty.write_text('<osm version="0.6" generator="test"></osm>')

    def run_map(self, *options, path=FIXTURE, box=BOX, zoom="15", ok=True):
        result = subprocess.run(
            [
                sys.executable,
                HERE / "make_tiles.py",
                path,
                "--bbox",
                box,
                "--zoom",
                zoom,
                "--out",
                self.out,
                *options,
            ],
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertEqual(result.returncode == 0, ok, result.stderr)
        return result.stdout + result.stderr

    def test_xyz_and_nibbles(self):
        self.assertEqual(
            tile_box((-0.1278, 51.5074, -0.1277, 51.5075), 15), (16372, 10896, 16373, 10897)
        )
        self.assertEqual(tile_box((-90, 0, 0, 45), 2), (1, 1, 2, 2))
        image = Image.new("L", (256, 256), 2)
        image.putpixel((0, 0), 13)
        image.putpixel((1, 1), 7)
        data = pack(image)
        self.assertEqual((len(data), data[0], data[128]), (32768, 0xD2, 0x27))
        file = self.out / "a.t4"
        file.write_bytes(data)
        self.assertEqual(read_tile(file).tobytes(), image.tobytes())
        file.write_bytes(b"\x22")
        with self.assertRaises(ValueError):
            read_tile(file)

    def test_seams_lake_coast_and_labels(self):
        self.run_map("--name", "Test")
        tiles = list(self.maps.glob("*/*/*.t4"))
        self.assertEqual(len(tiles), 6)
        for tile in tiles:
            if tile.parent.name == "16385":
                self.assertEqual(tile.read_bytes(), b"\x11")
            else:
                self.assertEqual(tile.stat().st_size, 32768)
        screen = device(self.maps, 0, 0, 15)
        self.assertEqual(screen.size, (240, 135))
        for x in (91, 120):
            for y in (60, 67):
                colours = set(screen.crop((x, y, x + 29, y + 7)).tobytes())
                self.assertEqual(colours, {0, 13, 14})
        for lat, expected in ((-0.004, 8), (0.003, 1), (0.005, 2), (-0.008, 5)):
            screen = device(self.maps, lat, 0, 15)
            # Probe both sides of the block edge within a pixel of the centre.
            for x in range(115, 125):
                self.assertIn(expected, [screen.getpixel((x, y)) for y in range(66, 69)])
        self.assertIn(15, device(self.maps, -0.007, -0.006, 15).tobytes())
        self.assertEqual(device(self.maps, 0, 0.008, 15).getpixel((120, 67)), 1)
        self.assertEqual(device(self.maps, 0, 0.004, 15).getpixel((120, 67)), 0)

    def test_estimate_and_cap(self):
        result = self.run_map("--estimate", path=self.out / "absent.osm")
        self.assertIn("6 requested tiles", result)
        self.assertIn("196,608", result)
        self.assertIn("exceeds --max-mb", self.run_map("--max-mb", "0.1", ok=False))
        self.assertFalse(self.maps.exists())

    def test_coast_not_in_view_and_island(self):
        self.run_map(box=".012,.001,.021,.004")
        self.assertEqual(next(self.maps.rglob("*.t4")).read_bytes(), b"\x11")
        island = [[(0.2, 0.2), (0.2, 0.8), (0.8, 0.8), (0.8, 0.2), (0.2, 0.2)]]
        (ocean,) = sea_faces(island, (0, 0, 1, 1))
        self.assertFalse(ocean.contains(geo.Point(0.5, 0.5)))
        self.assertTrue(ocean.contains(geo.Point(0.1, 0.5)))

    def test_no_coast_in_file(self):
        self.run_map(path=self.empty, box="-.128,51.5074,-.1277,51.5075")
        self.assertEqual(next(self.maps.rglob("*.t4")).read_bytes(), b"\0")
        self.run_map(path=self.empty, box="-30,30,-29.9999,30.0001")
        self.assertEqual(sorted(f.read_bytes() for f in self.maps.rglob("*.t4")), [b"\0", b"\x11"])

    def test_additive_merge_and_union(self):
        self.run_map("--name", "East", box="-.001,-.006,.009,.008")
        other = self.out / "west.osm"
        other.write_text("""<osm version="0.6" generator="test">
            <node id="1" lon="-.009" lat="-.002"/><node id="2" lon="0" lat="-.002"/>
            <way id="3"><nd ref="1"/><nd ref="2"/><tag k="highway" v="motorway"/></way>
            </osm>""")
        self.run_map(
            "--name",
            "West",
            "--background",
            "land",
            path=other,
            box="-.012,-.009,-.0005,.005",
            zoom="14-15",
        )
        self.assertEqual(device(self.maps, -0.002, -0.003, 15).getpixel((120, 67)), 9)
        self.assertEqual(device(self.maps, -0.004, -0.003, 15).getpixel((120, 67)), 8)
        info = dict(line.split("=", 1) for line in (self.maps / "info.txt").read_text().splitlines())
        self.assertEqual(
            [info[k] for k in ("west", "south", "east", "north", "minzoom", "maxzoom")],
            ["-0.012", "-0.009", "0.009", "0.008", "14", "15"],
        )
        self.assertEqual(info["name"], "East + West")
        self.assertEqual(info["attribution"], "Map data (c) OpenStreetMap contributors, ODbL")
        self.assertRegex(info["made"], r"^\d{4}-\d\d-\d\d$")


class Lettering(unittest.TestCase):
    def test_nothing_is_cut_off(self):
        from PIL import Image, ImageDraw, ImageFont
        font = ImageFont.load_default(size=11)
        for name in ("LONDON", "MARYLEBONE", "CITY OF WESTMINSTER", "FORT WILLIAM", "WELLS-NEXT-THE-SEA", "A6187", "WC", "MEDS", "EAST BERGHOLT", "EDINBURGH", "LIVERPOOL", "MIDDLESBROUGH", "Q" * 22):
            wide = Image.new("1", (600, 60))
            ImageDraw.Draw(wide).text((100, 20), name, fill=1, font=font)
            l, t, r, b = font.getbbox(name, mode="1")
            x0, y0, x1, y1 = wide.getbbox()
            self.assertTrue(100 + l <= x0 and 20 + t <= y0 and x1 <= 100 + r and y1 <= 20 + b, name)

    def test_draw_labels_keeps_every_dot(self):
        from PIL import Image, ImageDraw, ImageFont
        from render import draw_labels
        font = ImageFont.load_default(size=11)
        for name in ("LONDON", "MIDDLESBROUGH", "CITY OF WESTMINSTER"):
            wide = Image.new("1", (600, 60))
            ImageDraw.Draw(wide).text((100, 20), name, fill=1, font=font)
            image = Image.new("L", (600, 60), 0)
            draw_labels(image, ImageDraw.Draw(image), font, [(0, 0, 100, 20, name, False)], 0, 0)
            self.assertEqual([p == 13 for p in image.getdata()], [bool(p) for p in wide.getdata()], name)


if __name__ == "__main__":
    unittest.main()
