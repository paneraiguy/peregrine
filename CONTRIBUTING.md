# Working on this code

Keep private locations, contact information and machine details out of files,
screenshots and commits. Use public landmarks or made-up data for examples.

## Build and test

See [the build instructions](README.md#build-from-source) for Git, Python 3.12
and the pinned PlatformIO installation.

The host suite needs Bash, Clang with address and undefined-behaviour
sanitizers, zlib development headers, Python 3.12 and
[uv](https://docs.astral.sh/uv/getting-started/installation/). On macOS,
the Xcode Command Line Tools supply Clang and zlib. On Debian or Ubuntu,
install `clang` and `zlib1g-dev`. On Windows, run the host suite in WSL
with those Linux packages. The firmware build also runs from native PowerShell.

```sh
./tests/run.sh
```

The Hall tests render in a temporary folder. To refresh the screenshots after a
visible change, deliberately run:

```sh
uv run --with pillow python tests/hall/run.py --update-screenshots
```

Library validation uses the standard library. Use `python3 tools/library/check.py`
on macOS/Linux or `py -3 tools/library/check.py` in PowerShell. The optional online
comparison needs curl and Poppler's `pdftotext` on PATH. On PowerShell use the
actual curl executable, which Python starts directly.

## Code

- `src/field/` is portable logic. `src/hall/` draws 240 × 45 strips without
  hardware headers. Drawing runs three times per frame, so gather state once
  in a prepare function.
- `src/field_app.*` contains the device-side services and `src/ui_field.*`
  draws their screens. `src/ui_screens.cpp` handles the mesh screens, settings
  and home. `src/fetch.*` handles downloads after a restart.
- The MeshCore companion engine builds from the pinned upstream commit.
- The device has no PSRAM. Check allocations and release app state in
  `fieldChange()`. Keep the loop responsive to the radio. Use
  `sdOpen()` and `sdClose()` around SD access, one file at a time.
- Preserve what the device actually knows. A sent message may go unheard, and
  only a person can send an “I'm OK” check-in.
- Safety texts in `library/` come from their sources, word for word where the licence allows it. Don't write or "improve"
  medical advice. The one exception: a short, factual line from a named current guideline whose words we may not copy. Mark it
  "(Our note)" in a quoted card, name the guideline, and have a second person check it. See the
  [library editing and source guide](library/README.md).

## Stage a release

Run `./scripts/package.sh` once for the release image and SHA-256 file. Use
`python3 scripts/release_source.py --version 0.1.0-beta.1` to produce its notice
and relink archives. The same merged image goes to [Releases](https://github.com/paneraiguy/peregrine/releases),
Launcher, and the firmware signing step. The GitHub release and Pages workflows
run by hand against the intended tag. Ordinary builds and pull requests run tests.

The library and map signing tool is `tools/library/publish.py`. Set
`LIBRARY_VERSION` to a date greater than the current published version and stage
the library files and licence ZIP together. For a map refresh, set each changed
map's date explicitly and regenerate the signed catalogue. Keep the existing
signing key under the legacy `prepper-firmware` user config directory, or point
`LIBRARY_KEY_FILE` to the same key at its new location. Never commit the key.
