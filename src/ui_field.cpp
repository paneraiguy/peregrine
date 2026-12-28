#include "ui_field.h"
#include <mbedtls/platform_util.h>
#include "chat_client.h"
#include "fetch.h"
#include "field_app.h"
#include "field/sun.h"
#include "target.h"
#include "wardrive.h"

using namespace hall;

static int fsel, ftop;         // list cursor of the current page
static bool sure;              // a key that must be pressed twice was pressed once
static Row rows[LIST_ROWS];
static char cell[LIST_ROWS][2][48];
static int nrows;

static void clockNow(char* s) { if (client.clockSynced()) fmtTime(s, client.now()); else strcpy(s, "--:--"); }
static void header(App a, const char* title) { char t[8]; clockNow(t); drawHeader(hg, a, title, t); }
static char upper(const Key& k) { return k.code == K_CHAR ? toupper(k.ch) : 0; }
static void age(char* s, const checkin::Stamp& at) {   // "?" when the clock can't tell
  if (at.t && (client.clockSynced() || at.fresh)) fmtAge(s, at.t); else strcpy(s, "?");
}
static void ago(char* s, int size, const checkin::Stamp& at) {
  char t[8];
  age(t, at);
  if (!strcmp(t, "?")) snprintf(s, size, "earlier"); else snprintf(s, size, strcmp(t, "now") ? "%s ago" : "just now", t);
}
static void ago(char* s, int size, uint32_t at) {
  if (!client.clockSynced()) { snprintf(s, size, "earlier"); return; }
  char t[8];
  fmtAge(t, at);
  snprintf(s, size, strcmp(t, "now") ? "%s ago" : "just now", t);
}

// ================================================================ check-in

static void groupName(char* s, int size) {
  ChannelDetails ch;
  int i = groupIndex();
  snprintf(s, size, "%s", i >= 0 && the_mesh.getChannel(i, ch) ? ch.name : "No group yet");
}

static Me me;
static char me_head[48], me_detail[64];

static char person[sizeof(checkin::Person::name)];   // the selected one: the order changes as people are heard
static void personNow() {
  if (!person[0]) return;
  for (int i = 0; i < roster.count(); i++) if (!strcmp(roster.p[i].name, person)) { fsel = i; return; }
  person[0] = 0;
}
static void personKeep() { strcpy(person, fsel < roster.count() ? roster.p[fsel].name : ""); }

static bool sure_c, sure_x, wipe;   // cancelling a call for help, removing a person: only when pressed twice in a row
static void prepareCheckin() {
  uint32_t now = client.now(), every = overdueEvery();
  roster.sort(now, every);
  bool had = person[0];
  personNow();
  if (had && !person[0]) sure_x = false;
  listMove(fsel, ftop, roster.count(), Key{ K_NONE }, PEOPLE_ROWS);
  personKeep();
  int heard = ownHeardBy();
  char heard_s[32];
  if (heard < 0) heard_s[0] = 0;
  else if (heard == 0) strcpy(heard_s, "Not heard by a repeater yet");
  else snprintf(heard_s, sizeof(heard_s), heard == 1 ? "Heard by 1 repeater" : "Heard by %d repeaters", heard);
  me.warn = false;
  if (groupIndex() < 0 && helpActive()) { strcpy(me_head, "HELP can't be sent"); strcpy(me_detail, "Its group was removed. Press C, then G"); me.warn = true; }
  else if (groupIndex() < 0) { strcpy(me_head, "Choose your group"); strcpy(me_detail, "Press G. Use a private channel you share"); me.warn = true; }
  else if (!radio_ok) {
    strcpy(me_head, helpActive() ? "HELP can't be sent" : prefs.radio_off ? "Radio is off" : "No radio");
    strcpy(me_detail, prefs.radio_off ? "You can't send or hear anyone. See Settings" : "Fit the LoRa cap with its antenna on");
    me.warn = true;
  }
  else if (helpActive()) {
    uint32_t n = helpNextSecs();
    strcpy(me_head, "Calling for help");
    if (helpFailed()) snprintf(me_detail, sizeof(me_detail), "COULD NOT SEND. Trying again in %u s", (unsigned)n);
    else snprintf(me_detail, sizeof(me_detail), "%s. Again in %u min", heard > 0 ? heard_s : "Not heard yet", (unsigned)(n / 60 + 1));
    me.warn = true;
  } else {
    if (own_ever) { char t[16]; ago(t, sizeof(t), own_checkin); snprintf(me_head, sizeof(me_head), "You checked in %s", t); } else strcpy(me_head, "You have not checked in");
    if (helpUnsaved()) { strcpy(me_detail, "The end of the call isn't saved: keep it on"); me.warn = true; }
    else if (heard >= 0) strcpy(me_detail, heard_s);
    else if (checkinEvery() && !every) { strcpy(me_detail, "Clock not set: can't tell who is late"); me.warn = true; }
    else if (every) snprintf(me_detail, sizeof(me_detail), "Everyone checks in every %u h", (unsigned)(every / 3600));
    else strcpy(me_detail, "No schedule. Press T to set one");
  }
  me.headline = me_head;
  me.detail = me_detail;
  nrows = 0;
  for (int i = ftop; i < roster.count() && nrows < PEOPLE_ROWS; i++, nrows++) {
    const checkin::Person& p = roster.p[i];
    char t[8];
    age(t, p.at);
    bool help = p.last.kind == checkin::HELP, late = roster.overdue(p, now, every);
    if (help && p.last.note[0]) snprintf(cell[nrows][0], 48, "%.14s: %s", p.name, p.last.note); else snprintf(cell[nrows][0], 48, "%s", p.name);
    if (sure_x && i == fsel) strcpy(cell[nrows][1], "X again removes");
    else if (help) snprintf(cell[nrows][1], 48, "HELP %s", t);
    else if (late) snprintf(cell[nrows][1], 48, strcmp(t, "?") ? "Not heard for %s" : "Not heard since restart", t);
    else if (p.last.batt >= 0) snprintf(cell[nrows][1], 48, "OK %s, %d%%", t, p.last.batt);
    else snprintf(cell[nrows][1], 48, "OK, %s", t);
    rows[nrows] = { cell[nrows][0], cell[nrows][1], NULL, 0, help || late };
  }
}

static void drawCheckin() {
  char g[24];
  groupName(g, sizeof(g));
  drawHeader(hg, CHECKIN, "Check-in", g);
  drawPeople(hg, me, rows, nrows, fsel - ftop);
  if (sure) drawFooter(hg, "Press H again to call for help");
  else if (sure_c) drawFooter(hg, "Press C again: I am safe now");
  else if (helpActive()) drawFooter(hg, "C I'm safe now", "N add a note");
  else drawFooter(hg, "O I'm OK   H help", nrows ? "Enter find  R G T M X" : "R call  G group  T time");
}

static geo::Pos guide_to;
static char guide_name[24];
static Screen guide_back;
static bool guide_track;       // following the track back instead of one place
static int guide_at = -1;

static void guideTo(const char* name, geo::Pos p, Screen back) {
  snprintf(guide_name, sizeof(guide_name), "%s", name);
  guide_to = p;
  guide_track = false;
  guide_back = back;
  go(S_GUIDE);
}

static bool oldFix();
static void keyCheckin(const Key& k) {
  char c = upper(k);
  if (c != 'H') sure = false;
  if (c != 'C') sure_c = false;
  if (c != 'X') sure_x = false;
  personNow();
  if (!person[0]) sure_x = false;
  listMove(fsel, ftop, roster.count(), k, PEOPLE_ROWS);
  personKeep();
  if (c == 'G') {   // a running call for help stays with those who heard it, and so does its end
    if (helpActive()) toast("Cancel the call for help first"); else go(S_GROUP);
    return;
  }
  if (c == 'T') {
    prefs.checkin_every = (prefs.checkin_every + 1) % (sizeof(CHECKIN_HOURS) / 4);
    prefsSave();
    char s[48];
    if (checkinEvery()) snprintf(s, sizeof(s), "Expect everyone every %u h", (unsigned)(checkinEvery() / 3600)); else strcpy(s, "No schedule");
    toast(s);
    return;
  }
  if (k.code == K_ENTER && fsel < roster.count()) {
    const checkin::Person& p = roster.p[fsel];
    if (p.last.has_pos) {
      char n[32], t[8];
      age(t, p.pos_at);
      snprintf(n, sizeof(n), !strcmp(t, "?") ? "%.12s, old" : strcmp(t, "now") ? "%.12s, %s ago" : "%.16s", p.name, t);   // where they were, and when
      guideTo(n, p.last.pos, S_CHECKIN);
      if (p.last.note[0]) toast(p.last.note);
    } else toast(p.last.note[0] ? p.last.note : "They sent no position");
    return;
  }
  if (c == 'X' && fsel < roster.count()) { if (sure_x) rosterRemove(fsel); sure_x = !sure_x; return; }
  if (!strchr("OHRMCN", c) || !c) return;
  if (c == 'C' && helpActive()) {   // twice: a stray finger must not call off a rescue
    if (!sure_c) { sure_c = true; return; }
    sure_c = false;
    bool told = helpCancel();
    toast(!told && helpUnsaved() ? "Stopped. NOT told, NOT saved: keep on" : !told ? "Stopped, but NOT told to your group" : helpUnsaved() ? "Stopped. NOT SAVED: keep it on" : "Stopped. Watch for \"heard by\"");
    return;
  }
  if (groupIndex() < 0) { toast("Choose a group first: G"); return; }
  if (!radioReady()) return;
  if (helpActive()) {
    if (c == 'N') askText("Call for help", "What has happened?", "Sent at once", 30, "", S_CHECKIN, [](const char* s) { toast(helpNote(s) ? "Sent" : "Could not send. Trying again"); });
    return;
  }
  if (c == 'O') toast(checkinSend(checkin::OK) ? "Sent. Watch for \"heard by\"" : "Could not send");
  if (c == 'H') { if (sure) { sure = false; toast(helpStart() ? "Sent. It repeats until you stop it" : "COULD NOT SEND. Trying again"); } else sure = true; }
  if (c == 'R') toast(checkinSend(checkin::ROLL_CALL) ? "Roll call sent" : "Could not send");
  if (c == 'M') {
    geo::Pos p;
    if (!groupPrivate()) toast("Only in a private group");
    else if (!herePos(p)) toast("No position yet: open Trail outdoors");
    else if (oldFix()) return;
    else askText("Meet here", "Name of this place:", "Sent with your position", 15, "", S_CHECKIN, [](const char* s) {
      geo::Pos p;
      if (herePos(p)) toast(checkinSend(checkin::MEET, s, &p) ? "Sent to your group" : "Could not send");
    });
  }
}

