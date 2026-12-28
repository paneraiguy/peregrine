#!/usr/bin/env python3
"""Validate the pocket library offline. No packages or network required."""
import argparse
from collections import Counter
from datetime import date
import hashlib
from pathlib import Path
import re
import sys
from urllib.parse import urlsplit

HERE = Path(__file__).resolve().parent
LIB = HERE.parents[1] / "library"
SD = LIB / "sd" / "library"
SNAPSHOT = HERE / "snapshot.sha256"
HEADER = "path category title keywords region source licence source_date".split()
CATEGORIES = set(("first-aid water food shelter power weather hazards plan people "
                  "signals radio navigation reference").split())
OGL = "https://www.nationalarchives.gov.uk/doc/open-government-licence/version/3/"
CREDITS = {
    "OGL-UK-3.0": ("Contains public sector information licensed under the Open Government Licence v3.0.", OGL),
    "US-PD": ("US public domain.", "endorsement"),
    "CC-BY-4.0": ("Copyright Health New Zealand or the New Zealand Crown.",
                  "CC BY 4.0.", "https://creativecommons.org/licenses/by/4.0/"),
    "CC0-1.0": ("Original reference text under CC0 1.0.",
                "https://creativecommons.org/publicdomain/zero/1.0/"),
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    require(path.is_file() and not path.is_symlink(), f"missing or unsafe file {path}")
    raw = path.read_bytes()
    require(raw.endswith(b"\n") and b"\r" not in raw, f"{path}: use LF and end with LF")
    text = raw.decode("utf-8")
    require("\ufeff" not in text, f"{path}: unexpected byte order mark")
    return text


def allowed(ch):
    return (" " <= ch <= "~" or ch in "–’“”•…°" or
            ("\u00c0" <= ch <= "\u00ff" and ch.isalpha()))


def is_url(value):
    url = urlsplit(value)
    return url.scheme == "https" and url.hostname and not re.search(r"[\s<>\[\]]", value)


def check_article(text, title, agency, licence, published, ledger):
    require(len(text.encode()) <= 12000, "over 12,000 bytes")
    lines = text[:-1].split("\n")
    require(lines[0] == "# " + title, "title differs from index")
    require(lines.count("## Source") == 1, "need exactly one Source heading")
    split = lines.index("## Source")
    require(any(lines[1:split]), "missing article body")
    previous_step = 0
    for n, line in enumerate(lines, 1):
        if not line:
            continue
        where = f"line {n}"
        require(line == line.strip(), f"{where}: edge whitespace")
        for ch in line:
            require(allowed(ch), f"{where}: unsupported character {ch!r}")
        require(not re.search(r"[|<>\[\]]|`{3}|\*\*", line), f"{where}: markup or table")
        if n == 1:
            continue
        if re.match(r"[#!*+•>-]|\d+[.)]", line):
            require(re.match(r"(?:##|!|-|[1-9][0-9]?\.) [^ ]", line),
                    f"{where}: invalid line prefix")
        if n <= split:
            step = re.match(r"([1-9][0-9]?)\. ", line)
            if step:
                number = int(step.group(1))
                require(number in (1, previous_step + 1), f"{where}: skipped or repeated step")
                previous_step = number
            require("://" not in line, f"{where}: URL outside Source block")

    block = lines[split + 1:]
    require(len(block) >= 7 and all(block), "incomplete Source section")
    require(is_url(block[2]), "missing original HTTPS URL after title and organisation")
    require(block[-3] == "Source date " + published, "source date differs from index")
    require(re.fullmatch(r"Retrieved \d{4}-\d{2}-\d{2}", block[-2]), "missing retrieval date")
    retrieved = date.fromisoformat(block[-2][10:])
    source_date = date.fromisoformat(published + {4: "-01-01", 7: "-01"}.get(len(published), ""))
    require(source_date <= retrieved, "source date after retrieval")
    # NHS terms 3.6: "adapted" text may not be credited to the NHS website, so those cards say what was done instead.
    require(block[-1] in ("Adapted for a small screen.", "Laid out for a small screen."), "missing layout notice")
    require(block[0] in ledger and block[1] in ledger and published in ledger,
            "source title, organisation or date missing in register")
    require(str(retrieved) in ledger, "retrieval date not in register")
    for value in block:
        if "://" in value:
            require(is_url(value) and value in ledger, f"invalid or unregistered URL {value}")
    # An NHS page may be named without a quotation only as a checked fact, on the line after its title.
    nhs = [i for i, v in enumerate(block) if "//www.nhs.uk/" in v and "Facts only, not its text." not in block[i - 1]]
    if any(line.endswith("(Our note)") for line in lines[:split]):
        say = ("Lines marked Our note are ours, not from the NHS website." if nhs and agency == "NHS" else
               "Lines marked Our note are our own words, not from HSE, the NHS website or the other publishers." if nhs else
               "Lines marked Our note are our own words, not the publisher’s.")
        require(say in block, f"missing the line {say!r}")
    credits = "\n".join(block[3:-3])
    parts = licence.split("+")   # a card with quoted parts under different terms names them all
    for part in parts:
        for phrase in CREDITS[part]:
            if len(parts) > 1 and part == "CC0-1.0":
                phrase = phrase.replace("Original reference text under CC0 1.0.", "our own words, CC0 1.0.")
            require(phrase in credits and phrase in ledger, f"missing credit {phrase!r}")
    if agency == "HSE":
        notice = ("Contains public sector information published by the Health and Safety Executive "
                  "and licensed under the Open Government Licence.")
        require(licence == "OGL-UK-3.0" and notice in credits and notice in ledger,
                "missing HSE attribution")
    if nhs:
        require(licence == "OGL-UK-3.0" and
                block[-1] == "Laid out for a small screen." and
                "Selected sections, order changed, words unchanged." in block and
                f"Information from the NHS website as at {retrieved:%d%m%y}." in block and
                "Information from the NHS website is licensed under the Open Government Licence v3.0." in block,
                "missing dated NHS attribution")


def digest(path, text):
    return hashlib.sha256(text.encode()).hexdigest() + "  " + path + "\n"


def validate(record):
    ledger = read(LIB / "SOURCES.md")
    rights = read(LIB / "LICENSES" / "README.md")
    read(LIB / "README.md")
    require("## Rejected" in ledger and "Rights checked" in ledger, "incomplete sources register")
    require(not SD.is_symlink() and SD.is_dir(), "missing or unsafe SD directory")
    index = read(SD / "index.tsv")
    size = len(index.encode())
    require(size <= 31000, "index must be at most 31,000 bytes")   # the device reads up to 32,768
    rows = index[:-1].split("\n")
    require(rows[0].split("\t") == HEADER and len(rows) > 1, "wrong TSV header or no articles")
    require(len(rows) - 1 <= 200, "at most 200 articles")
    previous = ""
    seen = {"index.tsv"}
    counts = Counter()
    manifest = [digest("index.tsv", index)]
    for i, line in enumerate(rows[1:], 2):
        label = f"index.tsv line {i}"
        fields = line.split("\t")
        require(len(fields) == len(HEADER) and all(f and f == f.strip() for f in fields),
                f"{label}: need eight nonempty, trimmed fields")
        path, category, title, words, region, source, licence, published = fields
        require(all(allowed(c) for f in fields for c in f), f"{label}: unsupported character")
        require(category in CATEGORIES and category >= previous, f"{label}: category or order")
        previous = category
        counts[category] += 1
        require(re.fullmatch(category + r"/[a-z0-9]+(?:-[a-z0-9]+)*\.txt", path)
                and path not in seen, f"{label}: duplicate or unsafe path")
        seen.add(path)
        require(not (SD / category).is_symlink(), f"{path}: unsafe directory")
        require(len(line.encode()) < 419 and len(path) < 64 and len(title.encode()) < 36,
                f"{path}: firmware buffer exceeded")
        require(len(title) <= 34, f"{path}: title over 34 characters")
        require(len(words) <= 120 and re.fullmatch(r"[a-z0-9]+(?: [a-z0-9]+)*", words),
                f"{path}: invalid keywords")
        require(re.fullmatch(r"[A-Z]{2,7}", region), f"{path}: invalid region")
        require(all(part in CREDITS and part in rights and part in ledger for part in licence.split("+")),
                f"{path}: unsupported or undocumented licence")
        require(re.fullmatch(r"\d{4}(?:-\d{2}(?:-\d{2})?)?", published), f"{path}: invalid date")
        require(f"](sd/library/{path})" in ledger, f"{path}: missing from source register")
        require(len(("library/" + path).encode()) <= 80, f"{path}: tar path too long")
        article = read(SD / path)
        try:
            check_article(article, title, source, licence, published, ledger)
        except ValueError as error:
            raise ValueError(f"{path}: {error}") from error
        size += len(article.encode())
        manifest.append(digest(path, article))

    for item in SD.rglob("*"):
        name = item.relative_to(SD).as_posix()
        require(not item.is_symlink() and (name in counts if item.is_dir() else name in seen),
                f"unexpected file, link or folder {name}")
    snapshot = "".join(manifest)
    if record:
        require(not SNAPSHOT.is_symlink(), "unsafe digest file")
        SNAPSHOT.write_bytes(snapshot.encode("ascii"))
    else:
        expected = read(SNAPSHOT)
        if snapshot != expected:
            changes = set(snapshot.splitlines()) - set(expected.splitlines())
            changed = ", ".join(sorted(row.split("  ")[1] for row in changes))
            raise ValueError("snapshot mismatch, review changes before --record: " + (changed or "manifest"))
    print(f"OK: {len(rows) - 1} articles, {size} bytes including {len(index.encode())} index bytes")
    print(", ".join(f"{key} {n}" for key, n in counts.items()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--record", action="store_true", help="replace digest list after manual review")
    try:
        validate(parser.parse_args().record)
    except (OSError, ValueError) as error:
        sys.exit(f"ERROR: {error}")
