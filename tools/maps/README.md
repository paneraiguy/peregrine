# Offline maps

Turn a local OpenStreetMap file into an offline map for a FAT32 microSD card.
The computer draws every pixel. The renderer and previewer have no network
client and never contact a tile server.

| Monaco at zoom 13 | Fontvieille at zoom 15 |
| --- | --- |
| ![Monaco and Monte Carlo, 240 by 135 pixels](examples/monaco.png) | ![Fontvieille harbour, buildings and a drinking water point](examples/fontvieille.png) |

Both previews use [© OpenStreetMap contributors, ODbL](https://www.openstreetmap.org/copyright),
from the [Geofabrik Monaco extract](https://download.geofabrik.de/europe/monaco.html).

## Make your first map

1. Install [uv](https://docs.astral.sh/uv/getting-started/installation/). On Windows, open
   PowerShell and run `winget install --id=astral-sh.uv -e`. On a Mac with Homebrew,
   run `brew install uv`. On Linux or a Mac without Homebrew, use the standalone
   macOS and Linux installer on the linked page. Reopen your terminal.
2. Open the firmware folder containing `tools` in PowerShell or Terminal. One way
   is to type `cd ` with a space, drag the folder into the terminal and press Enter.
   Keep the whole `tools/maps` folder together.
3. Check space first. This example covers the Isle of Wight.
   It needs up to 70.84 MB of tile data for 2,162 tiles. Copy the whole line.

   ```sh
   uv run tools/maps/make_tiles.py --bbox "-1.60,50.57,-1.05,50.78" --zoom 10-15 --out card --estimate
   ```

4. Download **isle-of-wight-latest.osm.pbf** from [Geofabrik](https://download.geofabrik.de/europe/united-kingdom/england/isle-of-wight.html).
   Leave it compressed. The following command assumes the file is in the current
   folder. You can replace the filename with its full path in quotes.

   ```sh
   uv run tools/maps/make_tiles.py "isle-of-wight-latest.osm.pbf" --bbox "-1.60,50.57,-1.05,50.78" --zoom 10-15 --name "Isle of Wight" --out card
   ```

5. Open a device-sized preview before copying the map. This command writes
   `check.png` in your current folder.

   ```sh
   uv run tools/maps/preview.py card/maps --view "50.700,-1.295,15" --out check.png
   ```

6. Pack the folder into one file, then copy that file into a folder called
   `maps` on the FAT32 card. Use a short name, up to 27 small letters, digits and dashes.

   ```sh
   uv run tools/maps/pack.py card/maps isle-of-wight.pmap --date 2026-12-31 --source "Geofabrik Isle of Wight extract"
   ```

   Replace the example date with your map version in YYYY-MM-DD form. Choose a
   later date when replacing a published map. The device compares dates in the
   map headers. The date describes the map build. Use the exact extract date or
   SHA-256 in `--source` when preparing a download. Keep the generated
   `.pmap.license.txt` with the download.

   Eject the card safely. Keep the original extract and the working folder on
   your computer. The device reads up to 24 `.pmap` files, and only that format.

The first run of each script may need internet access for Python and packages.
After setup you can use `uv run --offline` in place of `uv run`. With your own
Python 3.10+ virtual environment you can instead run
`python -m pip install "osmium>=4" "pillow>=10.1" "shapely>=2.1" "numpy>=1.24"`
and replace `uv run` with `python`. No system GDAL install is needed. Shapely
assembles the sea polygons and NumPy packs and merges pixels.

## Change the area

- Use a [regional extract](https://download.geofabrik.de/) that extends beyond
  your chosen area. A small local `.osm` XML file works too. Keep the OSM ordering
  of nodes, ways and relations. Include complete ways and multipolygons.
- `--bbox` takes **west longitude, south latitude, east longitude, north latitude**
  in decimal degrees. For example, use `--bbox="-0.2,51.4,0.1,51.6"` around London.
  Split a box crossing longitude 180 into two runs. Latitude stops at ±85.05112878°.
- `--view` takes **latitude, longitude, zoom**. Use `--view="-33.87,151.21,15"`
  for a negative latitude. A missing centre tile gives an error. Missing neighbours
  appear dark. To see one whole tile, supply its file instead of the view.
  For the Monaco example below use
  `uv run tools/maps/preview.py card/maps/15/17059/11949.t4 --out tile.png`.
- Use `--zoom 13` for one scale or `--zoom 10-15` for a range. Roads and places
  appear by importance. Zoom 14 adds tracks, paths, road references and mint
  diamonds for useful places. Zoom 15 adds buildings, footways and selected
  street names. Labels use simplified uppercase Latin text. Some names and
  points are omitted to keep the screen clear.
- The map cannot confirm accessibility, opening hours or whether water is safe.
  Check ground conditions and carry a backup for navigation.

### Add neighbouring areas

Run again with the same `--out`. Each shared tile keeps the higher-priority
feature at each pixel. For example, empty land leaves the old drawing intact,
major roads cross minor roads and lettering stays on top. This works without
keeping the earlier extracts on the SD card. The names, bounds and zoom range
in `info.txt` expand to cover both runs. A gap between two areas remains empty.

This is an additive merge. Old features can survive a refresh, and independently
placed labels can collide. To replace old data, use a fresh output folder and
rebuild all wanted areas there. Prefer one large enough extract over several
small clips. Run one build at a time and let it finish before copying. Files
are replaced individually, so after an interruption rerun the same command.

### Sea and inland water

The tool joins [directed OSM coastlines](https://wiki.openstreetmap.org/wiki/Tag:natural%3Dcoastline)
from the entire extract before cutting tiles. It extends open ends to a surrounding
frame, fills water on the right side of each coast and preserves islands. Offshore
tiles can therefore be water even when no shore crosses the chosen box. A broken
coast or an extract ending inside the wanted area may give an incorrect shoreline.
Use a wider extract in that case.

If the **entire file** has no coastline, the tool picks a single background using
the centre of the requested box and a coarse land mask. For small islands or a box
very close to shore, specify `--background land` or `--background sea` if needed.
This choice cannot reconstruct missing shoreline detail. Lake multipolygons with
islands are drawn separately. The fallback `land.xz` stores one bit per 0.025°
cell, derived from [Natural Earth land 5.1.1](https://www.naturalearthdata.com/downloads/10m-physical-vectors/10m-land/)
([public domain](https://www.naturalearthdata.com/about/terms-of-use/)).
Only maintainers rebuilding that file need [build_mask.py](build_mask.py).

## Space, speed and tests

`--estimate` reads no extract and writes nothing. The default limit of 2,000 decimal
MB counts 32,768 bytes per requested tile plus existing tiles outside the request.
If it trips, dropping the highest zoom can cut space by about three quarters.
Use `--max-mb 3000` only if you have enough room. Allow extra space for directory
entries and FAT allocation units. Even a one-byte file occupies a whole cluster.

The renderer streams OSM features into a temporary SQLite spatial index, then
draws 4 × 4 tile blocks with margins. Node locations, coastline geometry and label
placement need memory. Leave temporary disk space and choose a county-sized
extract, even when you only want a few streets.

Measured on an Apple M4 Mac with packages cached, writing to the internal SSD.
Figures exclude the download, setup, SD copy and filesystem overhead.

| Input and zooms 10–15 | Tiles | Tile bytes | Wall time | Peak RAM |
| --- | ---: | ---: | ---: | ---: |
| Monaco, 709,329-byte PBF | 33 | 917,509 | 0.32 s | 68 MB |
| Synthetic 1° × 0.6° grid, 1 million nodes, 250,000 rectangular buildings | 11,104 | 268,307,300 | 9.34 s | 140 MB |

The grid measures scale with simple shapes. Real counties with dense roads,
relations and complex coasts can take longer and use more RAM. Allow minutes
for a large area and for copying thousands of files.

To reproduce the example views with a local Monaco extract, use a fresh folder.

```sh
uv run tools/maps/make_tiles.py monaco-latest.osm.pbf --bbox "7.409,43.720,7.446,43.752" --zoom 10-15 --name Monaco --out card
uv run tools/maps/preview.py card/maps --view "43.735,7.425,13" --out monaco.png
uv run tools/maps/preview.py card/maps --view "43.728,7.419,15" --out fontvieille.png
```

Run `uv run tools/maps/test_maps.py -v` for local tests with the hand-written
[fixture](tests/coast.osm). No map downloads are needed. `make_tiles.py` writes
Web Mercator XYZ files at `maps/z/x/y.t4`. `pack.py` packs them ([layout](../../src/field/pack.h)). Each 256 × 256 tile starts at the
upper left, runs across each row and packs the left pixel into the high nibble.
There is no header. Solid land and water use a single byte, `00` and `11` in hex
respectively. [tiles.py](tiles.py) contains the device palette.

## Sharing the maps

Keep `info.txt` with the tiles. When sharing a map or screenshot, visibly credit
[© OpenStreetMap contributors](https://www.openstreetmap.org/copyright) and make
the Open Database License clear. Include the credit near the image or in the map
interface. A metadata file alone is easy for a viewer to miss. See the
[OSMF attribution guidelines](https://osmfoundation.org/wiki/Licence/Attribution_Guidelines).
If distributing an OSM-derived database or publishing a work made from one,
check the share-alike and data-offer obligations in
[ODbL sections 4.4–4.6](https://opendatacommons.org/licenses/odbl/1-0/).

For a release, build changed regions into fresh folders and keep a record of
the exact input extracts, their digests and the commands used. Keep the region
IDs unchanged for updates. Generate the signed catalogue with
`tools/library/publish.py catalog` after the map files are ready. Put
`maps-LICENSES.zip` with the map downloads, and put `catalog.txt` on the
updates release. Staging these files does not publish them.
