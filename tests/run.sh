#!/usr/bin/env bash
# Everything that can be checked without the device.
set -euo pipefail   # one command a line: in "a && b" a failing a goes unnoticed
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
clang++ -std=c++17 -Wall -Wextra -g -fsanitize=address,undefined src/field/*.cpp tests/field/test.cpp -o "$T/field"
"$T/field"
python3 tests/lock/run.py
python3 tests/help/run.py
clang++ -std=c++17 -O1 -g -fsanitize=address,undefined tests/maps/pack_test.cpp src/field/pack.cpp -lz -o "$T/pack"
python3 tests/maps/make_small.py "$T/tiles" "$T/small.pmap"
"$T/pack" "$T/small.pmap" "$T/tiles"
uv run -q --with pillow python tests/hall/run.py
python3 tests/hall/widths.py
uv run -q tools/maps/test_maps.py
if [ -f tools/library/check.py ]; then python3 tools/library/check.py; fi
