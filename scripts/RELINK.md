# Rebuild Peregrine with a modified Arduino core

Peregrine is statically linked with the Arduino-ESP32 core. This archive
contains the application source, the Arduino source used by this firmware,
and the SDK and configuration for the Cardputer-Adv. See the `LICENSE`,
`THIRD_PARTY.md` and `LICENSES` files under `app`. The Arduino LGPL terms
permit modifying the library and debugging the resulting build.

Install Git and Python 3.12. Create and activate a virtual environment as in
the project README, then run these commands from this extracted directory:

```sh
python -m pip install -r app/requirements-build.txt
python relink.py
```

The first build downloads the pinned PlatformIO tools and application libraries.
The result is `app/.pio/build/cardputer_adv_lora1262/firmware.bin`. To modify
the library, edit the files under `framework-arduinoespressif32/cores/esp32`
or its `libraries` directory, run `python relink.py -t clean` and then
`python relink.py` again. Use `python relink.py -t upload` to flash your own
build over USB. See the project README for download mode and recovery.
