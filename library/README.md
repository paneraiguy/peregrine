# Pocket library for prolonged outages

These 187 text guides assume that phones, broadband and shops may be unavailable, and that nobody knows when help will arrive. Search for what you see, such as `blood`, `not breathing`, `no flush`, `no phone`, `no heat`, `power cut` or `battery`. Read the country and the conditions on the card before acting. A warning can change whether a step applies.

**Use at your own risk.** This is general information, not medical or other professional advice. No doctor has approved it. See [no warranty, no liability](../README.md#no-warranty-no-liability).

**Get qualified help as soon as you can.** Some emergencies are fatal without it. [No phone - get help UK](sd/library/signals/help.txt) covers other networks, in-person help, a written relay, satellite, mesh, emergency text and the coast. Radio and mesh messages can go unheard. Keep a paper plan for a flat battery. Follow responders and local authorities when available.

**Information from the NHS website is licensed under the [Open Government Licence v3.0](https://www.nationalarchives.gov.uk/doc/open-government-licence/version/3/).** Contains public sector information licensed under the Open Government Licence v3.0.

## Put it on the card

1. Copy the inner [library folder](sd/library/) from this repository's `library/sd/` directory to the root of the SD card. Keep its name and subfolders. Copy the contents together as one version.
2. Check that the card has `/library/index.tsv` and files like `/library/first-aid/burns.txt`. Avoid an extra directory level.
3. Eject the card safely and insert it in the device. Try a search for `power cut` or `bleeding` before relying on it. Reading the articles needs no network.

## What a household needs

- **First day** — Get out of immediate danger, check breathing and bleeding, account for everyone and find a safe place. Locate water, deal with loss of heat and decide which food to use first. Agree how to reach help and where to meet if separated.
- **First week** — Organise a toilet and handwashing, check wounds and illness, record changes for a handover and plan for vulnerable neighbours. [Hand over a shift](sd/library/plan/shift.txt), keep a [radio log](sd/library/radio/watch.txt) and [count supplies](sd/library/plan/stocks.txt).
- **Following months** — Keep records of consumption, seed and harvest. Check equipment, make small repairs, plan for seasonal weather and look after animals. Examples include [planning crops](sd/library/food/crops.txt), [mending clothes](sd/library/shelter/mend.txt), [a radio net](sd/library/radio/net.txt), [solar charging examples](sd/library/power/bank.txt) and [keeping watch](sd/library/plan/watch.txt). The longer-term material is a starting point. It cannot make a household self-sufficient.

Each topic has its own articles and source credits, so you can keep only the topics you want: **Fn+D** in the Library app. The supplied index describes the entire set.

## What the cards cover

UK first, with separate regional material. GB excludes Northern Ireland. Check the scope inside UK food guidance. US cards use US measures and services. The [extinguisher card](sd/library/shelter/extinguisher.txt) gives UK and US fire classes separately, because the letters differ. US power examples do not establish UK mains, plug or wiring requirements. US CB and FRS rules do not apply in Britain. NZ means New Zealand. Its 111 ambulance number is specific to that country: in Britain 111 is not an emergency number, and the NZ first-aid cards say so at the top. ALL identifies general references. In cards that quote a source, a line ending in “(Our note)” is ours, not the publisher’s.

- The CPR sequences cover UK adults, children aged 1–17 and [babies under 1](sd/library/first-aid/cpr-baby.txt) separately. The baby card is wholly in our own words. Where to press and how deep are our own short notes from the 2025 Resuscitation Council UK guidelines. The [choking card](sd/library/first-aid/choking.txt) covers babies, children and adults the UK way, also in our own words. New Zealand teaches it differently, so its card is kept apart. Only the NZ card shows the recovery position. CERT means US Community Emergency Response Team volunteer training. Some cards presume a team, protective equipment, a treatment area or a qualified responder. The tourniquet card gives the 2025 UK advice in our own words, then the 2019 US CERT text, which places it differently. Short waits before hospital treatment cannot be extrapolated to days of isolation.
- Use the water card for the actual situation. A flood, a national loss of power and an ordinary tap outage are different events. Two US extracts use different products and measures. [The EPA litre row](sd/library/water/litre.txt) specifies 6% or 8.25%. [The FDA flood card](sd/library/water/flood-us.txt) specifies 5.25% and US gallons. Neither gives a dose for other products or UK gallons. Food packaging and cleaning instructions are separate. The backcountry toilet card is for individual trips. US labour camp distances concern buildings and meals. The pit toilet card gives the distances of the Sphere humanitarian standards and says why they are not enough on their own.
- There is no clinical sign-off. On 28 December 2026, when the sources were retrieved, the publisher’s own review was overdue for hypothermia (June 2026), low blood sugar (August 2026), seizures (19 December 2026) and diarrhoea (21 December 2026). The child fever review falls due on 3 January 2027. Recheck before distributing. The cards cannot update themselves.

## Gaps

No US CPR or US choking procedure, no care of a baby in the first 24 hours after birth, no UK recovery technique, wound packing instructions, unattended childbirth, prolonged nursing regime or substitute for surgery. No home-made oral rehydration mixture: a UK government recipe exists, but it uses more salt than the commonly published one, and we want a clinician to look at it first. On the device, [Missing guides](sd/library/reference/missing.txt) lists the main gaps, so that a search for them does not come up empty. No comprehensive evacuation protocol, long-term sewage treatment, guaranteed treatment for chemical contamination, tested preservation recipes or edible-species identification. No mains work, soldering procedure, antenna installation or UK transmitting rules. The battery, 12 V wiring and charging cards are our own plain summaries of general facts for small low-voltage set-ups, checked by a second reader, not a design for your equipment: its instructions come first. Meter checks are technician material. Tarp and rope examples exclude loads and rescue. The storage notes give no winter shelf life. See the [rejected sources](SOURCES.md#rejected-sources-and-omitted-sections) for the decisions behind them.

## Maintaining a copy

Read the [source register](SOURCES.md) and [licences](LICENSES/README.md) before editing or redistributing. Keep the credits in every file. The text collection has separate rights from the firmware. There are no external assets, scripts or links to follow during use.

Run `python3 tools/library/check.py` from the repository root. It uses only the standard library. It checks formatting, cross-references and a saved digest of the SD files. It cannot judge medical accuracy, currency, permissions or which article should come first.

For a fresh online comparison, run `python3 tools/library/compare.py CACHE_DIR 5` with a new cache directory outside the SD tree. This needs `curl` and `pdftotext`. Keep the downloaded sources private and out of version control. The report checks whole normalised lines against individual sources. It skips original CC0 bodies and ignores case, layout and much punctuation. A match cannot detect a missing warning or a misplaced condition. Check the originals before accepting any difference.

- Save UTF-8 text with LF line endings. The tab-separated index header is `path`, `category`, `title`, `keywords`, `region`, `source`, `licence`, `source_date` in that order. Use relative paths, group categories alphabetically and list the most urgent items first within each. Dates may use YYYY, YYYY-MM or YYYY-MM-DD to match the source. Keep tar paths within 80 characters and files below 64 KB. Keep the index within 31,000 bytes and 200 articles, titles within 34 characters and search terms within 120 characters. A word in a title counts for more than a search term, and among equals the earlier row wins: try the words a frightened person would type.
- Use one paragraph or list item per line, no hard wrapping, up to 12,000 bytes per article. Use `# ` for the title, `## ` for headings, `- ` for bullets, `1. ` for steps and `! ` for warnings. Use printable ASCII, Latin-1 letters and the supported punctuation – ’ “ ” • … °. End with the Source section in the same format as existing articles. Mark any line of our own in a quoted card with “(Our note)”.
- Review any update against the original, including permissions, dates, warnings, numbers, units, conditions, region and priority. Have a second person check safety-critical material. Update the register and licence references. After checking the changes, run `python3 tools/library/check.py --record` to replace the saved snapshot, then rerun without the flag. The snapshot detects unintended edits. It does not authenticate the publisher.
