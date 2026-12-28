# Peregrine

![Peregrine](docs/ui/00-splash.png)

Off-grid firmware for the [M5Stack Cardputer-Adv](https://docs.m5stack.com/en/core/Cardputer-Adv) with the
[Cap LoRa-1262](https://docs.m5stack.com/en/cap/Cap_LoRa-1262): text your group without phones or internet, see who has checked in, find
your way back, and look things up when nothing else works.

> **Test version, not a lifeline.** Messages only arrive if someone, or a repeater, is in range. Never make this your only way
> to call for help. If you can reach emergency services by phone (999, 112, 911), a satellite device or a personal locator beacon, do that first.
> **You use it at your own risk: [no warranty, no liability, not medical advice](#no-warranty-no-liability).**

| | | |
|---|---|---|
| ![Mesh](docs/ui/01-home-mesh.png) | ![Check-in](docs/ui/93-checkin.png) | ![Map](docs/ui/50-map.png) |
| ![Guide](docs/ui/40-guide.png) | ![Library](docs/ui/90-guide-burns.png) | ![Stores](docs/ui/44-stores.png) |

*Drawn by the firmware's own code with sample data.*

## What it does

- **Mesh:** works with MeshCore networks. Channels, private messages and room servers, with or without a phone.
- **Check-in:** one key sends "I'm OK" to your group with your battery and, in a private channel, your position. **H** twice calls for
  help and keeps repeating it: every 10 minutes for the first hour, then every 30, until you press **C** twice. In a public channel it
  carries no position; in a private one, a position more than a minute old says how old it is. Set the same schedule on every device (**T** in Check-in): each one then warns about people it has heard from
  before who miss it. The messages are plain words, so friends using any MeshCore app can read them. It never says you're OK by itself.
- **Trail:** records breadcrumbs (GPX files on the SD card), guides you back the way you came, saves places and meeting points, and shows offline maps.
  There's no compass in the device, so the arrow works while you walk.
- **Library:** first aid, water, shelter, radio and more, from sources that allow sharing, plus a few guides of our own. Type to search. See [library/](library/).
- **Stores:** what you have, what to eat first, and how many days it lasts. **S** opens the UK government's three-day list: add what you have,
  mark what you used, and see what is still to get. Or [use your own list](#use-your-own-lists).
- **Tools:**
  - *Where am I*: your Ordnance Survey grid reference in big letters (latitude and longitude outside Britain), to read out or send to your group.
  - *Incident report*: what, where, hazards, people hurt, help needed. Sent to your group in plain words. It does not reach the emergency services.
  - *Timers* (six, they ring while the device is on), a *logbook* with time and place (`logbook.csv` on the SD card), *will I make it back* before
    dark, *lightning distance*, a *movement alarm*, *level and solar panel angle*, and *how long will a battery last*.
  - Torch, SOS light and sound, sunrise, sunset and moon, a red screen for the dark, and a radio coverage log.
- **PIN lock,** with an optional second code that wipes the device.

## The first five minutes

You need a Cardputer-Adv, the Cap LoRa-1262 with its antenna fitted, a microSD card (FAT32), and somebody else with a MeshCore device.

1. **Move around:** the four arrow keys (`;` up, `.` down, `,` left, `/` right), **Enter** to open and the **`` ` ``** key at the top left to go back.
2. **Set it up:** a name (people nearby see it), your time zone and your radio region. It must be the region everyone else near you uses.
3. **Fill the card:** **Library**, then **D**, for the guides. **Trail > Get maps** for maps. Both need Wi-Fi once, and nothing after that.
4. **Make a private group:** in **Mesh** press **A** and give it a name without a `#`, then press Enter at the key to have one made. The device
   shows it. On every other device do the same, with the same name, and type in that key. (**K** in Mesh shows it again.) A name *with* a `#` is
   a public channel: anyone who knows the name can read it.
5. **Choose it in Check-in:** press **G** and pick the group. Then **O** says you're OK, and "heard by" shows that somebody's radio passed it on.
   Try this at home, with everyone, before you need it.

The top button, **G0**, tells nearby devices you are there. Hold it for three seconds to switch off.

## Use it with your phone (optional)

Peregrine does everything on its own. If you'd rather type on a phone, the free
[MeshCore app](https://meshcore.io) for iPhone and Android can use the Cardputer as its radio over Bluetooth: the phone needs no signal.

1. On the Cardputer, **Settings > Mesh radio** must be on (antenna fitted) and **Settings > Bluetooth** on. Unlock the device.
2. Open the MeshCore app and connect from there, not from the phone's Bluetooth settings. Pick the device called `MeshCore-` and your name
   (straight after the first set-up, switch the Cardputer off and on once so that it uses your name).
3. If it asks for a PIN, type the six digits shown at **Settings > Phone app PIN**. They change at each start until you set your own in
   the app. A phone you have already paired normally reconnects without asking.

## Install

Use an **M5Stack Cardputer-Adv**, a **Cap LoRa-1262 with its antenna fitted**, and
a FAT32 microSD card for maps, guides and updates. The regional setting lives
under **Settings > Region**. Pick the region where you use the radio.

If you have no antenna, press **R** at the last step of first setup to leave the
radio off. For an existing installation, switch **Settings > Mesh radio** off
before installing again without the antenna. A saved radio setting can carry over
and resume transmitting on startup.

### With Launcher

Download the `peregrine-0.1.0-beta.1.bin` file from
[Releases](https://github.com/paneraiguy/peregrine/releases) and copy it onto the
microSD card. In [Launcher](https://github.com/bmorcelli/Launcher), open **SD**,
select the file and choose **Install** for a new installation or **Update** for
the existing Peregrine entry. Back up the card and keep the previous firmware
image before installing.

### With a USB cable

Use a USB-C data cable. Download the beta `.bin` and the matching `.sha256` from
[Releases](https://github.com/paneraiguy/peregrine/releases). Check the downloaded
file against that checksum before flashing. Use
`shasum -a 256 peregrine-0.1.0-beta.1.bin` on macOS,
`sha256sum --check peregrine-0.1.0-beta.1.sha256` on Linux, or
`Get-FileHash peregrine-0.1.0-beta.1.bin -Algorithm SHA256` in PowerShell.
The commands below expect the file in your current folder.

On macOS or Linux, create a Python 3.12 virtual environment:

```sh
python3.12 -m venv .venv
source .venv/bin/activate
python -m pip install "esptool>=5,<6"
```

On Windows in PowerShell:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install 'esptool>=5,<6'
```

To enter download mode, disconnect the cable and turn the side power switch off.
Hold **G0**, plug the USB cable into the Cardputer, then release **G0** after
two or three seconds. The screen stays dark in this mode. Flash the image:

```sh
python -m esptool --chip esp32s3 write-flash 0x0 peregrine-0.1.0-beta.1.bin
```

In PowerShell, use `.\.venv\Scripts\python.exe` in place of `python`. If automatic
port selection fails, add `--port` before `write-flash`. Typical ports are
`/dev/cu.usbmodem1101` on macOS, `/dev/ttyACM0` on Linux, or `COM3` on Windows.
Use the actual port shown by your computer. On Linux, your account also needs
permission to open the USB serial device.

After flashing, unplug the cable, turn the device off and on, and follow setup
on the screen. Flashing at `0x0` replaces the existing bootloader and partition
table, including Launcher if installed. A cable update over an earlier
standalone Peregrine with the same layout should keep SPIFFS settings, identity
and messages. It resets Bluetooth pairing, so pair the phone again.

### Build from source

Install Git and Python 3.12 and open a terminal in the firmware repository.
The first build downloads the pinned dependencies.

macOS and Linux:

```sh
python3.12 -m venv .venv
source .venv/bin/activate
python -m pip install -r requirements-build.txt
pio run
```

Windows in PowerShell:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements-build.txt
.\.venv\Scripts\pio.exe run
```

The build writes the app image under `.pio/build/cardputer_adv_lora1262/`.
For a merged release image and checksum, run `./scripts/package.sh` with Bash.
Use the merged image for the USB command above or for Launcher.

### The library

In the Library app press **D** (later **Fn+D**), and enter a 2.4 GHz Wi-Fi network. The device restarts and asks which topics you want: tick
them with **Enter** (**A** for all), then press **D**. It checks our signature and puts them on the SD card. Come back any time to add or drop topics.
**Fn+R** shows all guides, or leaves out those for the other country (US or UK). It tells you when it hides something you searched for. Without Wi-Fi, unzip `library.zip` from the
[library release](https://github.com/paneraiguy/peregrine/releases/tag/library) onto a FAT32 card, so that it has a folder called `library`.

### Updates

**Settings > Check for updates** uses 2.4 GHz Wi-Fi when you ask. It can
update the library, check for newer maps and save verified firmware to the
SD card as `peregrine-<version>.bin`. **Trail > Get maps** installs map updates.

- **Alpha 4–6:** the firmware stays on the card. Install it with Launcher or
  by USB.
- **Alpha 7:** a cable installation may offer to install the download itself.
  Nobody has proven that on a device yet. If you'd rather not be the first, say
  no and use the USB instructions above.
- **With Launcher:** restart into Launcher and choose **SD > Update** for the
  current Peregrine entry.
- **Standalone Peregrine:** on versions that offer self-installation, it can
  install to the other flash slot if the bootloader and partition table match.
  If the file stays on the card, use the USB instructions. Keep the device
  powered until the installation and reboot finish.

### Recovery and switching firmware

A self-installed update is confirmed after it has run for about 30 seconds.
If the device resets before confirmation and the old image is still available,
the bootloader can fall back to it on the next boot. If the screen stays stuck,
power cycle once. Use USB download mode and reflash a known working image if it
still fails to start. Going back from beta to alpha may reopen first setup and
reset local preferences.

To go back to another firmware, select it in Launcher if it is still available.
For a standalone install, use that firmware's Cardputer-Adv installer and
instructions. For factory firmware, use the official
[M5Stack M5Burner tool](https://docs.m5stack.com/en/download). Back up your SD
card first. A different firmware or an erase installation may replace settings,
pairings and messages stored in flash.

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

**What you want to have: `mylist.csv`.** Your own checklist instead of the UK government's. One thing a line: `name,kind,how many,note`.

```
Drinking water,water,60,Two weeks for two
Food,food,14,Two weeks
Gas canister,other,4,Fits the camping stove
Water filter
```

- **Kind** is `other` if you leave it out. **How many** is a whole number up to 9999, 1 if you leave it out.
- One line of kind `water`: litres, compared with **all** the water in Stores, whatever it is called. One line of kind `food`: days, compared with how long
  all the food in Stores lasts.
- Pet food and water for pets are kind `other`. Everything else counts when something with **the same name** is in Stores. Each name once, up to 21 letters (fewer with accents). The note, up to 35, is
  shown when you add the thing.
- Up to 60 lines and 20 KB. Put quotes around text with a comma in it. Lines it can't use are left out, and it tells you how many.

Open Stores and press **S**: your list comes up, with what you have and what is still to get. **Enter** adds a thing, **U** takes one away, **L** switches
between your list and the UK one. To change the list, change the file and open it again. The wipe code deletes this file too.

## MeshCore or Meshtastic?

They can't hear each other, and one radio can only listen to one of them. This firmware speaks MeshCore. To use Meshtastic on the same
device, install both with [Launcher](https://github.com/bmorcelli/Launcher) and pick one at start-up. It is a separate project, not included here.

## Privacy: what it does and doesn't protect

- Messages in private channels and direct messages are encrypted by MeshCore. **Public and `#` channels can be read by anyone.** Check-ins
  sent to those leave out your position. Radio signals can always be located.
- Anyone with a channel's key can send under any name in it.
- **The PIN keeps people out of the screens. It is not encryption:** someone with a cable and some skill can read the device's memory.
  The one exception is a [saved Wi-Fi network](#saved-wi-fi).
- The wipe code erases the device, and the tracks, stores files, your own checklist and the logbook on the SD card. The library and maps stay. If the card is missing or can't be
  written, the device says so after the restart. Erased files on SD cards can sometimes be recovered.
- The PIN does not protect the SD card: anyone can take it out and read your trails, lists and logbook.
- While locked, Bluetooth is off, so the phone app disconnects.
- If storage is damaged and the PIN can no longer be read, the device stays locked. Restart it first. If that doesn't help, **X** twice erases
  messages and settings and starts again; maps and guides stay on the card.
- Without a PIN, whoever finds the device can read everything on it.

## Keys

`;` `.` `,` `/` are the arrows (with **Fn** while typing), `` ` `` goes back, **Enter** opens, **1** to **7** jump to an app from the home screen.
Hold **G0** for three seconds to switch off.

## Status: beta, and I'd love your feedback

I have tested this version on my own Cardputer-Adv with the Cap LoRa-1262: messages, check-ins, maps, trails, the tools and the phone app over
Bluetooth. That is **one device and one person**, so please try it and [tell me](https://github.com/paneraiguy/peregrine/issues) what works and what
doesn't. "It works fine on mine" is useful too.

What I'd most like to hear about:

- **Bluetooth, the map and a trail recording at the same time.** This is where memory is tightest. It has been fine for me. If yours restarts or
  says "Not enough memory", turn **Settings > Bluetooth** off while you record, and please open an issue.
- **Range**, and how well check-ins get through real repeaters.
- **Battery life** over a day or more, with and without the power saver (off by default).
- **Updates that install themselves** after a cable installation. I use Launcher, so this path has not been proven on a device.
- Anything in a guide that is wrong, unclear or missing for your country. The first aid guides have not been checked by a doctor.

A photo of the screen and the version (**Settings > About**) are enough for a report. Leave out your position and your channel keys.

The calculations and screens are also tested on a computer (`tests/`).

## No warranty, no liability

Peregrine is a free hobby project, given away in the hope that it is useful. By using it you accept this:

- **As it is.** There is no warranty of any kind, express or implied, including that it works, keeps working, is accurate, is secure or fits any purpose.
- **It can fail** without notice: messages lost or late, a wrong or missing position, wrong times, radio interference, an empty battery, lost data. Don't
  rely on it for anyone's safety. It is not an emergency service, not a medical device, not a navigation instrument and not an alarm system.
- **Not professional advice.** The library is general information collected from public sources and, where it says so, written for this project. It is not
  medical, legal, electrical or other professional advice, no doctor or other professional has approved this selection, and it may be incomplete, out of
  date or wrong for your situation. Get trained help whenever you can. Do a first-aid course before you need one.
- **You are responsible** for how you use it, and for the radio, antenna, battery and privacy rules where you are.
- **No liability.** As far as the law allows, the authors and contributors are not liable for any injury, loss, damage or claim arising from the firmware,
  the library, the maps or anything else here, or from not being able to use them. Nothing here excludes liability that the law does not let anyone
  exclude, and your rights as a consumer stay as they are.

The software licence says the same in its own words: [LICENSE](LICENSE).

## Credits and licences

MIT, see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Built on [Bruce's MeshCore for Cardputer ADV](https://github.com/zbruceli/meshcore_cardputer) v0.6.2 by zbruceli and
[MeshCore](https://github.com/meshcore-dev/MeshCore), both MIT. Not affiliated with or endorsed by either, by M5Stack, or by the Meshtastic
project. Meshtastic® is a registered trademark of Meshtastic LLC. Fonts: Barlow Condensed and Silkscreen, SIL OFL 1.1 (`assets/fonts`).
Map data © OpenStreetMap contributors, ODbL. The library's articles keep their own licences: [library/SOURCES.md](library/SOURCES.md).
