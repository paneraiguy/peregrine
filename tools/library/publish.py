#!/usr/bin/env python3
"""Packs and signs the library for the device's own downloader.

  uv run --with pynacl python tools/library/publish.py keygen             once: makes the signing key, prints the public one
  uv run --with pynacl python tools/library/publish.py pack OUTDIR        makes library.tar, library.txt, library.zip and library-LICENSES.zip

  uv run --with pynacl python tools/library/publish.py firmware BIN BUILD NAME OUTDIR    makes firmware.txt and firmware.bin
  uv run --with pynacl python tools/library/publish.py maps YYYYMMDD OUTDIR              makes maps.txt
  uv run --with pynacl python tools/library/publish.py catalog REGIONS.tsv PMAPDIR OUTDIR    makes catalog.txt and maps-LICENSES.zip: the maps
                                                       (id, name and anything else per line) and the library's topics

Attach the firmware pair, catalogue and legacy maps.txt to the release tagged "updates".
Attach the library files and licence ZIP to "library". Attach the .pmap files and
their licence ZIP to "maps".

Set LIBRARY_VERSION explicitly to a date later than the published version.
The legacy key location is the user config directory's prepper-firmware/library.key.
Use LIBRARY_KEY_FILE to point to the same key elsewhere."""
import datetime, hashlib, io, os, re, sys, tarfile, tempfile, time, zipfile
from pathlib import Path
from urllib.request import urlopen
from nacl.signing import SigningKey

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
KEY = os.environ.get("LIBRARY_KEY_FILE", os.path.expanduser("~/.config/prepper-firmware/library.key"))
HEADER = f"{ROOT}/src/fetch_key.h"
PUBLIC_LIBRARY_MANIFEST = "https://github.com/paneraiguy/peregrine/releases/download/library/library.txt"
LIBRARY_VERSION_FLOOR = 20261230


def library_version():
    value = os.environ.get("LIBRARY_VERSION", "")
    need(re.fullmatch(r"20[0-9]{6}", value), "set LIBRARY_VERSION to YYYYMMDD")
    datetime.datetime.strptime(value, "%Y%m%d")
    need(int(value) > LIBRARY_VERSION_FLOOR, f"LIBRARY_VERSION must exceed {LIBRARY_VERSION_FLOOR}")
    with urlopen(PUBLIC_LIBRARY_MANIFEST, timeout=20) as response:
        manifest = response.read(4097).decode("ascii")
    published = re.search(r"^version=(20[0-9]{6})$", manifest, re.MULTILINE)
    need(len(manifest) <= 4096 and published, "could not read the published library version")
    need(int(value) > int(published[1]), f"LIBRARY_VERSION must exceed the published version {published[1]}")
    return int(value)


def notice_zip(path, sources, extras=None):
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as z:
        for name, source in sources.items():
            z.write(source, name)
        for name, content in (extras or {}).items():
            z.writestr(name, content)
    put(path, packed.getvalue())


