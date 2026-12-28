#!/usr/bin/env python3
"""Hall UI tests: build, render every screen, write docs/ui/*.png and a sheet.
Usage: uv run --with pillow python tests/hall/run.py"""
import glob, os, shutil, struct, subprocess, sys, tempfile
from PIL import Image

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = f"{R}/docs/ui"
with tempfile.TemporaryDirectory() as t:
    subprocess.run(["clang++", "-std=c++17", "-Wall", "-Wextra", "-O1", "-g", "-fsanitize=address,undefined", f"{R}/tests/hall/render.cpp",
                    f"{R}/src/hall/hall_gfx.cpp", f"{R}/src/hall/hall_view.cpp", f"{R}/src/field/library.cpp", "-o", f"{t}/render"], check=True)
    code = subprocess.run([f"{t}/render"], env={**os.environ, "OUT": t}).returncode
    shutil.rmtree(OUT, ignore_errors=True)
    os.makedirs(OUT)
    ims = []
    for f in sorted(glob.glob(f"{t}/*.raw")):
        im = Image.new("RGB", (240, 135))
        im.putdata([((v >> 11) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31) for (v,) in struct.iter_unpack(">H", open(f, "rb").read())])
        im = im.resize((720, 405), 0)
        im.save(f"{OUT}/{os.path.basename(f)[:-4]}.png")
        ims.append(im)
sheet = Image.new("RGB", (3 * 730, (len(ims) + 2) // 3 * 415), (90, 90, 90))
for i, im in enumerate(ims):
    sheet.paste(im, (i % 3 * 730, i // 3 * 415))
sheet.save(f"{OUT}/sheet.png")
sys.exit(code)