static uint8_t group_ch[40];
static int ngroups;
static void prepareGroup() {
  ChannelDetails ch;
  ngroups = 0;
  for (int i = 0; i < MAX_GROUP_CHANNELS && ngroups < 40; i++) if (the_mesh.getChannel(i, ch) && ch.name[0]) group_ch[ngroups++] = i;
  listMove(fsel, ftop, ngroups, Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < ngroups && nrows < LIST_ROWS; i++, nrows++) {
    the_mesh.getChannel(group_ch[i], ch);
    snprintf(cell[nrows][0], 48, "%s", ch.name);
    bool open = group_ch[i] == 0 || ch.name[0] == '#';
    rows[nrows] = { cell[nrows][0], group_ch[i] == groupIndex() ? "in use" : open ? "anyone can read" : "private", NULL, 0, false };
  }
}
static void keyGroup(const Key& k) {
  if (k.code != K_ENTER) sure = false;
  listMove(fsel, ftop, ngroups, k, LIST_ROWS);
  prepareGroup();   // channels can change from the phone app
  if (k.code != K_ENTER || fsel >= ngroups) return;
  if (helpActive()) { toast("Cancel the call for help first"); return; }
  if (group_ch[fsel] != groupIndex() && roster.count() && !sure) { sure = true; toast(roster.helpCount() ? "Someone here needs help! Enter again" : "Clears who was heard. Enter again"); return; }
  groupSet(group_ch[fsel]);
  toast(groupPrivate() ? "Group set" : "Set. Positions are not sent here");
  go(S_CHECKIN);
}

// ================================================================ trail

enum { T_MAP, T_BACK, T_RECORD, T_MARK, T_PLACES, T_GET, T_COUNT };
static char trail_right[28];

static void prepareTrail() {
  geo::Pos p;
  char d[12];
  listMove(fsel, ftop, T_COUNT, Key{ K_NONE }, LIST_ROWS);
  if (recording) { geo::fmtDist(d, sizeof(d), track.length_m); snprintf(trail_right, sizeof(trail_right), "Recording %s", d); }
  else strcpy(trail_right, gps_pos.at ? "" : gps_state == GPS_SEARCH ? "Looking for GPS" : "No position yet");
  static char v[T_COUNT][32];
  v[T_MAP][0] = 0;
  strcpy(v[T_GET], "Wi-Fi");
  v[T_BACK][0] = v[T_MARK][0] = 0;
  if (track.n && herePos(p)) { geo::fmtDist(d, sizeof(d), geo::distM(p, track.p[0])); snprintf(v[T_BACK], 32, "%s from the start", d); }
  strcpy(v[T_RECORD], recording ? track_note : trackUnsaved() ? "Last: not all saved" : track.n ? "Starts a new one" : "");
  if (gps_pos.at) { char t[16]; ago(t, sizeof(t), gps_pos.at); snprintf(v[T_MARK], 32, "%u m, %s", gps_pos.acc_m, t); }
  snprintf(v[T_PLACES], 32, "%d", places.count());
  static const char* const N[] = { "Map", "Take me back", "Record my trail", "Save this spot", "Saved places", "Get maps" };
  nrows = 0;
  for (int i = ftop; i < T_COUNT && nrows < LIST_ROWS; i++, nrows++) rows[nrows] = { i == T_RECORD && recording ? "Stop recording" : N[i], v[i], NULL, 0, false };
}

static void saveSpot(const char* s) {
  geo::Pos p;
  if (!herePos(p)) { toast("The position was lost"); return; }
  if (!places.add(s, p, client.now(), trail::PLACE)) { toast(s[0] ? "Full: remove a place first" : "It needs a name"); return; }
  toast(placesSave() ? "Saved" : "NOT SAVED: storage problem");
}

static void keyTrail(const Key& k) {
  if (k.code != K_ENTER) sure = false;
  listMove(fsel, ftop, T_COUNT, k, LIST_ROWS);
  if (k.code != K_ENTER) return;
  geo::Pos p;
  switch (fsel) {
    case T_MAP: go(S_MAP); break;
    case T_BACK:
      if (!track.n) { toast("Record a trail first"); break; }
      guide_track = true;
      if (guide_at < 0 || guide_at > track.n) guide_at = track.n;   // the same trail goes on where they were
      guide_back = S_TRAIL;
      go(S_GUIDE);
      break;
    case T_RECORD:
      if (recording) { trackStop(); toast(trackUnsaved() ? "NOT all of it is on the SD card" : track_note); }
      else if (trackUnsaved() && !sure) { sure = true; toast("The last one isn't all saved. Again: new"); return; }
      else { trackStart(); guide_at = -1; toast("Recording. GPS stays on"); }
      break;
    case T_MARK:
      if (!herePos(p) || gpsAgeSecs() > 300) { gpsRequest(); toast("Finding your position, try again soon"); break; }
      askText("Save this spot", "Name:", "For example Car or Water", 15, "", S_TRAIL, saveSpot);
      break;
    case T_PLACES: go(S_PLACES); break;
    case T_GET: askDownload(FETCH_MAPS); break;
  }
}

static void preparePlaces() {
  int n = places.count();
  listMove(fsel, ftop, n, Key{ K_NONE }, LIST_ROWS);
  geo::Pos here;
  bool have = herePos(here);
  nrows = 0;
  for (int i = ftop; i < n && nrows < LIST_ROWS; i++, nrows++) {
    const trail::Place& q = places.p[i];
    snprintf(cell[nrows][0], 48, "%s%s", q.kind == trail::RALLY ? "Meet: " : "", q.name);
    cell[nrows][1][0] = 0;
    if (have) { char d[12]; geo::fmtDist(d, sizeof(d), geo::distM(here, q.pos)); snprintf(cell[nrows][1], 48, "%s %s", d, geo::compass(geo::bearing(here, q.pos))); }
    rows[nrows] = { sure && i == fsel ? "Press X again to remove" : cell[nrows][0], cell[nrows][1], NULL, 0, sure && i == fsel };
  }
}
static void keyPlaces(const Key& k) {
  char c = upper(k);
  if (c != 'X') sure = false;
  listMove(fsel, ftop, places.count(), k, LIST_ROWS);
  if (fsel >= places.count()) return;
  if (k.code == K_ENTER) guideTo(places.p[fsel].name, places.p[fsel].pos, S_PLACES);
  if (c == 'X') { if (sure) { places.remove(fsel); placesSave(); } sure = !sure; }
}

static Guide guide;
static char guide_note[40];
static int guide_cut = -1;   // a point much nearer the start that the trail passes here
static void prepareGuide() {
  static const char* const FULL[] = { "North", "North east", "East", "South east", "South", "South west", "West", "North west" };
  geo::Pos here;
  memset(&guide, 0, sizeof(guide));
  if (!herePos(here)) { guide.compass = ""; guide.name = guide_track ? "Back to the start" : guide_name; guide.note = "Waiting for GPS"; strcpy(guide.dist, "-"); return; }
  if (guide_track) {
    float reach = max<float>(25, gps_pos.acc_m * 1.5f);
    guide_at = trail::backtrack(track, here, guide_at, reach);
    guide_cut = trail::backtrack(track, here, guide_at, reach, true);
    if (guide_cut < 0 || guide_at - guide_cut < 2) guide_cut = -1;
    else {   // only if it saves a walk
      double d = 0;
      for (int i = guide_cut; i < guide_at; i++) d += geo::distM(track.p[i], track.p[i + 1]);
      if (d < 100) guide_cut = -1;
    }
    guide_to = track.p[guide_at < 0 ? 0 : guide_at];
    snprintf(guide_name, sizeof(guide_name), guide_at > 0 ? "Back, point %d" : "Back to the start", guide_at);
  }
  char d[12];
  geo::fmtDist(d, sizeof(d), geo::distM(here, guide_to));
  char* sp = strchr(d, ' ');
  snprintf(guide.unit, sizeof(guide.unit), "%s", sp + 1);
  *sp = 0;
  snprintf(guide.dist, sizeof(guide.dist), "%s", d);
  double b = geo::bearing(here, guide_to);
  guide.name = guide_name;
  guide.compass = FULL[(int)floor(b / 45 + 0.5) & 7];
  guide.arrow = heading.valid && millis() - heading_ms < 60000;   // standing still says nothing about where you face
  guide.rel = b - heading.deg;
  bool old = gpsAgeSecs() > 30;
  if (old) { char t[16]; ago(t, sizeof(t), gps_pos.at); snprintf(guide_note, sizeof(guide_note), "Position from %s", t); guide.arrow = false; }
  else snprintf(guide_note, sizeof(guide_note), "Accurate to %u m", gps_pos.acc_m);
  guide.note = guide_note;
}

static int map_zoom = 14;
static geo::Pos map_at;
static bool map_follow, map_have;
static geo::Px map_corner;
static uint32_t map_seen;
static void prepareMap() {
  geo::Pos here;
  bool have = herePos(here);
  if (map_follow || !map_have) {
    if (have) map_at = here;
    else if (!map_have && track.n) map_at = track.p[0];
    else if (!map_have && places.count()) map_at = places.p[0].pos;
    else if (!map_have && map_info.ok) map_at = geo::pos((map_info.n + map_info.s) / 2, (map_info.e + map_info.w) / 2);
    map_have = have || track.n || places.count() || map_info.ok;
  }
  geo::Px c = geo::project(map_at, map_zoom);
  map_corner = { c.x - W / 2, c.y - H / 2 };
  map_seen = gps_pos_ms;
}
static Pt onMap(geo::Pos p) { geo::Px q = geo::project(p, map_zoom); return { (float)(q.x - map_corner.x), (float)(q.y - map_corner.y) }; }
static bool inView(Pt p) { return p.x > -20 && p.x < W + 20 && p.y > -20 && p.y < H + 20; }
static void drawMap() {
  if (!map_have) { header(TRAIL, "Map"); drawEmpty(hg, TRAIL, "Nothing to show yet", "Go outdoors for GPS. Maps: Trail, Get maps"); return; }
  mapStrip(hg, map_corner, map_zoom);
  for (int pass = 0; pass < 2; pass++)
    for (int i = 1; i < track.n; i++) {
      Pt a = onMap(track.p[i - 1]), b = onMap(track.p[i]);
      if (max(a.x, b.x) > -20 && min(a.x, b.x) < W + 20 && max(a.y, b.y) > -20 && min(a.y, b.y) < H + 20) hg.line(a, b, pass ? 2 : 4, pass ? appColor(TRAIL) : SLATE);
    }
  for (int i = 0; i < places.count(); i++) { Pt p = onMap(places.p[i].pos); if (inView(p)) drawMark(hg, p.x, p.y, M_PLACE, places.p[i].name); }
  for (int i = 0; i < roster.count(); i++) {
    const checkin::Person& q = roster.p[i];
    if (!q.last.has_pos) continue;
    Pt p = onMap(q.last.pos);
    if (!inView(p)) continue;
    char n[44], t[8];
    age(t, q.pos_at);
    snprintf(n, sizeof(n), strcmp(t, "now") ? "%s, %s" : "%s", q.name, t);   // where they were, and how long ago
    drawMark(hg, p.x, p.y, q.last.kind == checkin::HELP ? M_HELP : M_PERSON, n);
  }
  geo::Pos here;
  if (herePos(here)) { Pt p = onMap(here); if (inView(p)) drawMark(hg, p.x, p.y, M_ME, NULL); }
  drawScale(hg, geo::metresPerPixel(geo::lat(map_at), map_zoom));
  if (!map_info.ok) hg.text(SMALL, W - 6, 2, map_info.low ? "Not enough memory for maps" : "No map: see Get maps", DIM, RIGHT);
  else hg.text(SMALL, W - 4, 121, "(c) OpenStreetMap", DIM, RIGHT);
  if (map_info.ok && map_info.low) hg.text(SMALL, W - 6, 2, "Not enough memory for all maps", DIM, RIGHT);
}
static void keyMap(const Key& k) {
  int dx = k.code == K_LEFT ? -60 : k.code == K_RIGHT ? 60 : 0, dy = k.code == K_UP ? -40 : k.code == K_DOWN ? 40 : 0;
  if (dx || dy) {
    double n = 256.0 * (1 << map_zoom), x = map_corner.x + W / 2 + dx, y = map_corner.y + H / 2 + dy;
    y = constrain(y, 0.0, n);
    double lat = atan(sinh(PI * (1 - 2 * y / n))) / geo::RAD, lon = x / n * 360 - 180;
    lon = lon > 180 ? lon - 360 : lon < -180 ? lon + 360 : lon;
    map_at = geo::pos(lat, lon);
    map_follow = false;
  }
  int lo = map_info.ok ? map_info.minz : 4, hi = map_info.ok ? map_info.maxz : 17;
  if (k.code == K_CHAR && (k.ch == '=' || k.ch == '+') && map_zoom < hi) map_zoom++;
  if (k.code == K_CHAR && (k.ch == '-' || k.ch == '_') && map_zoom > lo) map_zoom--;
  if (k.code == K_ENTER) { map_follow = true; if (!gps_pos.at) toast("Looking for GPS"); }
}

