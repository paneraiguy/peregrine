// Renders the Hall's screens on a computer: raw RGB files for tests/hall/run.py. Every frame is drawn twice, whole
// and in strips as on the device, and must match.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <string>
#include "../../src/hall/hall_view.h"
using namespace hall;

static int fails = 0;
static void shot(const char* name, std::function<void(Gfx&)> draw) {
  static uint16_t a[W * H], b[W * H];
  Gfx g{ a, 0, H };
  draw(g);
  for (int y = 0; y < H; y += BAND_H) {   // as on the device: a block of one strip, so any stray write trips the sanitizer
    uint16_t* s = (uint16_t*)malloc(W * BAND_H * 2);
    memset(s, 0x5A, W * BAND_H * 2);      // and anything left unpainted shows as a difference
    Gfx gs{ s, y, BAND_H };
    draw(gs);
    memcpy(b + y * W, s, W * BAND_H * 2);
    free(s);
  }
  if (memcmp(a, b, sizeof(a))) { printf("FAIL %s: strips differ\n", name); fails++; }
  FILE* f = fopen((std::string(getenv("OUT")) + "/" + name + ".raw").c_str(), "wb");
  fwrite(a, 1, sizeof(a), f);
  fclose(f);
}
static void check(bool ok, const char* what) { if (!ok) { printf("FAIL %s\n", what); fails++; } }

