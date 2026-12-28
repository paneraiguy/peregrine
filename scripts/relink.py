#!/usr/bin/env python3
"""Build the archived Peregrine source against the Arduino core beside it."""
from configparser import ConfigParser
import os
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parent
app = root / "app"
framework = root / "framework-arduinoespressif32"
if not (framework / "package.json").is_file():
    sys.exit("The Arduino source directory is missing")

config = ConfigParser(interpolation=None)
config.read(app / "platformio.ini", encoding="utf-8")
board = config["env:cardputer_adv_lora1262"]
packages = board["platform_packages"].splitlines()
board["platform_packages"] = "\n".join(
    f"framework-arduinoespressif32 @ symlink://{framework.as_posix()}"
    if "framework-arduinoespressif32" in line else line for line in packages
)
relink_config = app / "platformio-relink.ini"
with relink_config.open("w", encoding="utf-8", newline="\n") as file:
    config.write(file)

# Keep the editable framework separate from any regular PlatformIO installation.
env = {**os.environ, "PLATFORMIO_CORE_DIR": str(root / ".pio-core"),
       "SOURCE_DATE_EPOCH": (root / "SOURCE_DATE_EPOCH").read_text(encoding="ascii").strip()}
sys.exit(subprocess.call([sys.executable, "-m", "platformio", "run", "--project-conf", str(relink_config),
                          *sys.argv[1:]], cwd=app, env=env))