// ================================================================ library

static char query[24];
static bool lib_ready;
static int lib_cat;                // the open category, -1 = search results
static int read_top, read_sel;     // read_sel: result being read
static char read_title[36], find_text[24];
static int find_at;

static int catAt(int i) {   // the i-th topic that has guides on this card
  for (int c = 0; c < library::NUM_CATEGORIES; c++) if (libCategoryCount(c) && i-- == 0) return c;
  return 0;
}
static int catCount() { int n = 0; for (int c = 0; c < library::NUM_CATEGORIES; c++) n += libCategoryCount(c) > 0; return n; }
static void prepareLibrary() {
  if (!lib_ready) return;
  int shown = query[0] ? lib_nresults : catCount();
  listMove(fsel, ftop, shown, Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < shown && nrows < LIST_ROWS; i++, nrows++) {
    if (query[0]) {
      library::Entry e;
      if (!libEntry(i, e)) { memset(&e, 0, sizeof(e)); }
      snprintf(cell[nrows][0], 48, "%s", e.title);
      snprintf(cell[nrows][1], 48, "%s", strcmp(e.region, "ALL") ? e.region : "");
    } else {
      snprintf(cell[nrows][0], 48, "%s", library::categoryName(library::CATEGORIES[catAt(i)]));
      snprintf(cell[nrows][1], 48, "%d", libCategoryCount(catAt(i)));
    }
    rows[nrows] = { cell[nrows][0], cell[nrows][1], NULL, 0, false };
  }
}
static const char* const REGION_TITLE[] = { "", ": UK", ": US" };
static const char* hiddenNote() {   // never let a missing guide look like there is none
  static char s[28];
  if (!lib_hidden) return "";
  snprintf(s, sizeof(s), "Fn+R: %d more, %s", lib_hidden, prefs.lib_region == library::BRITAIN ? "US" : "UK");
  return s;
}
static void nextRegion() {
  prefs.lib_region = (prefs.lib_region + 1) % library::REGIONS;
  prefsSave();
  libRegion();
  toast(prefs.lib_region == library::BRITAIN ? "UK guides and general ones" : prefs.lib_region == library::AMERICA ? "US guides and general ones" : "All guides");
}
static void drawLibrary() {
  char t[32];
  if (query[0]) snprintf(t, sizeof(t), "Find: %s%s", query, caret_on ? "_" : ""); else snprintf(t, sizeof(t), "Library%s", REGION_TITLE[prefs.lib_region % library::REGIONS]);
  header(LIBRARY, t);
  if (!lib_ready) { drawEmpty(hg, LIBRARY, "No library on the SD card", "Press D to get it over Wi-Fi, or copy it from a computer"); return; }
  if (query[0] && !lib_nresults) drawEmpty(hg, LIBRARY, lib_hidden ? "Only for the other country" : "Nothing found", lib_hidden ? "Fn+R changes country. Repeat for all" : "Try a simpler word: burn, water, flood, radio");
  else drawList(hg, LIBRARY, rows, nrows, fsel - ftop);
  char away[28] = "Type to search";
  if (lib_away) snprintf(away, sizeof(away), "%d %s hidden", lib_away, prefs.lib_region == library::BRITAIN ? "US" : "UK");
  drawFooter(hg, query[0] ? "Enter read" : away, query[0] ? hiddenNote() : "Fn+R UK/US  Fn+D get");
}
static void openResult(int i) {
  library::Entry e;
  if (!libEntry(i, e)) return;
  if (!libRead(i)) { toast("Cannot read that file"); return; }
  read_sel = i;
  read_top = 0;
  find_text[0] = 0;
  strcpy(read_title, e.title);
  go(S_READ);
}
static SavedWifi dl;
static FetchKind dl_what;
static const char* dlTitle() { return dl_what == FETCH_UPDATES ? "Check for updates" : dl_what == FETCH_MAPS ? "Get maps" : "Get the library"; }
static Screen dlBack() { return dl_what == FETCH_UPDATES ? S_SETTINGS : dl_what == FETCH_MAPS ? S_TRAIL : S_LIBRARY; }
void dlClear() { mbedtls_platform_zeroize(&dl, sizeof(dl)); }
static bool downloadWaits() {   // nothing else runs during a download, and then it restarts
  static uint32_t told, asked;
  uint32_t ms = millis();
  const char* why = NULL;
  bool stops = guard != G_OFF || timerNext() >= 0 || wd.on;
  if (helpActive()) why = "Not during a call for help";
  else if (helpUnsaved()) why = "Not yet: the end of the call isn't saved";
  else if ((recording || stops) && (!asked || ms - asked > 60000)) { asked = ms ? ms : 1; why = stops ? "Stops timers, alarm, logging. Again: go" : "This ends your trail. Again to go on"; }
  else {
    trackSave();   // goes on recording until it is certain
    if (trackUnsaved() && (!told || ms - told > 60000)) { told = ms ? ms : 1; why = "Trail not saved to the card! Again: go on"; }
  }
  if (why) toast(why);
  return why;
}
static void startDownload() {
  SavedWifi w = dl;
  dlClear();
  if (helpActive()) { mbedtls_platform_zeroize(&w, sizeof(w)); toast("Not during a call for help"); return; }
  fieldFlush();
  storeFlush();
  fetchRequest(w.ssid, w.pass, dl_what);
}
void askDownload(FetchKind what) {
  if (!sdOpen()) { toast("Put in an SD card (FAT32) first"); return; }
  sdClose();
  if (downloadWaits()) return;
  dl_what = what;
  if (wifiLoad(dl)) { startDownload(); return; }
  askText(dlTitle(), "Wi-Fi name (2.4 GHz):", "It restarts, then downloads", 32, "", dlBack(), [](const char* s) {
    if (!s[0]) return;
    memset(&dl, 0, sizeof(dl));
    strlcpy(dl.ssid, s, sizeof(dl.ssid));
    askText(dlTitle(), "Wi-Fi password:", "Empty for an open network", 63, "", dlBack(), [](const char* p) {
      strlcpy(dl.pass, p, sizeof(dl.pass));
      askText("Save this Wi-Fi?", "Y to save, or just Enter:", lockSet() ? "Sealed with your PIN" : "No PIN set: a thief could read it", 1, "", dlBack(), [](const char* y) {
        if (toupper(y[0]) == 'Y' && !wifiSave(dl)) { dlClear(); toast(lockDamaged() ? "Set the PIN lock again first" : "Couldn't save it: storage problem"); return; }
        startDownload();
      });
    });
  });
}
void askWifi() {   // Settings: save a network without downloading anything
  if (lockDamaged()) { toast("Set the PIN lock again first"); return; }
  askText("Save a Wi-Fi network", "Wi-Fi name (2.4 GHz):", lockSet() ? "Will be sealed with your PIN" : "No PIN set: a thief could read it", 32, "", S_SETTINGS, [](const char* s) {
    if (!s[0]) return;
    dlClear();
    strlcpy(dl.ssid, s, sizeof(dl.ssid));
    askText("Save a Wi-Fi network", "Wi-Fi password:", "Empty for an open network", 63, "", S_SETTINGS, [](const char* p) {
      strlcpy(dl.pass, p, sizeof(dl.pass));
      toast(wifiSave(dl) ? "Saved. Used when you download" : "Couldn't save it: storage problem");
      dlClear();
    });
  });
}
bool fieldTyping() { return query[0]; }
static void keyLibrary(const Key& k) {
  int n = strlen(query);
  if (k.code == K_CHAR && toupper(k.ch) == 'D' && (k.fn || !lib_ready)) { askDownload(FETCH_LIBRARY); return; }
  if (!lib_ready) return;
  if (k.code == K_BACK && n) { query[0] = 0; fsel = ftop = 0; return; }
  if (k.code == K_CHAR && toupper(k.ch) == 'R' && k.fn) { nextRegion(); if (query[0]) libSearch(query); fsel = ftop = 0; return; }
  if (k.code == K_CHAR && (isalnum((uint8_t)k.ch) || k.ch == ' ') && !k.fn && n < (int)sizeof(query) - 1 && (n || k.ch != ' ')) {
    query[n] = k.ch;
    query[n + 1] = 0;
    libSearch(query);
    fsel = ftop = 0;
    return;
  }
  if (k.code == K_DEL && n) { query[n - 1] = 0; if (query[0]) libSearch(query); fsel = ftop = 0; return; }
  listMove(fsel, ftop, query[0] ? lib_nresults : catCount(), k, LIST_ROWS);
  if (k.code != K_ENTER) return;
  if (query[0]) { lib_cat = -1; if (lib_nresults) openResult(fsel); return; }
  if (!catCount()) return;
  lib_cat = catAt(fsel);
  libCategory(lib_cat);
  go(S_ARTICLES);
}
static void prepareArticles() {
  listMove(fsel, ftop, lib_nresults, Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < lib_nresults && nrows < LIST_ROWS; i++, nrows++) {
    library::Entry e;
    if (!libEntry(i, e)) memset(&e, 0, sizeof(e));
    snprintf(cell[nrows][0], 48, "%s", e.title);
    rows[nrows] = { cell[nrows][0], NULL, NULL, 0, false };
    snprintf(cell[nrows][1], 48, "%s", strcmp(e.region, "ALL") ? e.region : "");
    rows[nrows].value = cell[nrows][1];
  }
}
static void keyRead(const Key& k) {
  int last = max(0, lib_nlines - READ_ROWS);
  char c = upper(k);
  if (k.code == K_DOWN || k.code == K_RIGHT || k.code == K_ENTER || c == ' ') read_top = min(last, read_top + (k.code == K_DOWN ? 1 : READ_ROWS - 1));
  if (k.code == K_UP || k.code == K_LEFT || k.code == K_DEL) read_top = max(0, read_top - (k.code == K_UP ? 1 : READ_ROWS - 1));
  if (c == 'F') askText("Find in this guide", "Word:", "N finds the next one", 20, find_text, S_READ, [](const char* s) {
    strlcpy(find_text, s, sizeof(find_text));
    int i = library::find(lib_text, lib_lines, lib_nlines, 0, find_text);
    if (i >= 0) { find_at = i; read_top = min(i, max(0, lib_nlines - READ_ROWS)); } else toast("Not in this guide");
  });
  if (c == 'N' && find_text[0]) {
    int i = library::find(lib_text, lib_lines, lib_nlines, (find_at + 1) % max(1, lib_nlines), find_text);
    if (i < 0) i = library::find(lib_text, lib_lines, lib_nlines, 0, find_text);
    if (i >= 0) { find_at = i; read_top = min(i, last); }
  }
}

