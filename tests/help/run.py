#!/usr/bin/env python3
"""The call for help (src/field_app.cpp) with a pretend radio, GPS, storage and clock: what goes out, when, and what is left after a restart."""
import os, subprocess, sys, tempfile
R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
app = open(f"{R}/src/field_app.cpp").read()
def cut(a, b, start=0):
    i = app.index(a, start)
    return app[i:app.index(b, i)]
state = cut("struct HelpState {", "static bool roster_dirty;")
calls = cut("static uint32_t helpGap()", "void fieldOnChannelText(")
loop = cut("  if (help.active) {\n    if (help_wait_fix", "  static uint32_t next;", app.index("static void checkinLoop() {"))
retry = cut("  static uint32_t save_at;", "  if (help.active) {", app.index("static void checkinLoop() {"))
boot = cut('  if (!fileLoad("/help"', "\n}", app.index("void fieldBegin() {"))
code = open(f"{R}/tests/help/stubs.h").read() + state + calls + "static void helpLoop() {\n  uint32_t ms = millis();\n" + retry + loop + "}\nstatic void helpBoot() {\n" + boot + "\n}\n" + open(f"{R}/tests/help/cases.h").read()
with tempfile.TemporaryDirectory() as d:
    open(f"{d}/t.cpp", "w").write(code)
    subprocess.check_call(["clang++", "-std=c++17", "-g", "-w", "-I", f"{R}/src/field", "-fsanitize=address,undefined", f"{d}/t.cpp", f"{R}/src/field/checkin.cpp", "-o", f"{d}/t"])
    sys.exit(subprocess.call([f"{d}/t"]))
