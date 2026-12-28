#!/usr/bin/env python3
"""Measures the messages in the source with the real fonts: a message that is cut off can lose the word that matters.
Checks text written out in full (not text put together while running)."""
import re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# (what, font, pixels, pattern for the call, which of its strings)
S = r'"((?:[^"\\]|\\.)*)"'
found = []
for p in sorted((ROOT / "src").rglob("*.cpp")):
    text = p.read_text()
    for m in re.finditer(r'\b(toast|uiBare|uiYes|finish|bigIs|drawFooter)\(', text):
        depth, i, quoted = 1, m.end(), False     # to the bracket that closes the call
        while depth and i < len(text):
            c = text[i]
            if quoted: i += c == "\\"; quoted = c != '"' if c != "\\" else True
            elif c == '"': quoted = True
            elif c == "(": depth += 1
            elif c == ")": depth -= 1
            elif c == "{" and m[1] == "toast": break
            i += 1
        args, line = text[m.end():i - 1], text.count("\n", 0, m.start()) + 1
        parts, depth, quoted, start = [], 0, False, 0   # the arguments
        j = 0
        while j < len(args):
            c = args[j]
            if quoted:
                if c == "\\": j += 1
                elif c == '"': quoted = False
            elif c == '"': quoted = True
            elif c in "({[": depth += 1
            elif c in ")}]": depth -= 1
            elif c == "," and not depth: parts.append(args[start:j]); start = j + 1
            j += 1
        parts.append(args[start:])
        if m[1] == "drawFooter" and len(parts) > 1:   # both ends share one line: the longest of each together
            ends = [max((s for s in re.findall(S, p) if "\\" not in s and "%" not in s), key=len, default="") for p in parts[1:3]]
            found.append(("foot", f"{p.relative_to(ROOT)}:{line}", "\t".join(ends)))
        for n, part in enumerate(parts):
            for s in re.findall(S, part):
                kind = {"toast": "toast", "finish": "detail"}.get(m[1])
                if m[1] in ("uiBare", "uiYes"): kind = "headline" if n == 0 else "detail"
                if m[1] == "bigIs": kind = "big" if n else None
                if m[1] == "drawFooter": kind = None
                s = s.replace('\\"', '"').replace("\\xC2\\xB0", "\u00b0")
                if kind and s and "%" not in s and "\\" not in s: found.append((kind, f"{p.relative_to(ROOT)}:{line}", s))
for p in (ROOT / 'src').glob('*.cpp'):   # chosen first, shown later
    for n, line in enumerate(p.read_text().splitlines(), 1):
        for a, kind in ((r'\bwhy = ', 'toast'), (r'strcpy\(me_detail, ', 'foot')):
            for m in re.finditer(a + r'[^;]*', line):
                found += [(kind, f'{p.relative_to(ROOT)}:{n}', s) for s in re.findall(S, m[0]) if '%' not in s and '\\' not in s]
C = r'''
#include "%s/src/hall/hall_view.h"
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
using namespace hall;
int main() { std::string k, w, s; int bad = 0, n = 0, foot = 0; std::string at;
  while (std::getline(std::cin, k) && std::getline(std::cin, w) && std::getline(std::cin, s)) { n++;
    const Font& f = k == "headline" || k == "big" ? BODY : LABEL; size_t tab = s.find('\t'); int px = tab == std::string::npos ? textWidth(f, s.c_str()) : textWidth(f, s.substr(0, tab).c_str()) + 8 + textWidth(f, s.substr(tab + 1).c_str()), max = k == "toast" ? 205 : k == "big" ? 224 : k.substr(0, 4) == "foot" ? 224 : 165;
    if (px > max) { bad++; printf("%%s: \"%%s\" is %%d px wide, %%d fit (%%s)\n", w.c_str(), s.c_str(), px, max, k.c_str()); } }
  printf("%%d messages measured, %%d too wide\n", n, bad); return bad != 0; }
''' % ROOT
with tempfile.TemporaryDirectory() as d:
    Path(d, "w.cpp").write_text(C)
    subprocess.run(["clang++", "-std=c++17", "-O1", "-w", f"{d}/w.cpp", ROOT / "src/hall/hall_gfx.cpp", ROOT / "src/hall/hall_view.cpp", ROOT / "src/field/library.cpp", "-o", f"{d}/w"], check=True)
    sys.exit(subprocess.run([f"{d}/w"], input="".join(f"{a}\n{b}\n{c}\n" for a, b, c in found), text=True).returncode)