// ================================================================ stores

static uint16_t thisMonth() { return client.clockSynced() ? stores::monthOf(client.now() + prefs.tz_hours * 3600) : 0; }
static Supplies supplies;
static stores::Item adding;
static Screen add_back = S_STORES;

static void prepareStores() {
  int n = larder.count();
  listMove(fsel, ftop, n, Key{ K_NONE }, SUPPLY_ROWS);
  uint16_t m = thisMonth();
  stores::Days d = stores::days(larder, plan, m);
  nrows = 0;
  for (int i = ftop; i < n && nrows < SUPPLY_ROWS; i++, nrows++) {
    const stores::Item& x = larder.it[i];
    char b[12];
    stores::fmtMonth(b, sizeof(b), x.best);
    snprintf(cell[nrows][0], 48, "%s", x.name);
    if (sure && i == fsel) strcpy(cell[nrows][1], "X again removes"); else snprintf(cell[nrows][1], 48, x.best ? "%u, %s" : "%u", x.qty, b);
    rows[nrows] = { cell[nrows][0], cell[nrows][1], NULL, 0, m && x.best && x.best <= m + 1 };
  }
  supplies = { d.hold, d.weakest == stores::WATER, d.water, d.food, rows, nrows, fsel - ftop };
}
static int kit_item;
static void kitAdded() {   // it is needed after all
  if (add_back == S_KIT && kit_item >= 0 && (kit_skip >> kit_item & 1)) { kit_skip &= ~(1u << kit_item); kitSave(); }
}
static void askBest(const char* s) {
  if (!stores::parseMonth(s, adding.best)) { toast("Use month/year, like 6/2027"); return; }
  if (larder.add(adding)) { storesSave(); kitAdded(); toast("Added"); } else toast("The list is full");
}
static void askEach(const char* s) {
  if (!stores::parseEach(adding.kind, s, adding.each)) { toast(adding.kind == stores::WATER ? "Like 2, 0.5 or 500 ml" : "It needs a number"); return; }
  if (adding.kind == stores::WATER && atof(s) >= 100 && !strpbrk(s, "lLmMcC")) { toast("Which unit? 500 ml or 500 l"); return; }
  askText("Add to stores", "Best before (month/year):", "Empty if it has none", 7, "", add_back, askBest);
}
static void askQty(const char* s) {
  adding.qty = constrain(atoi(s), 0, 9999);
  if (!adding.qty) { toast("It needs a number"); return; }
  if (adding.kind == stores::OTHER) askEach("0");
  else if (adding.kind == stores::WATER) askText("Add to stores", "Litres in each one:", "2, 0.5 or 500 ml", 7, "", add_back, askEach);
  else askText("Add to stores", "Calories (kcal) in each one:", "The whole tin or pack", 5, "", add_back, askEach);
}
static void askKind(const char* s) {
  char c = toupper(s[0]);
  adding.kind = c == 'W' ? stores::WATER : c == 'F' ? stores::FOOD : stores::OTHER;
  if (c != 'W' && c != 'F' && c != 'O') { toast("W, F or O"); return; }
  askText("Add to stores", "How many?", "", 4, "1", add_back, askQty);
}
static void keyStores(const Key& k) {
  char c = upper(k);
  if (c != 'X') sure = false;
  listMove(fsel, ftop, larder.count(), k, SUPPLY_ROWS);
  add_back = S_STORES;
  if (c == 'S') { go(S_KIT); return; }
  if (c == 'A') askText("Add to stores", "What is it?", "For example Tinned beans", 20, "", S_STORES, [](const char* s) {
    if (!s[0]) return;
    memset(&adding, 0, sizeof(adding));
    strlcpy(adding.name, s, sizeof(adding.name));
    askText("Add to stores", "Water, Food or Other?", "Type W, F or O", 1, "F", add_back, askKind);
  });
  if (c == 'P') go(S_PLAN);
  if (c == 'I') {
    int n = storesImport();
    char s[40];
    snprintf(s, sizeof(s), n == -2 ? "stores.csv is too long (20 KB)" : n < 0 ? "No stores.csv on the SD card" : "Added %d items", n);
    toast(s);
  }
  if (c == 'E') toast(storesExport() ? "Saved as stores-saved.csv" : "SD card not writable");
  if (fsel >= larder.count()) return;
  if (c == 'U') { larder.use(fsel, 1); storesSave(); }
  if (c == 'X') { if (sure) { larder.remove(fsel); storesSave(); } sure = !sure; }
}
// ---- the suggested list, or your own from the SD card ----
static char kit_right[20];
static int own_count;
static bool own_shown;
static int needCount() { return own_shown ? own_count : stores::KIT_COUNT; }
static const stores::Need& needAt(int i) { return own_shown ? own_list[i] : stores::KIT[i]; }
static bool skipped(int i) { return !own_shown && (kit_skip >> i & 1); }   // your own list: just leave it out of the file
static void kitOpen() { own_count = ownListLoad(); own_shown = own_count > 0; if (own_note[0]) toast(own_note); }
static void kitClose() { ownListFree(); own_count = 0; own_shown = false; }
static bool kitReady(int i, char* v, int size) {
  const stores::Need& x = needAt(i);
  int have, want = x.want;
  const char* unit = "";
  if (x.kind == stores::WATER) { have = stores::litres(larder); if (!want) want = plan.people * stores::KIT_DAYS * stores::KIT_LITRES; unit = " L"; }
  else if (x.kind == stores::FOOD) { have = stores::days(larder, plan, thisMonth()).food; unit = " days"; }
  else have = stores::kitHave(larder, x);
  if (skipped(i)) snprintf(v, size, "not needed");
  else if (x.kind != stores::OTHER || want > 1) snprintf(v, size, "%d of %d%s", have, want, unit);
  else if (have) snprintf(v, size, "have %d", have);
  else snprintf(v, size, "get");
  return have >= want;
}
static void prepareKit() {
  char v[48];
  int ready = 0, needed = 0;
  for (int i = 0; i < needCount(); i++) if (!skipped(i)) { needed++; ready += kitReady(i, v, sizeof(v)); }
  snprintf(kit_right, sizeof(kit_right), "%d of %d ready", ready, needed);
  listMove(fsel, ftop, needCount(), Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < needCount() && nrows < LIST_ROWS; i++, nrows++) {
    bool ok = kitReady(i, cell[nrows][1], 48);
    rows[nrows] = { needAt(i).name, cell[nrows][1], NULL, 0, !ok && !skipped(i) };
  }
}
static void keyKit(const Key& k) {
  char c = upper(k);
  if (c == 'L') {
    if (!own_count) { toast(own_note[0] ? own_note : "Put mylist.csv on the SD card"); return; }
    own_shown = !own_shown;
    fsel = ftop = 0;
    return;
  }
  listMove(fsel, ftop, needCount(), k, LIST_ROWS);
  const stores::Need& x = needAt(fsel);
  if (k.code == K_ENTER || c == 'A') {
    kit_item = own_shown ? -1 : fsel;
    memset(&adding, 0, sizeof(adding));
    strlcpy(adding.name, x.kind == stores::FOOD && !own_shown ? "Food" : x.name, sizeof(adding.name));
    adding.kind = x.kind;
    adding.qty = 1;
    add_back = S_KIT;
    if (x.kind != stores::OTHER) askText("Add to stores", x.kind == stores::WATER ? "How many bottles?" : "How many tins or packs?", x.hint, 4, "1", S_KIT, askQty);
    else if (larder.add(adding)) { storesSave(); kitAdded(); toast(x.hint[0] ? x.hint : "Added"); }
    else toast("The list is full");
  }
  if (c == 'U') {
    int i = stores::kitFind(larder, x, thisMonth());
    if (i < 0) { toast("None in store"); return; }
    char s[48];
    snprintf(s, sizeof(s), "Used one: %s", larder.it[i].name);
    larder.use(i, 1);
    storesSave();
    toast(s);
  }
  if (c == 'N') { if (own_shown) toast("Your list: edit mylist.csv"); else { kit_skip ^= 1u << fsel; kitSave(); } }
}
static void preparePlan() {
  static char v[3][16];
  snprintf(v[0], 16, "< %d >", plan.people);
  snprintf(v[1], 16, "< %g L >", plan.litres_x2 / 2.0);
  snprintf(v[2], 16, "< %d >", plan.kcal);
  listMove(fsel, ftop, 3, Key{ K_NONE }, LIST_ROWS);
  rows[0] = { "People", v[0], NULL, 0, false };
  rows[1] = { "Water each, a day", v[1], NULL, 0, false };
  rows[2] = { "Calories each, a day", v[2], NULL, 0, false };
  nrows = 3;
}
static void keyPlan(const Key& k) {
  listMove(fsel, ftop, 3, k, LIST_ROWS);
  int d = k.code == K_RIGHT || k.code == K_ENTER ? 1 : k.code == K_LEFT ? -1 : 0;
  if (!d) return;
  if (fsel == 0) plan.people = constrain(plan.people + d, 1, 50);
  if (fsel == 1) plan.litres_x2 = constrain(plan.litres_x2 + d, 2, 60);
  if (fsel == 2) plan.kcal = constrain(plan.kcal + d * 100, 800, 5000);
  storesSave();
}

// ================================================================ tools

enum { K_TORCH, K_NIGHT, K_SOS, K_WHERE, K_REPORT, K_TIMERS, K_LOG, K_WAYBACK, K_SKY, K_FLASH, K_GUARD, K_LEVEL, K_POWER, K_COVER, K_TOOLS };
static bool torch_sos, torch_on;
static uint32_t torch_at;
static Sky sky_view;
static char sky_s[4][40];
static sky::SunState sky_state;