int main() {
  Status st = { "14:32", 3, 81, "BT", false };
  auto home = [&](const char* n, App a, const char* l1, const char* l2, bool alert = false, float slide = 0, float walk = 0) {
    Home m = {};
    m.app = a; m.alert = alert; m.slide = slide; m.walk = walk; m.badges = 1 << MESH;
    snprintf(m.headline, sizeof(m.headline), "%s", l1);
    snprintf(m.detail, sizeof(m.detail), "%s", l2);
    shot(n, [&](Gfx& g) { drawHome(g, st, m); });
  };
  home("01-home-mesh", MESH, "2 new messages", "14 packets heard");
  home("02-home-checkin", CHECKIN, "Everyone is OK", "Checked in 12 min ago");
  home("03-home-trail", TRAIL, "Recording, 4.1 km", "1.2 km from the start");
  home("04-home-library", LIBRARY, "187 guides", "Type to search");
  home("05-home-stores", STORES, "19 days", "Water runs out first");
  home("06-home-tools", TOOLS, "Sunset 15:53", "2 h 40 min of light left");
  home("07-home-settings", SETTINGS, "EU/UK (Narrow)", "869.618 MHz, 22 dBm");
  home("08-home-alert", MESH, "Radio not found", "Check the LoRa cap", true);
  home("09-home-long", MESH, "A very long headline that cannot fit here", "Nor can this detail line, not at all");
  { Home m = {}; m.title = PRODUCT_TITLE; strcpy(m.headline, "Starting"); strcpy(m.detail, "The first time takes a minute"); shot("00-splash", [&](Gfx& g) { drawHome(g, st, m); });
    strcpy(m.headline, "Firmware (press any key)"); strcpy(m.detail, "0.1.0-alpha.2 is on the card"); shot("16-update", [&](Gfx& g) { drawHome(g, st, m); });
    strcpy(m.headline, "Install (press any key)"); strcpy(m.detail, "Restart, Launcher, SD, pick it"); shot("18-update-next", [&](Gfx& g) { drawHome(g, st, m); }); }
  { Row r[] = { { "Bottled water", "12 of 18 L", NULL, 0, true }, { "Food for 3 days", "4 of 3 days", NULL, 0, false }, { "Hand sanitiser", "get", NULL, 0, true }, { "Torch", "have 2", NULL, 0, false }, { "Nappies and wipes", "not needed", NULL, 0, false } };
    shot("45-stores-list", [&](Gfx& g) { drawHeader(g, STORES, "UK list, 3 days", "7 of 19 ready"); drawList(g, STORES, r, 5, 0); drawFooter(g, "Enter add  U used", "N not needed"); }); }
  { auto big = [&](const char* name, const char* title, Big b, const char* l, const char* r) { shot(name, [&](Gfx& g) { drawHeader(g, TOOLS, title, "14:32"); drawBig(g, TOOLS, b); drawFooter(g, l, r); }); };
    for (const char* c : { "0", "1", "9", ".", ":", "?", "-", "\xC2\xB0", "Q", "k" }) if (textWidth(HERO, c) <= 0) { printf("HERO has no '%s'\n", c); return 1; }   // a missing letter draws nothing
    big("80-where", "Where am I", { "TQ 3026 7964", { "Ordnance Survey grid reference", "51.50073, -0.12463", "Within about 6 m, 2 min ago" }, false }, "S send  L log", "Enter new fix");
    big("80-where-abroad", "Where am I", { "-41.27306 174.78594", { "Latitude and longitude", "Old position: Enter for a new one" }, true }, "S send  L log", "Enter new fix");
    big("81-wayback", "Will I make it back?", { "Go by 14:55", { "4.2 km to the start at 4 km/h", "Walking time about 1 h 03 min", "Sunset 16:28. Hills take longer" }, false }, ", / speed", "Enter where to");
    big("82-lightning", "Lightning", { "2.4 km", { "If you can hear it, it can strike you", "Get into a building or a car", "Wait 30 minutes after the last thunder" }, true }, "Enter: flash", "");
    big("83-level", "Level", { "12.4\xC2\xB0", { "from level. Lay it flat on its back", "Solar panel today: 75\xC2\xB0, facing south", NULL }, false }, "Enter: zero here", "");
    big("84-guard", "Movement alarm", { "Watching", { "Sounds for 30 s when it is moved", "T: also tell your group" }, false }, "Enter: off", "Not a burglar alarm");
    Row t[] = { { "Medicine for Ann", "1:12:09", NULL, 0, false }, { "Boil water", "0:41", NULL, 0, false }, { "My watch", "-0:07", NULL, 0, true }, { "Free", "", NULL, 0, false }, { "Free", "", NULL, 0, false } };
    shot("85-timers", [&](Gfx& g) { drawHeader(g, TOOLS, "Timers", "14:32"); drawList(g, TOOLS, t, 5, 0); drawFooter(g, "A new   X stop", "Only while on"); });
    Row p[] = { { "What happened", "Walker fell on the path", NULL, 0, false }, { "Where", "Below the bridge", NULL, 0, false }, { "Hazards", "Loose rock", NULL, 0, false }, { "People hurt", "1, leg", NULL, 0, false }, { "Help needed", "-", NULL, 0, false } };
    shot("86-report", [&](Gfx& g) { drawHeader(g, TOOLS, "Incident report", "14:32"); drawList(g, TOOLS, p, 5, 4); drawFooter(g, "Enter edit", "S send  L log  X"); });
    Row b[] = { { "Capacity", "< 60 Ah >", NULL, 0, false }, { "Kind", "< 12 V LiFePO4 >", NULL, 0, false }, { "Uses", "< 10 W >", NULL, 0, false }, { "Lasts about", "2.6 days", NULL, 0, false } };
    shot("87-battery", [&](Gfx& g) { drawHeader(g, TOOLS, "Battery calculator", "14:32"); drawList(g, TOOLS, b, 4, 1); drawFooter(g, ", / change  Enter type", "Rough guide"); });
    shot("88-notice-first", [&](Gfx& g) { drawNotice(g, true); }); shot("88-notice", [&](Gfx& g) { drawNotice(g, false); }); }
  shot("70-about", [&](Gfx& g) { drawAbout(g, "v0.1.0-beta.1", false); }); shot("71-credits", [&](Gfx& g) { drawAbout(g, "v0.1.0-beta.1", true); });
  { Row r[] = { { "[x] London and around", "57 MB", NULL, 0, false }, { "[  ] Peak District, Manchester and Sheffield", "56 MB", NULL, 0, false }, { "[  ] Norfolk", "on the card", NULL, 0, false }, { "[x] South Downs, Surrey and Sussex", "update, 62 MB", NULL, 0, false }, { "[  ] Cairngorms", "25 MB", NULL, 0, false } };
    shot("17-get-maps", [&](Gfx& g) { drawHeader(g, TRAIL, "Maps to download", "2 of 20"); drawList(g, TRAIL, r, 5, 0); drawFooter(g, "Enter tick   A all", "D download"); }); }
  home("10-anim-slide", LIBRARY, "Connected", "38 KB free", false, .45f);
  home("12-anim-slide-left", SETTINGS, "EU/UK (Narrow)", "869.618 MHz", false, -.6f);
  home("13-anim-walk-end", TOOLS, "Logging", "3 readings", false, 0, 1);
  { Status off = st; off.bars = -1; off.link = ""; Home m = {}; m.app = CHECKIN; m.alert = true; strcpy(m.headline, "Radio is off"); strcpy(m.detail, "You can't send or hear"); shot("15-home-radio-off", [&](Gfx& g) { drawHome(g, off, m); }); }
  { Status low = st; low.batt = 4; low.bars = 0; low.link = ""; Home m = {}; m.app = STORES; strcpy(m.headline, "Not built yet"); shot("14-home-low-battery", [&](Gfx& g) { drawHome(g, low, m); }); }
  { Status p = st; p.pct = true; Home m = {}; m.app = MESH; strcpy(m.headline, "2 new messages"); shot("19-home-percent", [&](Gfx& g) { drawHome(g, p, m); }); p.batt = 100; shot("19-home-percent-full", [&](Gfx& g) { drawHome(g, p, m); }); p.batt = 4; p.bars = -1; p.link = ""; shot("19-home-percent-low", [&](Gfx& g) { drawHome(g, p, m); }); }
  home("11-anim-walk", MESH, "", "", false, 0, .6f);

  const Row inbox[] = { { "#valley", "", nullptr, 2, false }, { "Ann", "", nullptr, 1, false }, { "Public", "4 min", nullptr, 0, false },
                        { "Night walkers and district relay group", "1 h", nullptr, 0, false }, { "#test", "3 d", nullptr, 0, false } };
  shot("20-inbox", [&](Gfx& g) { drawHeader(g, MESH, "Mesh", "14:32"); drawList(g, MESH, inbox, 5, 0); drawFooter(g, "Enter open  Tab next", "A add  K key  X"); });

  const ChatMsg ms[] = { { "You", "Nice, hearing it from town", "14:26", "heard by 3", true, false },
                         { "Ann", "Repeater on the water tower is back up", "14:21", "", false, false },
                         { "Søren ☃", "Did anyone else lose the link to the coast overnight? Mine dropped about two and only came back at breakfast", "13:58", "", false, false } };
  ChatLine ln[CHAT_LINES];
  int n = chatLayout(ms, 3, ln, CHAT_LINES);
  check(n == 7 || n == 8, "chat line count");
  auto chat = [&](const char* nm, int scroll, const char* text) {
    shot(nm, [&](Gfx& g) { char r[28]; chatHint(r, sizeof(r), "14:32", scroll, strlen(text), 140); drawHeader(g, MESH, "#valley", r); drawChat(g, ms, ln, n, scroll, text, true); });
  };
  chat("21-chat", 0, "On my way back now");
  chat("22-chat-empty-line", 0, "");
  chat("23-chat-scrolled", 3, "");
  chat("24-chat-long", 0, "This is a much longer message, to see the compose line grow to three lines and the history give way, with the limit coming close");
  const ChatMsg bad[] = { { "You", "Are you there?", "14:30", "not delivered", true, true } };
  ChatLine bl[4];
  int bn = chatLayout(bad, 1, bl, 4);
  shot("25-chat-failed", [&](Gfx& g) { drawHeader(g, MESH, "Ann", "14:32"); drawChat(g, bad, bl, bn, 0, "", false); });

  Scout sc = {};
  sc.on = true; sc.repeaters = 7; sc.records = 318; sc.sats = 9; sc.fix = true; sc.best_snr = 11;
  for (int i = 0, v = 14; i < 75; i++) { v += (i * 37 % 11) - 5; v = v < 3 ? 3 : v > 36 ? 36 : v; sc.trace[i] = v; }
  shot("30-scout", [&](Gfx& g) { drawHeader(g, TOOLS, "Scout", "Logging 00:42"); drawScout(g, sc); drawFooter(g, "Listen only", "Enter to stop"); });
  Scout wait = sc; wait.fix = false; wait.sats = 3; wait.note = "Waiting for GPS: go outside";
  shot("32-scout-waiting", [&](Gfx& g) { drawHeader(g, TOOLS, "Scout", "Logging 00:12"); drawScout(g, wait); drawFooter(g, "Enter to stop", "D listen only"); });
  chat("26-chat-scrolled-long", 2, "This is a much longer message, to see the compose line grow to three lines and the history give way, with the limit coming close");
  { char r[28]; chatHint(r, sizeof(r), "14:32", 4, 135, 140); check(textWidth(LABEL, r) <= 110, "chat hint fits the header"); }
  Scout off = {}; off.best_snr = -128; off.note = "Records which repeaters you hear, and where";
  shot("31-scout-idle", [&](Gfx& g) { drawHeader(g, TOOLS, "Scout", "Needs SD card"); drawScout(g, off); drawFooter(g, "Enter to start", "P ping off"); });

  Guide gd = {}; gd.name = "Rally: Church"; strcpy(gd.dist, "1.2"); strcpy(gd.unit, "km"); gd.compass = "North east"; gd.rel = 38; gd.arrow = true; gd.note = "Accurate to 6 m";
  shot("40-guide", [&](Gfx& g) { drawHeader(g, TRAIL, "Trail", "14:32"); drawGuide(g, gd); drawFooter(g, "` back"); });
  gd.arrow = false; gd.note = "Position 4 min old"; strcpy(gd.dist, "850"); strcpy(gd.unit, "m");
  shot("41-guide-still", [&](Gfx& g) { drawHeader(g, TRAIL, "Trail", "14:32"); drawGuide(g, gd); });
  const Row people[] = { { "Beth", "Needs help, 4 min", nullptr, 0, true }, { "Tom", "Not heard for 7h", nullptr, 0, true }, { "A name much longer than the row has space for", "OK, 12 min, 84%", nullptr, 0, false } };
  Me me = { "You checked in 12 min ago", "Heard by 3 repeaters", false };
  shot("42-people", [&](Gfx& g) { drawHeader(g, CHECKIN, "Check-in", "Family"); drawPeople(g, me, people, 3, 0); drawFooter(g, "O I'm OK   H help", "Enter find  R G T M X"); });
  Me sos = { "HELP is being sent", "Not heard by anyone yet. Next try in 4 min", true };
  shot("43-people-help", [&](Gfx& g) { drawHeader(g, CHECKIN, "Check-in", "Family"); drawPeople(g, sos, nullptr, 0, -1); drawFooter(g, "C cancel the call for help"); });
  const Row store[] = { { "Tinned beans", "20, Mar 2026", nullptr, 0, true }, { "Water, 2 L bottles", "12, Jun 2027", nullptr, 0, false }, { "Rice", "4, no date", nullptr, 0, false } };
  shot("44-stores", [&](Gfx& g) { drawHeader(g, STORES, "Stores", "2 people"); drawSupplies(g, { 19, true, 19, 31, store, 3, 1 }); drawFooter(g, "A add   U use one", "P plan"); });
  shot("45-stores-empty", [&](Gfx& g) { drawHeader(g, STORES, "Stores", ""); drawSupplies(g, { 0, true, 0, 0, nullptr, 0, -1 }); });
  for (int lit : { 0, 12, 50, 88, 100 }) { Sky sk = { "08:04", "15:53", "2 h 40 min of light left", "Waxing gibbous, 88%", lit, true }; char nm[24]; snprintf(nm, sizeof(nm), "46-sky-%03d", lit); shot(nm, [&](Gfx& g) { drawHeader(g, TOOLS, "Sun and moon", "14:32"); drawSky(g, sk); }); }
  shot("47-lock", [&](Gfx& g) { drawLock(g, { 2, 4, "Enter your PIN", false, 2, "14:32" }); });
  shot("89-lock-lost", [&](Gfx& g) { drawLock(g, { 0, 4, "PIN unreadable. Restart, or X erases", true, 0, "14:32" }); });
  shot("48-lock-wrong", [&](Gfx& g) { drawLock(g, { 0, 8, "Wrong PIN. Wait 30 seconds", true, 0, "14:32" }); });
  const char* art = "# Severe bleeding\n! Call 999 or 112 now.\n1. Press hard on the wound with a clean cloth and do not let go, even if it soaks through.\n2. Lie them down.\n## Do not\n- Do not remove anything stuck in the wound, press around it\nKeep them warm.\n## Source\nSample text for this test only.\n";
  static library::Line rl[100];
  int rn = library::layout(art, strlen(art), rl, 100, readWrap);
  for (int i = 0; i < rn; i++) check(rl[i].style == library::BLANK || rl[i].len > 0, "reader line");
  for (int p = 0, k = 0; p < rn; p += READ_ROWS, k++) { char nm[24]; snprintf(nm, sizeof(nm), "49-reader-%d", k + 1); shot(nm, [&](Gfx& g) { drawHeader(g, LIBRARY, "Severe bleeding", "1 of 2"); drawReader(g, art, rl, rn, p); }); }
  {   // a real card, and lists as they look on the device
    static char card[12000];
    FILE* f = fopen("library/sd/library/first-aid/burns.txt", "rb");
    check(f != nullptr, "run from the repository");
    if (f) { card[fread(card, 1, sizeof(card) - 1, f)] = 0; fclose(f); }
    static library::Line cl[700];
    int cn = library::layout(card, strlen(card), cl, 700, readWrap);
    char at[24];
    snprintf(at, sizeof(at), "1 of %d", (cn + READ_ROWS - 1) / READ_ROWS);
    shot("90-guide-burns", [&](Gfx& g) { drawHeader(g, LIBRARY, "Burns and scalds UK", at); drawReader(g, card, cl, cn, 0); });
    Row tools[] = { { "Torch", "", NULL, 0, false }, { "Red night screen", "off", NULL, 0, false }, { "SOS light and sound", "", NULL, 0, false }, { "Where am I", "", NULL, 0, false }, { "Incident report", "", NULL, 0, false } };
    shot("91-tools", [&](Gfx& g) { drawHeader(g, TOOLS, "Tools", "4 of 14"); drawList(g, TOOLS, tools, 5, 3); drawFooter(g, "; . move", "Enter open"); });
    Row who[] = { { "Beth: twisted ankle", "HELP 4m", NULL, 0, true }, { "Tom", "Not heard for 7h", NULL, 0, true }, { "Sam", "OK 12m, 84%", NULL, 0, false } };
    Me self = { "You checked in 12m ago", "Heard by 3 repeaters", false };
    shot("93-checkin", [&](Gfx& g) { drawHeader(g, CHECKIN, "Check-in", "Family"); drawPeople(g, self, who, 3, 0); drawFooter(g, "O I'm OK   H help", "Enter find  R G T M X"); });
    Row lib[] = { { "First aid", "39", NULL, 0, false }, { "Water", "19", NULL, 0, false }, { "Food", "18", NULL, 0, false }, { "Shelter", "14", NULL, 0, false }, { "Power", "17", NULL, 0, false } };
    shot("92-library", [&](Gfx& g) { drawHeader(g, LIBRARY, "Library", "187 guides"); drawList(g, LIBRARY, lib, 5, 0); drawFooter(g, "Type to search"); });
  }
  static uint8_t tile[256][128];   // a made-up tile: water, a wood, two roads, a path
  auto dot = [&](int x, int y, int v) { if (x < 0 || y < 0 || x > 255 || y > 255) return; uint8_t& q = tile[y][x >> 1]; q = x & 1 ? (q & 0xF0) | v : (q & 15) | v << 4; };
  for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) dot(x, y, x + y / 3 < 60 ? 1 : (x - 190) * (x - 190) + (y - 50) * (y - 50) < 2200 ? 2 : x > 110 && x < 160 && y > 70 && y < 110 ? 3 : 0);
  for (int x = 0; x < 256; x++) { for (int k = 0; k < 4; k++) dot(x, 90 + x / 9 + k, 8); for (int k = 0; k < 2; k++) dot(120 + x / 7 + k, x, 6); if (x % 5 < 3) dot(x, 40 + x * x / 700, 5); }
  shot("50-map", [&](Gfx& g) {
    for (int y = g.y0; y < g.y0 + g.h; y++) mapRow(g, 0, y, tile[y], 0, W);
    const Pt tr[] = { { 60, 110 }, { 82, 96 }, { 104, 99 }, { 126, 82 } };
    g.path(tr, 4, 4, SLATE); g.path(tr, 4, 2, appColor(TRAIL));
    drawMark(g, 60, 110, M_PLACE, "Car"); drawMark(g, 205, 60, M_PERSON, "Tom"); drawMark(g, 170, 30, M_HELP, "Beth"); drawMark(g, 126, 82, M_ME, nullptr); drawScale(g, 9.6);
  });
  shot("51-empty", [&](Gfx& g) { drawHeader(g, LIBRARY, "Library", ""); drawEmpty(g, LIBRARY, "No library on the SD card", "Copy the folder \"library\" from the release to the card"); });
  Home hm = {}; hm.app = TRAIL; strcpy(hm.headline, "Position is 4 min old"); strcpy(hm.detail, "Accurate to 6 m");
  shot("60-toast", [&](Gfx& g) { drawHome(g, st, hm); drawToast(g, MESH, "Ann", "Repeater on the water tower is back up", 1); });

  for (float d : { .1f, .5f, .9f }) shot("61-toast-partial", [&](Gfx& g) { drawHome(g, st, hm); drawToast(g, TOOLS, "", "Log saved", d); });
  const Row wide[] = { { "A name far too wide for its column", "a value far too wide as well, really", "and a note", 0, false }, { "", "", "", 0, false }, { "x", nullptr, nullptr, 0, true } };
  shot("52-facts-overfull", [&](Gfx& g) { drawHeader(g, LIBRARY, "A title that goes on and on for ever", "and so does this"); drawFacts(g, LIBRARY, wide, 3); drawFooter(g, "A footer that is already very long indeed, yes", "and another on the right side too"); });
  const ChatMsg odd[] = { { "", "", "", "", false, false }, { "ÅÅÅÅ", "Åäö ÅÅÅ ÉÊË", "09:00", "sending", true, false } };
  ChatLine ol[8];
  int on = chatLayout(odd, 2, ol, 8);
  shot("27-chat-odd", [&](Gfx& g) { drawHeader(g, MESH, "ÅÉ", ""); drawChat(g, odd, ol, on, 0, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", true); });
  for (int y = 38; y < 50; y++) shot("70-accents", [&](Gfx& g) { g.fill(SLATE); g.text(STRONG, 8, y, "ÅÉÑ", INK); g.text(BODY, 60, y + 45, "ÅÉÑ", INK); });
  check(textWidth(LABEL, "abc") > 0, "width");
  check(wrapBytes(BODY, "word another", textWidth(BODY, "word ano")) == 5, "wrap at a space");
  check(wrapBytes(BODY, "é", 0) == 2, "wrap never splits a character");
  check(textWidth(BODY, "") == 0, "empty width");
  printf(fails ? "%d failed\n" : "all passed\n", fails);
  return fails != 0;
}