def keygen():
    if os.path.exists(KEY):
        sys.exit(f"{KEY} already exists: devices only accept that one")
    os.makedirs(os.path.dirname(KEY), mode=0o700, exist_ok=True)
    k = SigningKey.generate()
    with open(os.open(KEY, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f:
        f.write(bytes(k).hex())
    pub = bytes(k.verify_key)
    with open(HEADER, "w") as f:
        f.write("#pragma once\n// Public half of the library signing key (tools/library/publish.py keygen)\n#include <stdint.h>\nstatic const uint8_t LIBRARY_KEY[32] = { "
                + ", ".join(f"0x{b:02x}" for b in pub) + " };\n")
    print("wrote", KEY, "and", HEADER)


def pack(out):
    version = library_version()
    src = f"{ROOT}/library/sd/library"
    files = sorted(os.path.relpath(os.path.join(d, f), src) for d, _, fs in os.walk(src) for f in fs if not f.startswith("."))
    need("index.tsv" in files and "version.txt" not in [f.lower() for f in files], "no library to pack, or a version.txt in it")
    os.makedirs(out, exist_ok=True)
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=tarfile.USTAR_FORMAT) as t:
        for f in files:
            i = tarfile.TarInfo("library/" + f.replace(os.sep, "/"))
            need(len(i.name) <= 80, i.name)
            i.size, i.mode = os.path.getsize(f"{src}/{f}"), 0o644
            with open(f"{src}/{f}", "rb") as fh:
                t.addfile(i, fh)
    data = buf.getvalue()
    sha = hashlib.sha256(data).hexdigest()
    sig = SigningKey(bytes.fromhex(open(KEY).read().strip())).sign(f"library|{version}|{len(data)}|{sha}".encode()).signature.hex()
    put(f"{out}/library.tar", data)
    put(f"{out}/library.txt", f"version={version}\nsize={len(data)}\nsha256={sha}\nsig={sig}\n".encode())
    packed = io.BytesIO()
    with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as z:
        for f in files:
            z.write(f"{src}/{f}", "library/" + f)
        z.writestr("library/version.txt", f"{version}\n")
    put(f"{out}/library.zip", packed.getvalue())
    notice_zip(f"{out}/library-LICENSES.zip", {
        "LICENSES/README.md": f"{ROOT}/library/LICENSES/README.md",
        "SOURCES.md": f"{ROOT}/library/SOURCES.md",
    })
    print(f"{len(files)} files, {len(data) / 1024:.0f} KB, version {version}")


def sign(msg):
    return SigningKey(bytes.fromhex(open(KEY).read().strip())).sign(msg.encode()).signature.hex()


def need(ok, why):   # not assert: python -O would skip those
    if not ok:
        sys.exit("Not signed: " + why)


def put(path, data):   # replaces a link instead of writing through it
    with tempfile.NamedTemporaryFile(dir=os.path.dirname(os.path.abspath(path)), delete=False) as f:
        f.write(data)
    try:
        os.chmod(f.name, 0o644)
        os.replace(f.name, path)
    finally:
        Path(f.name).unlink(missing_ok=True)


def firmware(path, build, name, out):
    with open(path, "rb") as f:
        data = f.read()
    need(re.fullmatch(r"[1-9][0-9]{0,8}", build), "the build is a number")
    need(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]{0,22}", name), "bad name")
    need(0x10000 < len(data) <= 0x340000
         and data[:1] == b"\xe9" and data[0x8000:0x8002] == b"\xaa\x50"
         and data[0x10000:0x10001] == b"\xe9", "not a merged Peregrine firmware image")
    need(f"peregrine-build:{build}:{name}\0".encode() in data, f"that image is not build {build}, {name}")
    os.makedirs(out, exist_ok=True)
    sha = hashlib.sha256(data).hexdigest()
    sig = sign(f"firmware|{build}|{name}|{len(data)}|{sha}")
    put(f"{out}/firmware.bin", data)
    put(f"{out}/firmware.txt", f"version={build}\nname={name}\nsize={len(data)}\nsha256={sha}\nsig={sig}\n".encode())


def catalog(regions, pmaps, out):
    seen = set()
    map_notices = {}
    map_credit = Path(ROOT, "tools/maps/ATTRIBUTION.txt")
    lines = ["peregrine-catalog 1", "day=" + time.strftime("%Y%m%d", time.gmtime())]
    for row in sorted(open(regions, encoding="utf-8").read().splitlines(), key=lambda r: r.split("\t")[1]):
        ident, name = row.split("\t")[:2]
        need(re.fullmatch(r"[a-z0-9][a-z0-9-]{0,26}", ident) and 0 < len(name) < 44 and name.isascii(), "bad map " + row)
        with open(f"{pmaps}/{ident}.pmap", "rb") as f:
            data = f.read()
        need(data[:5] == b"PMAP\1" and int.from_bytes(data[16:20], "little") == len(data), ident + " is not a whole map")
        made = str(int.from_bytes(data[8:12], "little"))
        need(ident not in seen, ident + " is listed twice")
        need(len(made) == 8, ident + ": bad date")
        datetime.datetime.strptime(made, "%Y%m%d")
        tiles, zooms = int.from_bytes(data[12:16], "little"), data[6] - data[5] + 1
        need(0 < tiles <= 500000 and 1 <= zooms <= 8 and data[6] <= 18, ident + " is not a map the device takes")
        seen.add(ident)
        digest = hashlib.sha256(data).hexdigest()
        lines.append(f"map\t{ident}\t{name}\t{len(data)}\t{made}\t{digest}")
        sidecar = Path(pmaps) / f"{ident}.pmap.license.txt"
        if sidecar.is_file():
            notice = sidecar.read_text(encoding="utf-8")
            need(f"SHA-256: {digest}\n" in notice, f"{ident}: licence sidecar is for a different map")
        else:
            notice = (f"{name}\nMap version: {made}\nSHA-256: {digest}\n\n"
                      + map_credit.read_text(encoding="utf-8"))
        map_notices[f"{ident}.pmap.license.txt"] = notice
    with open(f"{ROOT}/library/sd/library/index.tsv", encoding="utf-8") as f:
        topics = [r.split("\t")[1] for r in f.read().splitlines()[1:]]
    with open(f"{ROOT}/src/field/library.cpp", encoding="utf-8") as f:
        names = dict(re.findall(r'\{ "([a-z-]+)", "([^"]+)" \}', f.read()))
    need(set(topics) <= set(names), "topics without a name in src/field/library.cpp: " + ", ".join(set(topics) - set(names)))
    lines += [f"topic\t{t}\t{names[t]}\t{topics.count(t)}" for t in names if t in topics]
    body = "\n".join(lines) + "\n"
    need(len(body) < 15000 and len(lines) < 66, "too much for the device")
    os.makedirs(out, exist_ok=True)
    put(f"{out}/catalog.txt", f"sig={sign(body)}\n{body}".encode())
    notice_zip(f"{out}/maps-LICENSES.zip", {
        "ATTRIBUTION.txt": map_credit,
        "ODbL-1.0.txt": f"{ROOT}/LICENSES/ODbL-1.0.txt",
    }, map_notices)
    print(f"{len(lines) - 2} things on offer, {len(body)} bytes")


def maps(day, out):
    need(re.fullmatch(r"20[0-9]{6}", day), "the day is YYYYMMDD")
    datetime.datetime.strptime(day, "%Y%m%d")
    os.makedirs(out, exist_ok=True)
    put(f"{out}/maps.txt", f"version={day}\nsig={sign(f'maps|{day}')}\n".encode())


def main():
    if len(sys.argv) == 2 and sys.argv[1] == "keygen":
        keygen()
    elif len(sys.argv) == 3 and sys.argv[1] == "pack":
        pack(sys.argv[2])
    elif len(sys.argv) == 6 and sys.argv[1] == "firmware":
        firmware(*sys.argv[2:])
    elif len(sys.argv) == 4 and sys.argv[1] == "maps":
        maps(*sys.argv[2:])
    elif len(sys.argv) == 5 and sys.argv[1] == "catalog":
        catalog(*sys.argv[2:])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as error:
        sys.exit(f"Not signed: {error}")