static bool sos_now;
bool fieldFullLight() { return sos_now; }
static bool skyNow(sky::Sun& s) {
  double la, lo;
  if (!client.clockSynced() || !myPosition(la, lo)) return false;
  s = sky::sun(client.now(), la, lo);
  return true;
}
static void lightLeft(char* out, int size, const sky::Sun& s) {
  uint32_t now = client.now();
  if (now < s.rise) { uint32_t m = (s.rise - now) / 60; snprintf(out, size, "Light in %u h %u min", (unsigned)(m / 60), (unsigned)(m % 60)); }
  else if (now < s.set) { uint32_t m = (s.set - now) / 60; snprintf(out, size, "%u h %u min of light left", (unsigned)(m / 60), (unsigned)(m % 60)); }
  else snprintf(out, size, "The sun has set");
}
static bool sky_ok;
static void prepareSky() {
  sky::Sun s;
  sky_ok = skyNow(s);
  if (!sky_ok) return;
  sky_state = s.state;
  if (s.state == sky::NORMAL) { fmtTime(sky_s[0], s.rise); fmtTime(sky_s[1], s.set); lightLeft(sky_s[2], 40, s); }
  else { strcpy(sky_s[0], "-"); strcpy(sky_s[1], "-"); strcpy(sky_s[2], s.state == sky::NEVER_SETS ? "The sun stays up today" : "The sun stays down today"); }
  sky::Moon m = sky::moon(client.now());
  snprintf(sky_s[3], 40, "%s, %d%%", m.name, m.lit);
  sky_view = { sky_s[0], sky_s[1], sky_s[2], sky_s[3], m.lit, m.age < 14.77f };
  double la, lo;
  if (myPosition(la, lo) && la < 0) sky_view.waxing = !sky_view.waxing;   // seen the other way up
}
static bool morse(uint32_t ms) {   // SOS, 180 ms a dot, with a pause between
  static const char S[] = "1010100011101110111000101010000000";
  return S[(ms / 180) % (sizeof(S) - 1)] == '1';
}
static void prepareTools() {
  listMove(fsel, ftop, K_TOOLS, Key{ K_NONE }, LIST_ROWS);
  static const char* const N[] = { "Torch", "Red night screen", "SOS light and sound", "Where am I", "Incident report", "Timers", "Logbook", "Will I make it back?", "Sun and moon",
                                   "Lightning distance", "Movement alarm", "Level and solar panel", "Battery calculator", "Radio coverage" };
  static_assert(sizeof(N) / sizeof(N[0]) == K_TOOLS, "a name for each");
  nrows = 0;
  for (int i = ftop; i < K_TOOLS && nrows < LIST_ROWS; i++, nrows++) {
    char* v = cell[nrows][1];
    v[0] = 0;
    int t = timerNext();
    if (i == K_TORCH && prefs.night) strcpy(v, "red");
    if (i == K_NIGHT) strcpy(v, prefs.night ? "on" : "off");
    if (i == K_COVER && wd.on) strcpy(v, "logging");
    if (i == K_GUARD && guard != G_OFF) strcpy(v, "on");
    if (i == K_TIMERS && t >= 0) tools::fmtSpan(v, 48, max<int32_t>(0, tools::left(timers[t], client.now())));
    rows[nrows] = { N[i], v, NULL, 0, false };
  }
}
static void keyTools(const Key& k) {
  listMove(fsel, ftop, K_TOOLS, k, LIST_ROWS);
  if (k.code != K_ENTER) return;
  static const Screen TO[] = { S_TORCH, S_TOOLS, S_TORCH, S_WHERE, S_REPORT, S_TIMERS, S_LOG, S_WAYBACK, S_SKY, S_FLASH, S_GUARD, S_LEVEL, S_POWER, S_SCOUT };
  if (fsel == K_TORCH || fsel == K_SOS) { torch_sos = fsel == K_SOS; torch_at = millis(); }
  if (fsel == K_NIGHT) { prefs.night = !prefs.night; prefsSave(); return; }
  go(TO[fsel]);
}

static Big big;
static char big_s[4][48];
static void bigIs(const char* figure, const char* a = NULL, const char* b = NULL, const char* c = NULL, bool warn = false) {
  if (figure != big_s[0]) snprintf(big_s[0], sizeof(big_s[0]), "%s", figure);
  big = { big_s[0], { a, b, c }, warn };
}

// ---- where am I ----
static bool oldFix() {   // too old to give to others as "here"
  if (gpsAgeSecs() <= 600) return false;
  if (gps_state != GPS_SEARCH) gpsRequest();
  toast("Old position. Looking for a new one");
  return true;
}
static bool whereText(char* out, int size, bool with_degrees) {
  geo::Pos p;
  if (!herePos(p)) return false;
  char g[16];
  bool uk = tools::osGrid(p, g, sizeof(g));
  if (uk && with_degrees) snprintf(out, size, "%s, %.5f %.5f", g, geo::lat(p), geo::lon(p));
  else if (uk) snprintf(out, size, "%s", g);
  else snprintf(out, size, "%.5f %.5f", geo::lat(p), geo::lon(p));
  return true;
}
static void prepareWhere() {
  geo::Pos p;
  if (!herePos(p)) { bigIs(gps_state == GPS_SEARCH ? "Looking..." : "No position", "Go outdoors, with a clear sky", "The first time can take minutes"); return; }
  whereText(big_s[0], sizeof(big_s[0]), false);
  snprintf(big_s[1], 48, "%.5f, %.5f", geo::lat(p), geo::lon(p));
  char t[16];
  ago(t, sizeof(t), gps_pos.at);
  snprintf(big_s[2], 48, "Within about %u m, %s", gps_pos.acc_m, t);
  char g[16];
  bool old = gpsAgeSecs() > 600, uk = tools::osGrid(p, g, sizeof(g));
  const char* again = "Old position: Enter for a new one";
  if (uk) bigIs(big_s[0], "Ordnance Survey grid reference", big_s[1], old ? again : big_s[2], old);
  else bigIs(big_s[0], "Latitude and longitude", big_s[2], old ? again : NULL, old);
}
static void keyWhere(const Key& k) {
  if (upper(k) != 'S') sure = false;
  if (k.code == K_ENTER) { gpsRequest(); toast("Looking for GPS"); }
  if (upper(k) == 'S') {
    char w[64], m[90];
    if (!whereText(w, sizeof(w), true)) { toast("No position yet"); return; }
    if (groupIndex() < 0 || !groupPrivate()) { toast("Only to a private group: see Check-in"); return; }
    if (!radioReady() || oldFix()) return;
    if (!sure) { sure = true; toast("S again sends it to your group"); return; }
    sure = false;
    snprintf(m, sizeof(m), "I am at %s", w);
    toast(groupSay(m) ? "Sent. Not a call for help" : "Could not send");
  }
  if (upper(k) == 'L') { char w[64]; if (gps_pos.at && oldFix()) return; toast(!whereText(w, sizeof(w), false) ? "No position yet" : logAdd("Position noted") ? "In the logbook" : "SD card not writable"); }
}

// ---- incident report ----
static tools::Report rep;
static int rep_field;
static void prepareReport() {
  static const char* const N[] = { "What happened", "Where", "Hazards", "People hurt", "Help needed" };
  const char* v[] = { rep.what, rep.where, rep.hazards, rep.hurt, rep.need };
  listMove(fsel, ftop, 5, Key{ K_NONE }, LIST_ROWS);
  for (nrows = 0; nrows < 5; nrows++) rows[nrows] = { N[nrows], v[nrows][0] ? v[nrows] : "-", NULL, 0, false };
}
static int reportParts(char out[tools::REPORT_PARTS][161], int limit, bool place) {
  char w[64] = "", c[8] = "--:--";
  if (place && whereText(w, sizeof(w), true) && gpsAgeSecs() > 600) {   // better than none, but it says so
    uint32_t m = gpsAgeSecs() / 60;
    int n = strlen(w);
    if (m < 120) snprintf(w + n, sizeof(w) - n, " (%u min old)", (unsigned)m); else snprintf(w + n, sizeof(w) - n, " (%u h old)", (unsigned)(m / 60));
  }
  if (client.clockSynced()) fmtTime(c, client.now());
  return tools::report(rep, c, w, limit, out);
}
static void keyReport(const Key& k) {
  char c = upper(k);
  listMove(fsel, ftop, 5, k, LIST_ROWS);
  if (c != 'S') sure = false;
  if (c != 'X') wipe = false;
  if (k.code == K_ENTER) {
    static const char* const P[] = { "What happened?", "Where? Your position is added", "Fire, water, traffic, gas...", "How many, how badly?", "What do you need?" };
    char* const f[] = { rep.what, rep.where, rep.hazards, rep.hurt, rep.need };
    rep_field = fsel;
    askText("Incident report", P[fsel], "Short and plain", fsel == 3 ? 20 : 40, f[fsel], S_REPORT, [](const char* s) {
      char* const f[] = { rep.what, rep.where, rep.hazards, rep.hurt, rep.need };
      strlcpy(f[rep_field], s, rep_field == 3 ? sizeof(rep.hurt) : sizeof(rep.what));
      fsel = min(rep_field + 1, 4);
    });
    return;
  }
  if (c == 'X') { if (wipe) memset(&rep, 0, sizeof(rep)); toast(wipe ? "Cleared" : "X again clears all of it"); wipe = !wipe; }
  if (c != 'S' && c != 'L') return;
  static char out[tools::REPORT_PARTS][161];
  int n = reportParts(out, c == 'S' ? groupLimit() : 160, c == 'L' || groupPrivate());
  if (!n) { toast("Fill something in first"); return; }
  if (c == 'L') {
    bool ok = true;
    for (int i = 0; i < n && ok; i++) ok = logAdd(out[i]);
    toast(ok ? "In the logbook" : "SD card not writable");
    return;
  }
  if (groupIndex() < 0) { toast("Choose a group in Check-in first"); return; }
  if (!radioReady()) return;
  if (!sure) { sure = true; toast(groupPrivate() ? "S again sends it to your group" : "Public group: no position. S again"); return; }
  sure = false;
  int sent = 0;
  while (sent < n && groupSay(out[sent])) sent++;
  char t[48];
  if (sent == n) strcpy(t, "Sent to your group, not 999 or 112"); else snprintf(t, sizeof(t), "ONLY %d of %d parts sent", sent, n);
  toast(t);
}

// ---- timers ----
static char timer_name[20];
static void prepareTimers() {
  listMove(fsel, ftop, tools::TIMERS, Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < tools::TIMERS && nrows < LIST_ROWS; i++, nrows++) {
    const tools::Timer& t = timers[i];
    snprintf(cell[nrows][0], 48, "%s", t.on ? t.name : "Free");
    cell[nrows][1][0] = 0;
    if (t.on && t.rung) { char l[16]; tools::fmtSpan(l, sizeof(l), max<int32_t>(0, -tools::left(t, client.now()))); snprintf(cell[nrows][1], 48, "ended %s ago", l); }
    else if (t.on) tools::fmtSpan(cell[nrows][1], 48, max<int32_t>(0, tools::left(t, client.now())));
    if (sure && i == fsel) strcpy(cell[nrows][1], t.rung ? "X again removes" : "X again stops it");
    rows[nrows] = { cell[nrows][0], cell[nrows][1], NULL, 0, t.on && !t.rung && tools::left(t, client.now()) <= 0 };
  }
}
static void keyTimers(const Key& k) {
  char c = upper(k);
  if (c != 'X') sure = false;
  listMove(fsel, ftop, tools::TIMERS, k, LIST_ROWS);
  bool room = false;
  for (auto& t : timers) room |= !t.on || t.rung;
  if ((k.code == K_ENTER || c == 'A') && !room) toast("All six are in use: X twice stops one");
  else if (k.code == K_ENTER || c == 'A') askText("New timer", "What for?", "Tea, boil water, my watch", 18, "", S_TIMERS, [](const char* s) {
    strlcpy(timer_name, s, sizeof(timer_name));
    askText("New timer", "How long?", "10 = minutes, 1:30 = hours, 45s", 10, "", S_TIMERS, [](const char* s) {
      uint32_t sec;
      if (!tools::parseSpan(s, sec)) { toast("Like 10, 1:30, 45s or 2h"); return; }
      toast(timerSet(timer_name, sec) ? "Running. Keep the device on" : "All six are in use");
    });
  });
  if (c == 'X' && timers[fsel].on) { if (sure) timerStop(fsel); sure = !sure; }
}

