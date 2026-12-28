#!/usr/bin/env python3
"""The PIN lock and the saved Wi-Fi (src/field_app.cpp, src/store.cpp) on a pretend flash that fails or loses power at every
single step. Hash and cipher are stand-ins: this checks what is kept when, not the cryptography."""
import os, subprocess, sys, tempfile
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
app, store = open(f"{R}/src/field_app.cpp").read(), open(f"{R}/src/store.cpp").read()
def cut(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]
code = (open(f"{R}/tests/lock/stubs.h").read()
        + cut(store, "static bool readFile(", "// ---- prefs ----")
        + cut(app, "struct LockFile {", "// ================================================================ low power")
        + open(f"{R}/tests/lock/cases.h").read())
with tempfile.TemporaryDirectory() as d:
    open(f"{d}/t.cpp", "w").write(code)
    subprocess.check_call(["clang++", "-std=c++17", "-O2", "-g", "-w", "-fsanitize=address,undefined", f"{d}/t.cpp", "-o", f"{d}/t"])
    sys.exit(subprocess.call([f"{d}/t"]))
