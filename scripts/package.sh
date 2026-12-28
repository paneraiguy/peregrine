#!/usr/bin/env bash
# Build the same merged image for USB, Launcher, and the signed update feed.
set -euo pipefail
cd "$(dirname "$0")/.."

if [[ -z "${SOURCE_DATE_EPOCH:-}" ]]; then
  SOURCE_DATE_EPOCH=$(git log -1 --format=%ct)
fi
export SOURCE_DATE_EPOCH

pio run
mkdir -p dist
python3 - <<'PY'
import hashlib
import re
from pathlib import Path

config = Path("platformio.ini").read_text()
version = re.search(r"""FW_VERSION='"([0-9A-Za-z.-]+)"'""", config)[1]
build = re.search(r"FW_BUILD=(\d+)", config)[1]
directory = Path(".pio/build/cardputer_adv_lora1262")
image = bytearray(b"\xff" * 0x10000)
for offset, filename, limit, magic in (
    (0, "bootloader.bin", 0x8000, b"\xe9"),
    (0x8000, "partitions.bin", 0x1000, b"\xaa\x50"),
):
    data = (directory / filename).read_bytes()
    if not data.startswith(magic) or len(data) > limit:
        raise SystemExit(f"Invalid {filename}")
    image[offset:offset + len(data)] = data

# Alpha 7 cable installs retain these flash sectors during their update.
alpha7_base = "b4c623912cb5a8e79fc6812d1c8e51af79e64e334b0a29176c32b0ce0bab0780"
if version == "0.1.0-beta.1" and hashlib.sha256(image[:0x9000]).hexdigest() != alpha7_base:
    raise SystemExit("Beta bootloader or partitions differ from alpha 7")

app = (directory / "firmware.bin").read_bytes()
marker = f"peregrine-build:{build}:{version}\0".encode()
if not app.startswith(b"\xe9") or len(app) > 0x330000 or marker not in app:
    raise SystemExit("Invalid app image or firmware version")
image.extend(app)

out = Path(f"dist/peregrine-{version}.bin")
out.write_bytes(image)
out.with_suffix(".sha256").write_text(
    f"{hashlib.sha256(image).hexdigest()}  {out.name}\n", encoding="ascii", newline="\n"
)
print(f"{out}: {len(image)} bytes")
PY