// ---- logbook ----
static char* log_buf;
static const char* log_line[LOG_SHOWN];
static int log_n;
constexpr int LOG_BUF = 5000;
static void logOpen() {
  if (!log_buf) log_buf = (char*)malloc(LOG_BUF);
  log_n = log_buf ? logRead(log_buf, LOG_BUF, log_line) : -1;
}
static void logClose() { free(log_buf); log_buf = NULL; log_n = 0; }
static const char* logText(int i) { const char* a = strchr(log_line[i], ','); const char* b = a ? strchr(a + 1, ',') : NULL; return b ? b + 1 : log_line[i]; }
static void prepareLog() {
  int n = max(log_n, 0);
  listMove(fsel, ftop, n, Key{ K_NONE }, LIST_ROWS);
  nrows = 0;
  for (int i = ftop; i < n && nrows < LIST_ROWS; i++, nrows++) {
    snprintf(cell[nrows][0], 48, "%s", logText(i));
    snprintf(cell[nrows][1], 48, "%.11s", strlen(log_line[i]) > 16 && log_line[i][4] == '-' ? log_line[i] + 5 : "");   // "12-28 14:05"
    rows[nrows] = { cell[nrows][0], cell[nrows][1], NULL, 0, false };
  }
}
static void keyLog(const Key& k) {
  listMove(fsel, ftop, max(log_n, 0), k, LIST_ROWS);
  if (upper(k) == 'A') { askText("Logbook", "What do you want to note?", "Time and place are added", 120, "", S_LOG, [](const char* s) {
    if (!s[0]) return;
    toast(logAdd(s) ? "Noted" : "NOT SAVED: SD card");
    logOpen();
  }); return; }
  if (k.code == K_ENTER && fsel < log_n) go(S_NOTE);
}
static int note_at;
static int note_top;
static void drawNote() {
  char h[24], where[40];
  const char* a = strchr(log_line[note_at], ',');
  const char* b = a ? strchr(a + 1, ',') : NULL;
  snprintf(h, sizeof(h), "%.*s", a ? min((int)(a - log_line[note_at]), 16) : 0, log_line[note_at]);
  snprintf(where, sizeof(where), "%.*s", a && b ? min((int)(b - a - 1), 38) : 0, a ? a + 1 : "");
  drawHeader(hg, TOOLS, h, where);
  note_top = drawText(hg, logText(note_at), note_top);
  drawFooter(hg, "` back");
}

// ---- will I make it back? ----
static int back_to;             // 0 = the start of the trail, then the saved places
static float back_kmh = 4;
static bool back_can, back_cut;
static void prepareWayBack() {
  geo::Pos here, to;
  int n = places.count();
  if (back_to > n) back_to = 0;   // a place was removed since
  bool trail = back_to == 0;
  if (trail && !track.n && n) { back_to = 1; trail = false; }
  if (trail ? !track.n : back_to > n) { bigIs("Where to?", "Record a trail, or save a place", "such as Car or Home, in Trail"); return; }
  to = trail ? track.p[0] : places.p[back_to - 1].pos;
  sky::Sun sun;
  if (!herePos(here) || gpsAgeSecs() > 900) { bigIs("No position", "Go outdoors for a new one"); if (gps_state != GPS_SEARCH) gpsRequest(); return; }
  if (!skyNow(sun) || sun.state != sky::NORMAL) { bigIs("No sunset time", !client.clockSynced() ? "The clock is not set" : sun.state == sky::NEVER_SETS ? "The sun does not set today" : "The sun does not rise today"); return; }
  uint32_t now = client.now();
  float reach = max<float>(25, gps_pos.acc_m * 1.5f);
  double m = trail ? trail::metresBack(track, here, reach) : geo::distM(here, to), across = trail ? trail::metresBack(track, here, reach, true) : m;
  back_can = trail && across < m * 0.7 && m - across > 300;   // the trail passes here on an earlier stretch. Only they can see whether they can cross to it
  if (!back_can) back_cut = false;
  if (back_cut) m = across;
  tools::Return r = tools::wayBack(m, trail, back_kmh, now < sun.set ? sun.set - now : 0);
  char d[12], by[8];
  geo::fmtDist(d, sizeof(d), m);
  if (trail) snprintf(big_s[1], 48, back_cut ? "%s if you cut across here, %g km/h" : back_can ? "%s all the way round at %g km/h" : "%s to the start at %g km/h", d, back_kmh);
  else snprintf(big_s[1], 48, "%s direct to %s, %g km/h", d, places.p[back_to - 1].name, back_kmh);
  if (now < sun.rise) { fmtTime(d, sun.rise); snprintf(big_s[2], 48, "Sunrise %s. Wait, or take a light", d); bigIs("It is dark", big_s[1], big_s[2]); big.warn = true; return; }
  if (now >= sun.set) { bigIs("It is dark", big_s[1], "Take a light, or stay where you are"); big.warn = true; return; }
  int32_t latest = r.spare_s - 1800;
  fmtTime(by, now + max<int32_t>(latest, 0));
  snprintf(big_s[2], 48, "Walking time about %d h %02d min", (int)(r.need_s / 3600), (int)(r.need_s / 60 % 60));
  fmtTime(d, sun.set);
  snprintf(big_s[3], 48, "Sunset %s. Hills take longer", d);
  if (back_can && !back_cut) { char s[12]; geo::fmtDist(s, sizeof(s), across); snprintf(big_s[3], 48, "Enter: %s if you can cut across here", s); }
  char f[24];
  if (r.ok) snprintf(f, sizeof(f), "Go by %s", by); else strcpy(f, r.spare_s > 0 ? "Go now" : "Too late");
  bigIs(f, big_s[1], big_s[2], big_s[3], !r.ok);
}
static void keyWayBack(const Key& k) {
  if (k.code == K_LEFT || k.code == K_RIGHT) back_kmh = constrain(back_kmh + (k.code == K_RIGHT ? 0.5f : -0.5f), 1.0f, 6.0f);
  if (k.code == K_ENTER && back_can && !back_cut) back_cut = true;
  else if (k.code == K_ENTER) { back_cut = false; back_to = (back_to + 1) % (places.count() + 1); }
}

// ---- lightning ----
static uint32_t flash_at, flash_ms, flash_none;
static void prepareFlash() {
  if (flash_at) {
    uint32_t t = millis() - flash_at;
    if (t > 90000) { flash_at = flash_ms = 0; flash_none = 1; }
  }
  if (flash_none) { bigIs("No thunder", "More than 30 km away, or not heard", "Enter at the next flash"); return; }
  if (flash_at) {
    uint32_t t = millis() - flash_at;
    char f[16];
    snprintf(f, sizeof(f), "%.1f km", tools::lightningKm(t));
    bigIs(f, "Enter when you hear the thunder");
    return;
  }
  if (!flash_ms) { bigIs("Press Enter", "at the flash", "and again at the thunder"); return; }
  char f[16];
  snprintf(f, sizeof(f), "%.1f km", tools::lightningKm(flash_ms));
  bigIs(f, "If you can hear it, it can strike you", "Get into a building or a car", "Wait 30 minutes after the last thunder", true);
}
static void keyFlash(const Key& k) {
  if (k.code != K_ENTER) return;
  flash_none = 0;
  if (flash_at) { flash_ms = millis() - flash_at; flash_at = 0; } else { uint32_t t = millis(); flash_at = t ? t : 1; }   // not | 1: that can lie a millisecond ahead
}

// ---- level and solar panel ----
static float level_zero[3], level_g[3];
static bool level_ok, level_own;
static void prepareLevel() {
  float g[3];
  level_ok = motionRead(g);
  if (!level_ok) { bigIs("No sensor", "The motion sensor does not answer"); return; }
  for (int i = 0; i < 3; i++) level_g[i] = level_g[i] * 0.7f + g[i] * 0.3f;   // calms the figures
  static const float UP[3] = { 0, 0, 1 }, DOWN[3] = { 0, 0, -1 };
  double t = level_own ? tools::tilt(level_g, level_zero) : min(tools::tilt(level_g, UP), tools::tilt(level_g, DOWN));
  char f[16];
  snprintf(f, sizeof(f), "%.1f\xC2\xB0", t);
  double la, lo;
  sky::Sun sun;
  bool known = client.clockSynced() && myPosition(la, lo);
  double tilt = known ? tools::solarTilt(la, client.now()) : 0;
  if (known && skyNow(sun) && sun.state == sky::NEVER_RISES) strcpy(big_s[1], "Solar panel: the sun stays down today");
  else if (known) snprintf(big_s[1], 48, "Solar panel today: %.0f\xC2\xB0, facing %s", fabs(tilt), tilt >= 0 ? "south" : "north");
  else strcpy(big_s[1], "Solar angle: needs clock and position");
  bigIs(f, level_own ? "from the surface you set" : t < 0.7 ? "Level" : "from level. Lay it flat on its back", big_s[1]);
}
static void keyLevel(const Key& k) {
  if (k.code != K_ENTER || !level_ok) return;
  level_own = !level_own;
  if (level_own) memcpy(level_zero, level_g, sizeof(level_zero));
  toast(level_own ? "This is zero now" : "Measuring from level again");
}

// ---- movement alarm ----
static void prepareGuard() {
  char f[24];
  const char* tell = guard_tell && groupPrivate() && radio_ok ? "T: tells your private group too" : "T: also tell your group";
  if (guard == G_OFF) bigIs("Off", "Put it on a door, bag or bike", tell);
  else if (guard == G_COUNTDOWN) { snprintf(f, sizeof(f), "%d", guardSecs()); bigIs(f, "Put it down and leave it still", tell); }
  else if (guard == G_WATCHING) bigIs("Watching", "Sounds for 30 s when it is moved", tell);
  else bigIs("MOVED", "Somebody or something moved it", NULL, NULL, true);
}
static void keyGuard(const Key& k) {
  if (k.code == K_ENTER) { if (guard == G_OFF) { guardArm(); if (guard == G_OFF) toast("The motion sensor does not answer"); } else guardOff(); }
  if (upper(k) == 'T') {
    if (groupIndex() < 0 || !groupPrivate()) { guard_tell = false; toast("Needs a private group: see Check-in"); return; }
    if (!radioReady()) { guard_tell = false; return; }
    guard_tell = !guard_tell;
  }
}

