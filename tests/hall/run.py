#!/usr/bin/env python3
"""Render the Hall screen tests in a temporary folder."""
import argparse
import os
from pathlib import Path
import struct
import subprocess
import tempfile

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--update-screenshots", action="store_true", help="Write rendered images to docs/ui")
args = parser.parse_args()

with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    render = work / "render"
    subprocess.run(["clang++", "-std=c++17", "-Wall", "-Wextra", "-O1", "-g", "-fsanitize=address,undefined",
                    ROOT / "tests/hall/render.cpp", ROOT / "src/hall/hall_gfx.cpp",
                    ROOT / "src/hall/hall_view.cpp", ROOT / "src/field/library.cpp", "-o", render], check=True)
    subprocess.run([render], env={**os.environ, "OUT": temp}, check=True)
    raw_frames = sorted(work.glob("*.raw"))
    if not raw_frames:
        raise SystemExit("Hall tests rendered no screens")

    output = ROOT / "docs/ui" if args.update_screenshots else work
    output.mkdir(parents=True, exist_ok=True)
    sheet = Image.new("RGB", (3 * 730, ((len(raw_frames) + 2) // 3) * 415), (90, 90, 90))
    for index, frame in enumerate(raw_frames):
        image = Image.new("RGB", (240, 135))
        image.putdata([((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31)
                       for v, in struct.iter_unpack(">H", frame.read_bytes())])
        image = image.resize((720, 405), Image.Resampling.NEAREST)
        image.save(output / f"{frame.stem}.png")
        sheet.paste(image, (index % 3 * 730, index // 3 * 415))
    sheet.save(output / "sheet.png")
    print(f"Rendered {len(raw_frames)} Hall screens")
