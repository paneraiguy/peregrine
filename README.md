# Peregrine

![Peregrine](docs/ui/00-splash.png)

Off-grid firmware for the [M5Stack Cardputer-Adv](https://docs.m5stack.com/en/core/Cardputer-Adv) with the
[Cap LoRa-1262](https://docs.m5stack.com/en/cap/Cap_LoRa-1262): text your group without phones or internet, see who is safe, find
your way back, and look things up when nothing else works.

> **Alpha: unfinished and barely tested on real hardware. Not a lifeline.** Messages only arrive if someone, or a repeater, is in range. Never make this your only way
> to call for help. If you can reach emergency services by phone (999, 112, 911), a satellite device or a personal locator beacon, do that first.

| | | |
|---|---|---|
| ![Mesh](docs/ui/01-home-mesh.png) | ![Check-in](docs/ui/42-people.png) | ![Map](docs/ui/50-map.png) |
| ![Guide](docs/ui/40-guide.png) | ![Library](docs/ui/49-reader-1.png) | ![Stores](docs/ui/44-stores.png) |

*Drawn by the firmware's own code with sample data.*

## What it does

- **Mesh:** works with MeshCore networks. Channels, private messages and room servers, with or without a phone.
- **Check-in:** one key sends "I'm OK" to your group with your battery and, in a private channel, your position. **H** twice calls for
  help and keeps repeating it. Set a schedule and everyone's device warns about people who miss it. The messages are plain words, so
  friends using any MeshCore app can read them. It never says you're OK by itself.
- **Trail:** records breadcrumbs (GPX files on the SD card), guides you back, saves places and meeting points, and shows offline maps.
  There's no compass in the device, so the arrow works while you walk.
- **Library:** first aid, water, shelter, radio and more, from sources that allow sharing. Type to search. See [library/](library/).
- **Stores:** what you have, what to eat first, and how many days it lasts. **S** opens the UK government's three-day list: add what you have,
  mark what you used, and see what is still to get. Or [read in your own](#use-your-own-lists).
- **Tools:** torch, SOS light and sound, sunrise, sunset and moon, a red screen for the dark, and a radio coverage log.
- **PIN lock,** with an optional second code that wipes the device.

## Use it with your phone (optional)

Peregrine does everything on its own. If you'd rather type on a phone, the free
[MeshCore app](https://meshcore.io) for iPhone and Android can use the Cardputer as its radio over Bluetooth: the phone needs no signal.

1. On the Cardputer, **Settings > Mesh radio** must be on (antenna fitted) and **Settings > Bluetooth** on. Unlock the device.
2. Open the MeshCore app and connect from there, not from the phone's Bluetooth settings. Pick the device called `MeshCore-` and your name
   (straight after the first set-up, switch the Cardputer off and on once so that it uses your name).
3. If it asks for a PIN, type the six digits shown at **Settings > Phone app PIN**. They change at each start until you set your own in
   the app. A phone you have already paired normally reconnects without asking.

## Install

You need the Cap's **antenna fitted before it transmits**: without one it can damage the radio. No antenna to hand? At the last step of the
set-up press **R** and the radio stays off. **Settings > Mesh radio** turns it on and off later, for example on a flight.

**Installing again keeps your settings.** If the radio was on before, it comes back on at the first start without asking. Before you
reinstall without an antenna, turn **Settings > Mesh radio** off, or use **Settings > Factory reset** (this erases everything).

- **With a cable:** download the `.bin` from [Releases](https://github.com/paneraiguy/peregrine/releases) and write it at address `0x0`,
  for example with `esptool.py --chip esp32s3 write_flash 0x0 peregrine-<version>.bin`. This replaces what is on the device.
- **With [Launcher](https://github.com/bmorcelli/Launcher):** copy the release `.bin` to the SD card and install it from there.
- **Build it:** `pip install platformio`, then `pio run -t upload`.

Pick your region at first start. It's a plain setting (Settings > Region), so change it when you travel: you are responsible for following
the rules where you are.

### The library

In the Library app press **D** (later **Fn+D**), and enter a 2.4 GHz Wi-Fi network. The device restarts and asks which topics you want: tick
them with **Enter** (**A** for all), then press **D**. It checks our signature and puts them on the SD card. Come back any time to add or drop topics.
**Fn+R** shows all guides, or leaves out those for the other country (US or UK). It tells you when it hides something you searched for. Without Wi-Fi, unzip `library.zip` from the
[library release](https://github.com/paneraiguy/peregrine/releases/tag/library) onto a FAT32 card, so that it has a folder called `library`.

### Updates

**Settings > Check for updates** joins a 2.4 GHz Wi-Fi network, and only when you ask. The library is installed or updated in place. New firmware is
checked against our signature and saved to the SD card as `peregrine-<version>.bin`. Then:

- **Installed with a cable** (Peregrine has the device to itself): it asks, installs the new version into the other half of the flash and restarts. If that can't run for half a
  minute, the device is set up to go back to the old one. Not yet tried on a real device. Settings and messages aren't part of that: they stay as they are.
- **Installed with a launcher:** it never touches the flash, because your other firmware may be there. Restart, open the launcher and install
  the file from the SD card.

Both use the same file, and you can always download it from [Releases](https://github.com/paneraiguy/peregrine/releases) yourself.
It tells you when newer maps are
out; **Trail > Get maps** fetches them.

### Saved Wi-Fi

Add your network at **Settings > Saved Wi-Fi**, or say yes when Peregrine asks after a download question. If you don't, it is used once
and forgotten. It keeps one network, inside the
device and never on the SD card, and never shows the password again. Press Enter twice on
**Settings > Saved Wi-Fi** to forget it, then once more to add another. Changing or
removing the PIN forgets it too, and so do the wipe code and a factory reset. Erased data can sometimes be recovered from memory by an expert.

- **With a PIN lock** it is encrypted with a key made from your PIN, so it is only as strong as the PIN: four digits can be guessed in
  no time by someone who copies the device's memory. Use eight or more letters and digits if that matters to you. Set the PIN before
  you save a network.
- **Without a PIN** anyone who has the device, a cable and some skill can read it.
- Safest of all: use a guest network or your phone's hotspot.

### Maps

**Trail > Get maps** lists ready-made maps for parts of Britain. Tick the ones you want and press **D**. Each is 15 to 60 MB; plug the device in.
You can stop with **Del**; next time it normally carries on from there. Tick one that is on the card already to fetch it again. Or download the `.pmap` files from the
[maps release](https://github.com/paneraiguy/peregrine/releases/tag/maps) and copy them into a folder called `maps` on the card. Anywhere else in the
world, make your own on a computer from free OpenStreetMap data: see [tools/maps](tools/maps/README.md).

### Use your own lists

You don't have to type your supplies on the little keyboard. Make a list in a spreadsheet or a text editor, save it as CSV and put it on the SD card,
**at the top level, not in a folder**.

**What you have: `stores.csv`.** One thing a line: `name,kind,quantity,size of each,best before`. Kind is `water` (litres each, such as 2 or 0.5),
`food` (kcal each) or `other`. Best before is year-month, or empty.

```
Bottled water 2 L,water,12,2,2027-06
Tinned beans,food,20,350,2026-03
Torch,other,1,0,
```

Then open Stores and press **I** to read it in. Reading the same file twice adds everything twice. **E** saves what is on the device as `stores-saved.csv`,
to edit or keep; rename it to `stores.csv` to read it back in.

## MeshCore or Meshtastic?

They can't hear each other, and one radio can only listen to one of them. This firmware speaks MeshCore. To use Meshtastic on the same
device, install both with [Launcher](https://github.com/bmorcelli/Launcher) and pick one at start-up. It is a separate project, not included here.

## Privacy: what it does and doesn't protect

- Messages in private channels and direct messages are encrypted by MeshCore. **Public and `#` channels can be read by anyone.** Check-ins
  sent to those leave out your position. Radio signals can always be located.
- Anyone with a channel's key can send under any name in it.
- **The PIN keeps people out of the screens. It is not encryption:** someone with a cable and some skill can read the device's memory.
  The one exception is a [saved Wi-Fi network](#saved-wi-fi).
- The wipe code erases the device, and the tracks and stores files on the SD card. Erased files on SD cards can sometimes be recovered.
- While locked, Bluetooth is off, so the phone app disconnects.
- Without a PIN, whoever finds the device can read everything on it.

## Keys

`;` `.` `,` `/` are the arrows (with **Fn** while typing), `` ` `` goes back, **Enter** opens, **1** to **7** jump to an app from the home screen.
Hold **G0** for three seconds to switch off.

## Status

Every calculation and screen is tested on a computer (`tests/`), but the apps have **not yet been proven on a real device**. The power
saver is experimental and off by default. Battery life has not been measured.

## Credits and licences

MIT, see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Built on [Bruce's MeshCore for Cardputer ADV](https://github.com/zbruceli/meshcore_cardputer) v0.6.2 by zbruceli and
[MeshCore](https://github.com/meshcore-dev/MeshCore), both MIT. Not affiliated with or endorsed by either, by M5Stack, or by the Meshtastic
project. Meshtastic® is a registered trademark of Meshtastic LLC. Fonts: Barlow Condensed and Silkscreen, SIL OFL 1.1 (`assets/fonts`).
Map data © OpenStreetMap contributors, ODbL. The library's articles keep their own licences: [library/SOURCES.md](library/SOURCES.md).