// ---- battery ----
static int bat_ah = 60, bat_kind, bat_w10 = 100;
static const struct { const char* name; float volts; int usable; } BAT[] = { { "12 V lead-acid", 12, 50 }, { "12 V LiFePO4", 12.8f, 80 }, { "24 V lead-acid", 24, 50 }, { "Power bank", 3.7f, 80 } };
static void preparePower() {
  static char v[4][24];
  tools::Power p = tools::battery(bat_ah, BAT[bat_kind].volts, BAT[bat_kind].usable, bat_w10 / 10.0);
  snprintf(v[0], 24, "< %d Ah >", bat_ah);
  snprintf(v[1], 24, "< %s >", BAT[bat_kind].name);
  snprintf(v[2], 24, "< %g W >", bat_w10 / 10.0);
  if (p.hours >= 48) snprintf(v[3], 24, "%.1f days", p.hours / 24); else snprintf(v[3], 24, "%d h %02d min", (int)p.hours, (int)(p.hours * 60) % 60);
  listMove(fsel, ftop, 3, Key{ K_NONE }, LIST_ROWS);
  rows[0] = { "Capacity", v[0], NULL, 0, false };
  rows[1] = { "Kind", v[1], NULL, 0, false };
  rows[2] = { "Uses", v[2], NULL, 0, false };
  rows[3] = { "Lasts about", v[3], NULL, 0, false };
  nrows = 4;
}
static void keyPower(const Key& k) {
  listMove(fsel, ftop, 3, k, LIST_ROWS);
  int d = k.code == K_RIGHT || (k.code == K_ENTER && fsel == 1) ? 1 : k.code == K_LEFT ? -1 : 0;
  if (d && fsel == 0) bat_ah = constrain(bat_ah + d * (bat_ah + (d < 0 ? -1 : 0) >= 100 ? 10 : bat_ah + (d < 0 ? -1 : 0) >= 20 ? 5 : 1), 1, 1000);
  if (d && fsel == 1) bat_kind = (bat_kind + 4 + d) % 4;
  if (d && fsel == 2) bat_w10 = constrain(bat_w10 + d * (bat_w10 + (d < 0 ? -1 : 0) >= 1000 ? 100 : bat_w10 + (d < 0 ? -1 : 0) >= 100 ? 10 : 5), 5, 30000);
  if (k.code == K_ENTER && fsel != 1) askText("Battery", fsel ? "Watts it uses:" : "Amp-hours on the label:", fsel ? "Amps x volts, or see its label" : "mAh / 1000 = Ah", 6, "", S_POWER, [](const char* s) {
    double x = atof(s);
    if (!(x > 0)) { toast("It needs a number"); return; }
    x = min(x, 100000.0);
    if (fsel == 0) bat_ah = constrain((int)(x + 0.5), 1, 1000); else bat_w10 = constrain((int)(x * 10 + 0.5), 5, 30000);
  });
}

// ================================================================ lock

static char pin[12];
static void keyLock(const Key& k) {
  if (!lockSet()) {   // the PIN can't be read any more
    if (upper(k) != 'X') { sure_x = false; return; }
    if (sure_x) storeWipe();
    sure_x = true;
    return;
  }
  int n = strlen(pin);
  if (lockWaitSecs()) return;
  if (k.code == K_DEL && n) pin[n - 1] = 0;
  if (k.code != K_CHAR || !isalnum((uint8_t)k.ch) || n >= (int)sizeof(pin) - 1) { if (k.code != K_ENTER || !n) return; }
  else { pin[n] = k.ch; pin[n + 1] = 0; if (k.code != K_ENTER) return; }
  LockTry r = lockTry(pin);
  memset(pin, 0, sizeof(pin));
  if (r == LOCK_WIPE) storeWipe();
  if (r == LOCK_OPEN) uiUnlocked(); else toast("Wrong PIN");
}

// ================================================================ dispatch

bool fieldScreen(Screen s) { return s >= S_CHECKIN && s <= S_LOCK; }

App fieldApp(Screen s) {
  if (s <= S_GROUP) return CHECKIN;
  if (s <= S_GUIDE) return TRAIL;
  if (s <= S_READ) return LIBRARY;
  if (s <= S_PLAN) return STORES;
  if (s < S_LOCK) return TOOLS;
  return MESH;
}

Screen fieldBack(Screen s) {
  switch (s) {
    case S_GROUP: return S_CHECKIN;
    case S_MAP: case S_PLACES: return S_TRAIL;
    case S_GUIDE: return guide_back;
    case S_ARTICLES: return S_LIBRARY;
    case S_READ: return lib_cat < 0 ? S_LIBRARY : S_ARTICLES;
    case S_PLAN: case S_KIT: return S_STORES;
    case S_NOTE: return S_LOG;
    case S_TORCH: case S_SKY: case S_WHERE: case S_REPORT: case S_TIMERS: case S_LOG: case S_WAYBACK: case S_FLASH: case S_LEVEL: case S_GUARD: case S_POWER: return S_TOOLS;
    default: return S_HOME;
  }
}

static bool inLibrary(Screen s) { return s == S_LIBRARY || s == S_ARTICLES || s == S_READ; }
void fieldChange(Screen from, Screen to) {
  static Screen asked = S_HOME;            // the editor belongs to whoever opened it
  if (to == S_EDIT) { asked = from; return; }
  if (from == S_EDIT) from = asked;
  static int was_sel, was_top;             // the list to come back to after reading or being guided
  static int tools_sel, tools_top;
  if (to == S_GUIDE && from != S_GUIDE) heading = {};   // you may have turned round since
  if (from == S_FLASH && to != S_FLASH) flash_at = flash_ms = flash_none = 0;
  if (to == S_NOTE) { note_at = fsel; note_top = 0; }
  if (from == S_TOOLS && to != S_TOOLS) { tools_sel = fsel; tools_top = ftop; }
  bool deeper = from != to && (to == S_READ || to == S_GUIDE || to == S_NOTE), back = from == S_READ || from == S_GUIDE || from == S_NOTE;
  if (deeper) { was_sel = fsel; was_top = ftop; }
  if (from != to) person[0] = 0;
  if (from != to) { fsel = back ? was_sel : 0; ftop = back ? was_top : 0; }
  if (to == S_TOOLS && ((fieldScreen(from) && fieldBack(from) == S_TOOLS) || from == S_SCOUT)) { fsel = tools_sel; ftop = tools_top; }
  sure = false;
  bool in_log = from == S_LOG || from == S_NOTE, to_log = to == S_LOG || to == S_NOTE;
  if (to_log && !in_log) logOpen();
  if (in_log && !to_log) logClose();
  if (to == S_LEVEL && from != S_LEVEL) { level_own = false; if (motionOn()) { delay(20); motionRead(level_g); } }
  if (from == S_LEVEL && to != S_LEVEL) motionOff();
  if ((to == S_WHERE || to == S_REPORT || to == S_WAYBACK) && gpsAgeSecs() > 60) gpsRequest();
  if (!inLibrary(from) && inLibrary(to)) { query[0] = 0; lib_ready = libOpen(); }
  if (inLibrary(from) && !inLibrary(to)) libClose();
  if (from == S_READ && to != S_READ) libUnread();
  if (to == S_KIT && from == S_STORES) kitOpen();
  if (to == S_STORES || to == S_LOCK || !fieldScreen(to)) kitClose();
  static bool told_map, told_read;
  if (to == S_MAP && !told_map) { told_map = true; toast("; . , / move   - = zoom   Enter: me"); }
  if (to == S_READ && !told_read) { told_read = true; toast("Space: next page   F: find a word"); }
  if (to == S_MAP && from != S_MAP) { mapOpen(); map_follow = true; if (map_info.ok) map_zoom = constrain(map_zoom, map_info.minz, map_info.maxz); }
  if (from == S_MAP && to != S_MAP) mapClose();
  bool gps = to == S_MAP || to == S_GUIDE, had = from == S_MAP || from == S_GUIDE;
  if (gps != had) gpsTrackFor(GPS_FOR_MAP, gps);
  if (to == S_TRAIL && !gps_pos.at) gpsRequest();
  sure_c = sure_x = wipe = false;   // armed on this screen only
  sos_now = to == S_TORCH && torch_sos;
  if (from == S_TORCH && to != S_TORCH) { M5Cardputer.Speaker.stop(); applyBrightness(); }
  if (to == S_LOCK) memset(pin, 0, sizeof(pin));
}

void fieldPrepare(Screen s) {
  switch (s) {
    case S_CHECKIN:  prepareCheckin(); break;
    case S_GROUP:    prepareGroup(); break;
    case S_TRAIL:    prepareTrail(); break;
    case S_MAP:      prepareMap(); break;
    case S_PLACES:   preparePlaces(); break;
    case S_GUIDE:    prepareGuide(); break;
    case S_LIBRARY:  prepareLibrary(); break;
    case S_ARTICLES: prepareArticles(); break;
    case S_STORES:   prepareStores(); break;
    case S_KIT:      prepareKit(); break;
    case S_PLAN:     preparePlan(); break;
    case S_TOOLS:    prepareTools(); break;
    case S_SKY:      prepareSky(); break;
    case S_WHERE:    prepareWhere(); break;
    case S_REPORT:   prepareReport(); break;
    case S_TIMERS:   prepareTimers(); break;
    case S_LOG:      prepareLog(); break;
    case S_WAYBACK:  prepareWayBack(); break;
    case S_FLASH:    prepareFlash(); break;
    case S_LEVEL:    prepareLevel(); break;
    case S_GUARD:    prepareGuard(); break;
    case S_POWER:    preparePower(); break;
    case S_TORCH:
      torch_on = !torch_sos || morse(millis() - torch_at);
      M5Cardputer.Display.setBrightness(255);
      if (torch_sos) { if (torch_on) M5Cardputer.Speaker.tone(2700, 700); else M5Cardputer.Speaker.stop(); }
      uiStayOn();
      break;
    default: break;
  }
}

