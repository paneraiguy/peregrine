# Pocket library for prolonged outages

These 150 text guides assume that phones, broadband and shops may be unavailable, and that nobody knows when help will arrive. Search for what you see, such as `blood`, `not breathing`, `no flush`, `no phone`, `no heat`, `power cut` or `battery`. Read the country and the conditions on the card before acting. A warning can change whether a step applies.

**Get qualified help as soon as you can.** Some emergencies are fatal without it. [No phone - get help UK](sd/library/signals/help.txt) covers other networks, in-person help, a written relay, satellite, mesh, emergency text and the coast. Radio and mesh messages can go unheard. Keep a paper plan for a flat battery. Follow responders and local authorities when available.

**Information from the NHS website is licensed under the [Open Government Licence v3.0](https://www.nationalarchives.gov.uk/doc/open-government-licence/version/3/).** Contains public sector information licensed under the Open Government Licence v3.0.

## Put it on the card

1. Copy the inner [library folder](sd/library/) from this repository's `library/sd/` directory to the root of the SD card. Keep its name and subfolders. Copy the contents together as one version.
2. Check that the card has `/library/index.tsv` and files like `/library/first-aid/burns.txt`. Avoid an extra directory level.
3. Eject the card safely and insert it in the device. Try a search for `power cut` or `bleeding` before relying on it. Reading the articles needs no network.

## What a household needs

- **First day** — Get out of immediate danger, check breathing and bleeding, account for everyone and find a safe place. Locate water, deal with loss of heat and decide which food to use first. Agree how to reach help and where to meet if separated.
- **First week** — Organise a toilet and handwashing, check wounds and illness, record changes for a handover and plan for vulnerable neighbours. [Hand over a shift](sd/library/plan/shift.txt), keep a [radio log](sd/library/radio/watch.txt) and [count supplies](sd/library/plan/stocks.txt).
- **Following months** — Keep records of consumption, seed and harvest. Check equipment, make small repairs, plan for seasonal weather and look after animals. The longer-term material is a starting point. It cannot make a household self-sufficient.

Each topic has its own articles and source credits, so you can keep only the topics you want: **Fn+D** in the Library app. The supplied index describes the entire set.

## What the cards cover

UK first, with separate regional material. GB excludes Northern Ireland. Check the scope inside UK food guidance. US cards use US measures, fire classifications and services. US power examples do not establish UK mains, plug or wiring requirements. US CB and FRS rules do not apply in Britain. NZ means New Zealand. Its 111 ambulance number is specific to that country. ALL identifies general references.

- The CPR sequences cover UK adults and children aged 1–17 separately. Adult depth is included. Only the NZ cards cover choking and the adult recovery position. CERT means US Community Emergency Response Team volunteer training. Some cards presume a team, protective equipment, a treatment area or a qualified responder. The tourniquet card gives the 2025 UK advice in our own words, then the 2019 US CERT text, which places it differently. Short waits before hospital treatment cannot be extrapolated to days of isolation.
- Use the water card for the actual situation. A flood, a national loss of power and an ordinary tap outage are different events. The US drinking-water bleach extract specifies one strength and US gallons. Food packaging and cleaning instructions are separate. The backcountry toilet card is for individual trips, not a settlement.
- There is no clinical sign-off. Published reviews were overdue for hypothermia and diarrhoea on 28 December 2026, when the sources were retrieved. The child fever review falls due on 3 January 2027. Recheck before distributing. The cards cannot update themselves.

## Gaps

No infant or US CPR, UK or US choking procedure, UK recovery technique, wound packing instructions, improvised oral rehydration mixture, unattended childbirth, prolonged nursing regime or substitute for surgery. No comprehensive evacuation protocol, long-term sewage treatment, guaranteed treatment for chemical contamination, tested preservation recipes or edible-species identification. No electrical installation, battery bank sizing, 12 V wiring, antenna construction or UK radio licensing instructions. See the [review](REVIEW.md) for details and the [rejected sources](SOURCES.md#rejected-sources-and-omitted-sections) for the decisions behind them.

## Maintaining a copy

Read the [source register](SOURCES.md) and [licences](LICENSES/README.md) before editing or redistributing. Keep the credits in every file. The text collection has separate rights from the firmware. There are no external assets, scripts or links to follow during use.

Run `python3 tools/library/check.py` from the repository root. It uses only the standard library. It checks formatting, cross-references and a saved digest of the SD files. It cannot judge medical accuracy, currency, permissions or which article should come first.

For a fresh online comparison, run `python3 tools/library/compare.py CACHE_DIR 5` with a new cache directory outside the SD tree. This needs `curl` and `pdftotext`. Keep the downloaded sources private and out of version control. The report checks whole normalised lines against individual sources. It skips original CC0 bodies and ignores case, layout and much punctuation. A match cannot detect a missing warning or a misplaced condition. Check the originals before accepting any difference.

- Save UTF-8 text with LF line endings. The tab-separated index header is `path`, `category`, `title`, `keywords`, `region`, `source`, `licence`, `source_date` in that order. Use relative paths, group categories alphabetically and list the most urgent items first within each. Dates may use YYYY, YYYY-MM or YYYY-MM-DD to match the source. Keep tar paths within 80 characters and files below 64 KB. Keep the index below 31,000 bytes, titles within 34 characters and search terms within 120 characters.
- Use one paragraph or list item per line, no hard wrapping, up to 12,000 bytes per article. Use `# ` for the title, `## ` for headings, `- ` for bullets, `1. ` for steps and `! ` for warnings. Use printable ASCII, Latin-1 letters and the supported punctuation – ’ “ ” • … °. End with the Source section in the same format as existing articles.
- Review any update against the original, including permissions, dates, warnings, numbers, units, conditions, region and priority. Have a second person check safety-critical material. Update the register and licence references. After checking the changes, run `python3 tools/library/check.py --record` to replace the saved snapshot, then rerun without the flag. The snapshot detects unintended edits. It does not authenticate the publisher.
