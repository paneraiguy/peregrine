#!/usr/bin/env python3
"""Package the firmware notices and source needed to rebuild with a modified Arduino core."""
import argparse
from functools import partial
import gzip
import io
import json
import os
from pathlib import Path
import re
import subprocess
import tarfile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".pio/build/cardputer_adv_lora1262"
DIST = ROOT / "dist"
ARDUINO = "framework-arduinoespressif32"
ARDUINO_LIBS = "BLE FS HTTPClient SD SPI SPIFFS WiFi WiFiClientSecure Wire".split()


def run(*args):
    return subprocess.check_output(args, cwd=ROOT, text=True).strip()


def source_files():
    return [ROOT / path for path in run("git", "ls-files", "--", "src", "lib", "assets/fonts").splitlines()]


def archive_members(link_map):
    text = link_map.read_text(encoding="utf-8", errors="replace")
    start = text.split("Archive member included", 1)[1]
    included = re.split(r"\n(?:Allocating common symbols|Discarded input sections|Memory Configuration|Merging program properties)",
                        start, maxsplit=1)[0]
    return {match[1] for line in included.splitlines() if line and not line[0].isspace()
            if (match := re.search(r"([^/\\]+\.a)\(", line))}


def notices(version):
    reviewed = set((ROOT / "LICENSES/firmware-archives.txt").read_text().splitlines())
    linked = archive_members(BUILD / "firmware.map")
    if not linked or linked - reviewed:
        raise SystemExit("Review the linked library notices: " + ", ".join(sorted(linked - reviewed)))
    files = [ROOT / "LICENSE", ROOT / "THIRD_PARTY.md", *sorted((ROOT / "LICENSES").iterdir()),
             *sorted((ROOT / "assets/fonts").glob("*-OFL.txt"))]
    files = [path for path in files if path.is_file() and path.name != "ODbL-1.0.txt"]
    output = DIST / f"peregrine-{version}-licenses.zip"
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as bundle:
        for path in files:
            bundle.write(path, path.relative_to(ROOT).as_posix())
        bundle.writestr("linked-archives.txt", "\n".join(sorted(linked)) + "\n")
    return files, output


def release_source(version, files, epoch):
    info = json.loads(run("pio", "system", "info", "--json-output"))
    framework = Path(info["core_dir"]["value"]) / "packages" / ARDUINO
    expected = re.search(r"framework-arduinoespressif32\s*@\s*(\S+)",
                         (ROOT / "platformio.ini").read_text())[1]
    installed = json.loads((framework / "package.json").read_text())["version"]
    if installed != expected:
        raise SystemExit(f"Arduino package mismatch: built for {expected}, found {installed}")

    output = DIST / f"peregrine-{version}-relink.tar.gz"
    app_files = {*files, *source_files(), ROOT / "platformio.ini", ROOT / "requirements-build.txt",
                 ROOT / "scripts/package.sh", ROOT / "scripts/make_font.py", ROOT / "scripts/make_hall_fonts.py",
                 ROOT / "scripts/RELINK.md"}
    framework_files = ["package.json", "cores/esp32", "variants/m5stack_stamp_s3",
                       "tools/sdk/esp32s3", "tools/partitions", "tools/platformio-build.py",
                       "tools/platformio-build-esp32s3.py", "tools/gen_esp32part.py"]
    framework_files += [f"libraries/{name}" for name in ARDUINO_LIBS]
    normalize = partial(normalize_member, epoch=int(epoch))
    with output.open("wb") as file, gzip.GzipFile(fileobj=file, filename="", mode="wb", mtime=int(epoch), compresslevel=4) as stream, \
            tarfile.open(fileobj=stream, mode="w") as bundle:
        for path in sorted(app_files):
            bundle.add(path, f"app/{path.relative_to(ROOT).as_posix()}", filter=normalize)
        for name in framework_files:
            bundle.add(framework / name, f"{ARDUINO}/{name}", filter=normalize)
        bundle.add(ROOT / "LICENSES/Arduino-ESP32-LGPL-2.1.txt", f"{ARDUINO}/LICENSE.md", filter=normalize)
        bundle.add(ROOT / "scripts/relink.py", "relink.py", filter=normalize)
        bundle.add(ROOT / "scripts/RELINK.md", "README.md", filter=normalize)
        metadata = f"{epoch}\n".encode("ascii")
        entry = tarfile.TarInfo("SOURCE_DATE_EPOCH")
        entry.size = len(metadata)
        entry.mtime = int(epoch)
        bundle.addfile(entry, io.BytesIO(metadata))
    return output


def normalize_member(entry, epoch):
    if set(Path(entry.name).parts) & {"examples", ".git", "__pycache__"}:
        return None
    entry.uid = entry.gid = 0
    entry.uname = entry.gname = ""
    entry.mtime = epoch
    return entry


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    config = (ROOT / "platformio.ini").read_text(encoding="utf-8")
    if args.version != re.search(r"""FW_VERSION='"([0-9A-Za-z.-]+)"'""", config)[1]:
        parser.error("version must match FW_VERSION")
    image = DIST / f"peregrine-{args.version}.bin"
    with image.open("rb") as published:
        published.seek(0x10000)
        if published.read() != (BUILD / "firmware.bin").read_bytes():
            parser.error("run scripts/package.sh first so the app image and link map belong to this release")
    epoch = os.environ.get("SOURCE_DATE_EPOCH") or run("git", "log", "-1", "--format=%ct")
    if not epoch.isdecimal():
        parser.error("SOURCE_DATE_EPOCH must be a Unix time in seconds")
    files, notice_bundle = notices(args.version)
    source_bundle = release_source(args.version, files, epoch)
    for path in (notice_bundle, source_bundle):
        print(f"{path.name}: {path.stat().st_size} bytes")


if __name__ == "__main__":
    main()