void fieldDraw(Screen s) {
  switch (s) {
    case S_CHECKIN: drawCheckin(); break;
    case S_GROUP: header(CHECKIN, "Your group"); drawList(hg, CHECKIN, rows, nrows, fsel - ftop); drawFooter(hg, "Enter choose", "Add one in Mesh"); break;
    case S_TRAIL: drawHeader(hg, TRAIL, "Trail", trail_right); drawList(hg, TRAIL, rows, nrows, fsel - ftop); drawFooter(hg, fsel == T_GET ? "" : "More below: Get maps", "Enter open"); break;
    case S_MAP: drawMap(); break;
    case S_PLACES:
      header(TRAIL, "Saved places");
      if (nrows) drawList(hg, TRAIL, rows, nrows, fsel - ftop); else drawEmpty(hg, TRAIL, "No saved places", "Use Save this spot, or ask your group to send a meeting place");
      if (nrows) drawFooter(hg, "Enter guide me", "X remove");
      break;
    case S_GUIDE: header(TRAIL, "Trail"); drawGuide(hg, guide); if (guide_track && guide_cut >= 0) drawFooter(hg, "The trail passes here", "C cut across"); else drawFooter(hg, "No compass: the arrow needs you to walk"); break;
    case S_LIBRARY: drawLibrary(); break;
    case S_ARTICLES: header(LIBRARY, library::categoryName(library::CATEGORIES[max(lib_cat, 0)])); if (nrows) drawList(hg, LIBRARY, rows, nrows, fsel - ftop); else drawEmpty(hg, LIBRARY, "Only guides for another country", "Fn and R together show them"); if (lib_hidden) drawFooter(hg, nrows ? "Enter read" : "", hiddenNote()); break;
    case S_READ: {
      char p[16];
      int last = max(1, lib_nlines - READ_ROWS);
      snprintf(p, sizeof(p), "%d%%", min(100, read_top * 100 / last));
      drawHeader(hg, LIBRARY, read_title, lib_nlines > READ_ROWS ? p : "");
      drawReader(hg, lib_text, lib_lines, lib_nlines, read_top);
      break;
    }
    case S_STORES:
      header(STORES, "Stores");
      if (nrows) drawSupplies(hg, supplies); else drawEmpty(hg, STORES, "Nothing in store yet", "Press S for a checklist, or A to add what you have");
      if (nrows) drawFooter(hg, client.clockSynced() ? "S list  A add  U use  X" : "No clock: dates ignored", "P plan  E save");
      break;
    case S_KIT: drawHeader(hg, STORES, own_shown ? "My list" : "UK list, 3 days", kit_right); drawList(hg, STORES, rows, nrows, fsel - ftop); drawFooter(hg, "Enter add  U used", own_shown ? "L: UK list" : own_count ? "N no need  L: mine" : "N not needed"); break;
    case S_PLAN: header(STORES, "Plan"); drawList(hg, STORES, rows, nrows, fsel); drawFooter(hg, ", / change", "Bodies differ: a guide only"); break;
    case S_TOOLS: { char n[12]; snprintf(n, sizeof(n), "%d of %d", fsel + 1, (int)K_TOOLS); drawHeader(hg, TOOLS, "Tools", n); drawList(hg, TOOLS, rows, nrows, fsel - ftop); drawFooter(hg, "; . move", "Enter open"); break; }
    case S_WHERE:   header(TOOLS, "Where am I"); drawBig(hg, TOOLS, big); drawFooter(hg, "S send  L log", "Enter new fix"); break;
    case S_REPORT:  header(TOOLS, "Incident report"); drawList(hg, TOOLS, rows, nrows, fsel); drawFooter(hg, "Enter edit", "S send  L log  X"); break;
    case S_TIMERS:  header(TOOLS, "Timers"); drawList(hg, TOOLS, rows, nrows, fsel - ftop); drawFooter(hg, "A new   X stop", "Only while on"); break;
    case S_LOG:
      header(TOOLS, "Logbook");
      if (nrows) drawList(hg, TOOLS, rows, nrows, fsel - ftop); else drawEmpty(hg, TOOLS, log_n < 0 ? "No SD card" : "Nothing noted yet", "Notes are saved to logbook.csv with time and place");
      drawFooter(hg, "A add", nrows ? "Enter read" : "");
      break;
    case S_NOTE:    drawNote(); break;
    case S_WAYBACK: header(TOOLS, "Will I make it back?"); drawBig(hg, TOOLS, big); drawFooter(hg, ", / speed", "Enter where to"); break;
    case S_FLASH:   header(TOOLS, "Lightning"); drawBig(hg, TOOLS, big); drawFooter(hg, flash_at ? "Enter: thunder" : "Enter: flash"); break;
    case S_LEVEL:   header(TOOLS, "Level"); drawBig(hg, TOOLS, big); drawFooter(hg, level_own ? "Enter: from level" : "Enter: zero here"); break;
    case S_GUARD:   header(TOOLS, "Movement alarm"); drawBig(hg, TOOLS, big); drawFooter(hg, guard == G_OFF ? "Enter: on in 10 s" : "Enter: off", "Not a burglar alarm"); break;
    case S_POWER:   header(TOOLS, "Battery calculator"); drawList(hg, TOOLS, rows, nrows, fsel); drawFooter(hg, ", / change  Enter type", "Rough guide"); break;
    case S_TORCH: hg.fill(torch_on ? Rgb{ 255, 255, 255 } : Rgb{ 0, 0, 0 }); break;
    case S_SKY:
      header(TOOLS, "Sun and moon");
      if (sky_ok) drawSky(hg, sky_view); else drawEmpty(hg, TOOLS, "It needs the time and a position", "Go outdoors and open Trail for a GPS fix");
      break;
    case S_LOCK: {
      Lock l = {};
      clockNow(l.clock);
      l.typed = strlen(pin);
      l.len = max(4, l.typed);
      l.unread = unreadCount();
      static char note[40];
      uint32_t w = lockWaitSecs();
      if (w) snprintf(note, sizeof(note), "Too many tries. Wait %u s", (unsigned)w); else strcpy(note, "Type your PIN, then Enter");
      if (!lockSet()) {
        strcpy(note, sure_x ? "X again: messages, settings gone" : "PIN unreadable. Restart, or X erases");
        l.typed = 0;
      }
      l.note = note;
      l.warn = w > 0 || !lockSet();
      drawLock(hg, l);
      break;
    }
    default: break;
  }
}

void fieldKey(Screen s, const Key& k) {
  switch (s) {
    case S_CHECKIN:  keyCheckin(k); break;
    case S_GROUP:    keyGroup(k); break;
    case S_TRAIL:    keyTrail(k); break;
    case S_MAP:      keyMap(k); break;
    case S_PLACES:   keyPlaces(k); break;
    case S_LIBRARY:  keyLibrary(k); break;
    case S_ARTICLES: if (k.code == K_CHAR && toupper(k.ch) == 'R' && k.fn) { nextRegion(); libCategory(lib_cat); fsel = ftop = 0; break; }
      listMove(fsel, ftop, lib_nresults, k, LIST_ROWS); if (k.code == K_ENTER && lib_nresults) openResult(fsel); break;
    case S_READ:     keyRead(k); break;
    case S_STORES:   keyStores(k); break;
    case S_KIT:      keyKit(k); break;
    case S_PLAN:     keyPlan(k); break;
    case S_TOOLS:    keyTools(k); break;
    case S_WHERE:    keyWhere(k); break;
    case S_REPORT:   keyReport(k); break;
    case S_TIMERS:   keyTimers(k); break;
    case S_LOG:      keyLog(k); break;
    case S_NOTE:     if (k.code == K_DOWN || k.code == K_CHAR) note_top++; if (k.code == K_UP && note_top) note_top--; break;
    case S_WAYBACK:  keyWayBack(k); break;
    case S_FLASH:    keyFlash(k); break;
    case S_LEVEL:    keyLevel(k); break;
    case S_GUARD:    keyGuard(k); break;
    case S_POWER:    keyPower(k); break;
    case S_TORCH:    if (!torch_sos || k.code == K_ENTER || k.code == K_BACK) go(S_TOOLS); break;   // fumbling must not end an SOS
    case S_GUIDE:    if (upper(k) == 'C' && guide_track && guide_cut >= 0) { guide_at = guide_cut; toast("Following the trail from here"); } break;
    case S_LOCK:     keyLock(k); break;
    default: break;
  }
}

bool fieldStale(Screen s) {
  if (s == S_TORCH) { uiStayOn(); return false; }
  if (s == S_READ || s == S_PLAN) return false;
  if (s == S_MAP) {   // reading tiles is slow: only when we have moved on the screen
    if (gps_pos_ms == map_seen) return false;
    geo::Pos here;
    if (!herePos(here)) return false;
    if (!map_follow) return true;
    geo::Px p = geo::project(here, map_zoom), q = { map_corner.x + W / 2, map_corner.y + H / 2 };
    return abs(p.x - q.x) + abs(p.y - q.y) > 3;
  }
  return true;
}
bool fieldFast(Screen s) {
  static uint32_t at;
  bool lively = (s == S_FLASH && flash_at) || s == S_LEVEL || (s == S_GUARD && guard == G_COUNTDOWN);
  if (lively && millis() - at > 120) { at = millis(); uiStayOn(); return true; }
  return s == S_TORCH && torch_sos && morse(millis() - torch_at) != torch_on;
}

uint8_t fieldBadges() {
  uint8_t b = 0;
  if (helpActive() || roster.helpCount() || roster.overdueCount(client.now(), overdueEvery())) b |= 1 << CHECKIN;
  if (recording) b |= 1 << TRAIL;
  if (wd.on) b |= 1 << TOOLS;
  return b;
}

void fieldHome(App a, char* h, int hs, char* d, int ds, bool& alert) {
  uint32_t now = client.now(), every = overdueEvery();
  char t[16];
  switch (a) {
    case CHECKIN: {
      int help = roster.helpCount(), late = roster.overdueCount(now, every);
      alert = help || late || helpActive() || !radio_ok;
      if (helpActive()) snprintf(h, hs, helpFailed() ? "HELP is NOT going out" : "Calling for help");
      else if (!radio_ok) { snprintf(h, hs, prefs.radio_off ? "Radio is off" : "No radio"); snprintf(d, ds, "You can't send or hear"); break; }
      else if (groupIndex() < 0) { snprintf(h, hs, "Choose your group"); snprintf(d, ds, "Then check in with one key"); break; }
      else if (help) snprintf(h, hs, help == 1 ? "1 needs help" : "%d need help", help);
      else if (late) snprintf(h, hs, late == 1 ? "1 not heard lately" : "%d not heard lately", late);
      else if (checkinEvery() && !every) { snprintf(h, hs, "Clock not set"); snprintf(d, ds, "Can't tell who is late"); alert = true; break; }
      else if (roster.count()) snprintf(h, hs, every ? "Everyone was heard" : "No calls for help");
      else snprintf(h, hs, "Nobody heard yet");
      if (own_ever) { ago(t, sizeof(t), own_checkin); snprintf(d, ds, "You: %s", t); } else snprintf(d, ds, "You have not checked in");
      break;
    }
    case TRAIL: {
      geo::Pos p;
      if (recording) {
        geo::fmtDist(t, sizeof(t), track.length_m);
        snprintf(h, hs, "Recording, %s", t);
        if (track.n && herePos(p)) { geo::fmtDist(t, sizeof(t), geo::distM(p, track.p[0])); snprintf(d, ds, "%s from the start", t); } else snprintf(d, ds, "%s", track_note);
      } else if (gps_pos.at) {
        ago(t, sizeof(t), gps_pos.at);
        snprintf(h, hs, "Position %s", t);
        snprintf(d, ds, "%d saved places", places.count());
      } else { snprintf(h, hs, "No position yet"); snprintf(d, ds, "Open it outdoors"); }
      break;
    }
    case LIBRARY:
      if (lib_count) { snprintf(h, hs, "%d guides", lib_count); snprintf(d, ds, "Open and type to search"); }
      else { snprintf(h, hs, "No guides yet"); snprintf(d, ds, "Open it to get them"); }
      break;
    case STORES: {
      stores::Days x = stores::days(larder, plan, thisMonth());
      if (!larder.count()) { snprintf(h, hs, "Nothing in store yet"); snprintf(d, ds, "How long could you last?"); break; }
      snprintf(h, hs, x.hold == 1 ? "1 day" : "%d days", x.hold);
      snprintf(d, ds, "%s runs out first", x.weakest == stores::WATER ? "Water" : "Food");
      break;
    }
    case TOOLS: {
      sky::Sun s;
      if (skyNow(s) && s.state == sky::NORMAL) {
        bool up = now >= s.rise && now < s.set;
        fmtTime(t, now < s.rise ? s.rise : s.set);
        snprintf(h, hs, now >= s.set ? "Sunset was %s" : up ? "Sunset %s" : "Sunrise %s", t);
        lightLeft(d, ds, s);
      } else { snprintf(h, hs, "Torch and SOS"); snprintf(d, ds, "Sun, moon, night screen"); }
      break;
    }
    default: break;
  }
}
