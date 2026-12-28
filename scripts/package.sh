#!/usr/bin/env bash
# Builds one image that works both ways: written to flash at 0x0, or copied to an SD card and installed with
# bmorcelli's Launcher (which needs the partition table inside to set up storage). Usage: scripts/package.sh [tag]
set -euo pipefail
cd "$(dirname "$0")/.."
TAG=${1:-$(sed -n "s/.*FW_VERSION='\"\([^\"]*\)\"'.*/\1/p" platformio.ini)}
B=.pio/build/cardputer_adv_lora1262
pio run
mkdir -p dist
python3 - "$B" "dist/peregrine-$TAG.bin" <<'PY'
import sys
b, out = sys.argv[1:]
img = bytearray(b"\xff" * 0x10000)
for off, name, limit in ((0, "bootloader.bin", 0x8000), (0x8000, "partitions.bin", 0x1000)):
    d = open(f"{b}/{name}", "rb").read()
    assert len(d) <= limit, name
    img[off:off + len(d)] = d
app = open(f"{b}/firmware.bin", "rb").read()
assert app[0] == 0xE9 and len(app) <= 0x330000 and img[0x8000:0x8002] == b"\xaa\x50"
open(out, "wb").write(img + app)
print(out, len(img) + len(app), "bytes")
PY
