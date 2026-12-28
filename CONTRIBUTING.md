# Working on this code

This repository is meant to be public: **no personal data, private addresses, names of machines or real locations**, in files or commits.

- `src/field/`: pure logic (geo, sun, check-ins, stores, trail, library, tar). No hardware headers. Tests: `tests/run.sh`.
- `src/hall/`: drawing into 240x45 strips, no hardware headers. `tests/hall/run.py` renders every screen into `docs/ui`.
  Draw code runs three times a frame and must not change state: gather data in a `prepare` function.
- `src/field_app.*`: services (files, SD card, GPS use, lock, light sleep). `src/ui_field.*`: the new apps' screens.
  `src/ui_screens.cpp`: mesh screens, settings, home and dispatch. `src/fetch.*`: library download, runs alone after a restart.
- The mesh engine is MeshCore's own companion code, compiled unmodified. Its files on flash are not ours to change.
- Memory: no PSRAM. Allocate only while an app is open, check for NULL, free in `fieldChange()`.
- Nothing may block `loop()` for long: the radio waits. SD access goes through `sdOpen()`/`sdClose()`; one file open at a time.
- The product name is in one place: `PRODUCT_NAME` and `PRODUCT_TITLE` in `src/hall/hall_view.h` (plus README and web page).
- Safety texts in `library/` come from their sources. Don't write or "improve" medical advice.
- The device must never claim more than it knows: "sent" is not "heard", and an "I'm OK" is only ever sent by a person.
- Library releases: `tools/library/publish.py`, always to the release tagged `library`. Maps: the release tagged `maps`. The signing key is not in the repository.
