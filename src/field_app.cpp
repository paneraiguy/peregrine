#include <SD.h>
#include <SPIFFS.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <esp_mac.h>
#include <esp_rom_crc.h>
#include <esp_timer.h>
#include <esp32s3/rom/miniz.h>
#include <mbedtls/gcm.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#include <nvs.h>
#include "field/manifest.h"
#include "field/pack.h"
#include "hall/hall_view.h"
#include "field_app.h"
#include "fetch.h"
#include "chat_client.h"
#include "target.h"
#include "ui.h"
#include "wardrive.h"

// ================================================================ SD card

static int sd_users;
bool sdOpen() {
  if (!sd_users && !sdMount()) { sdUnmount(); return false; }
  sd_users++;
  return true;
}
void sdClose() { if (sd_users && --sd_users == 0) sdUnmount(); }

// ================================================================ check-in

checkin::Roster roster;
checkin::Stamp own_checkin;
bool own_ever;
static uint32_t own_sent_ts;             // sender_ts of our last check-in message, to find its echo count
struct HelpState { uint8_t active, sent; char note[32]; };
static HelpState help;
static uint32_t help_at;                 // millis() of the next repeat
static bool help_wait_fix;               // send again as soon as a fresh position arrives
static uint32_t help_fix_before;
static bool roster_dirty;
static uint32_t roster_save_at;

uint32_t gpsAgeSecs() { return gps_pos.at ? (millis() - gps_pos_ms) / 1000 : UINT32_MAX; }

uint32_t overdueEvery() { return client.clockSynced() && radio_ok ? checkinEvery() : 0; }

uint32_t checkinEvery() { return CHECKIN_HOURS[prefs.checkin_every % (sizeof(CHECKIN_HOURS) / 4)] * 3600; }

int groupIndex() {
  if (prefs.group[0] != CONV_CHANNEL) return -1;
  return client.channelByConv(prefs.group);
}
bool groupPrivate() {
  ChannelDetails ch;
  int i = groupIndex();
  return i > 0 && the_mesh.getChannel(i, ch) && ch.name[0] != '#';   // 0 is Public; a # channel's key comes from its name
}
void groupSet(int channel) {
  ChannelDetails ch;
  if (!the_mesh.getChannel(channel, ch) || !ch.name[0]) return;
  convOfChannel(prefs.group, ch.channel);
  prefsSave();
}

static void rosterTouch() { roster_dirty = true; roster_save_at = millis() + 5000; }
void rosterRemove(int i) { if (i >= 0 && i < roster.count()) { roster.remove(i); rosterTouch(); } }

void fieldClockSet(uint32_t was, uint32_t now) {
  roster.clock(was, now);
  own_checkin.clock(was, now);
  if (own_ever) fileSave("/own", &own_checkin, sizeof(own_checkin));
  rosterTouch();
}
void fieldChannelLeft(const uint8_t conv[]) {
  if (memcmp(conv, prefs.group, CONV_ID_LEN) != 0) return;
  memset(prefs.group, 0, sizeof(prefs.group));
  prefsSave();
}

bool checkinSend(checkin::Kind kind, const char* note, const geo::Pos* at) {
  int ch = groupIndex();
  if (ch < 0) return false;
  checkin::Report r = {};
  r.kind = kind;
  r.batt = kind == checkin::OK || kind == checkin::HELP ? battPercent() : -1;
  if (groupPrivate()) {
    if (at) { r.has_pos = true; r.pos = *at; }
    else if ((kind == checkin::HELP || (kind == checkin::OK && prefs.share_pos)) && gpsAgeSecs() < 3600) {
      r.has_pos = true;
      r.pos = geo::pos(gps_pos.lat, gps_pos.lon);
    }
  }
  StrHelper::strncpy(r.note, note, sizeof(r.note));
  char text[120];
  checkin::encode(text, sizeof(text), r);
  if (!radio_ok || !client.sendChannel(ch, text)) return false;
  if (kind == checkin::OK || kind == checkin::HELP) {
    own_checkin.set(client.now(), client.clockSynced());
    own_ever = true;
    own_sent_ts = msgAt(msgCount() - 1)->sender_ts;
    fileSave("/own", &own_checkin, sizeof(own_checkin));
  }
  return true;
}

int ownHeardBy() {
  if (!own_sent_ts) return -1;
  for (int i = msgCount() - 1; i >= 0; i--) {
    Msg* m = msgAt(i);
    if (m->out && m->sender_ts == own_sent_ts && memcmp(m->conv, prefs.group, CONV_ID_LEN) == 0) return m->attempt;
  }
  return 0;
}

static uint32_t helpGap() { return help.sent < 6 ? 600000UL : 1800000UL; }   // 10 min for the first hour, then 30: airtime is shared

static bool help_failed;
static bool helpSend() {
  help_failed = !checkinSend(checkin::HELP, help.note);
  if (!help_failed && help.sent < 255) help.sent++;
  help_at = millis() + (help_failed ? 20000UL : helpGap());   // nothing went out: try again soon
  fileSave("/help", &help, sizeof(help));
  return !help_failed;
}
bool helpFailed() { return help_failed; }
static void helpWantFix() { help_wait_fix = true; help_fix_before = gps_pos_ms; gpsRequest(); }
bool helpStart() {
  memset(&help, 0, sizeof(help));
  help.active = 1;
  helpWantFix();
  return helpSend();
}
bool helpNote(const char* note) { StrHelper::strncpy(help.note, note, sizeof(help.note)); return helpSend(); }
bool helpCancel() {
  help.active = 0;
  fileSave("/help", &help, sizeof(help));
  return checkinSend(checkin::OK, "help no longer needed");
}
bool helpActive() { return help.active; }
uint32_t helpNextSecs() { int32_t d = help_at - millis(); return d > 0 ? d / 1000 : 0; }

void fieldOnChannelText(const uint8_t conv[], const char* sender, const char* text) {
  if (memcmp(conv, prefs.group, CONV_ID_LEN) != 0) return;
  checkin::Report r;
  if (!checkin::decode(text, r)) return;
  char s[64];
  switch (r.kind) {
    case checkin::ROLL_CALL:
      snprintf(s, sizeof(s), "Roll call from %.20s: check in", sender);
      toastApp(hall::CHECKIN, "", s);
      beepPlay(2);
      break;
    case checkin::MEET:
      if (!r.has_pos || !groupPrivate()) break;   // strangers don't get to fill the list
      places.add(r.note[0] ? r.note : "Meeting place", r.pos, client.now(), trail::RALLY);
      placesSave();
      snprintf(s, sizeof(s), "Meet at %.30s: saved in Trail", r.note[0] ? r.note : "the meeting place");
      toastApp(hall::TRAIL, "", s);
      break;
    default:
      if (!roster.note(sender, r, client.now(), client.clockSynced())) break;
      rosterTouch();
      if (r.kind == checkin::HELP) {
        snprintf(s, sizeof(s), "%.24s NEEDS HELP", sender);
        toastApp(hall::CHECKIN, "", s);
        for (int i = 0; i < 6; i++) M5Cardputer.Speaker.tone(i & 1 ? 1800 : 2600, 180, 0, i == 0);
      }
  }
}

static void checkinLoop() {
  uint32_t ms = millis();
  if (help.active) {
    if (help_wait_fix && gps_pos.at && gps_pos_ms != help_fix_before) { help_wait_fix = false; helpSend(); }
    else if ((int32_t)(ms - help_at) >= 0) { helpSend(); helpWantFix(); }
  }
  static uint32_t next;
  if ((int32_t)(ms - next) < 0) return;
  next = ms + 10000;
  uint32_t every = overdueEvery(), now = client.now();
  if (!every || groupIndex() < 0) return;
  for (int i = 0; i < roster.count(); i++) {
    checkin::Person& p = roster.p[i];
    if (p.alerted || !roster.overdue(p, now, every) || ms / 1000 < every + every / 4) continue;   // alarms wait until we have listened that long ourselves
    p.alerted = 1;
    rosterTouch();
    char s[48];
    snprintf(s, sizeof(s), "%.24s has not been heard", p.name);
    toastApp(hall::CHECKIN, "", s);
    beepPlay(2);
    break;   // one at a time
  }
  static uint32_t nag_at;
  if (own_ever && (!own_checkin.t || (now > own_checkin.t && now - own_checkin.t > every)) && (!nag_at || ms - nag_at > 1800000UL)) {
    nag_at = ms | 1;
    toastApp(hall::CHECKIN, "", "Time to check in");   // never sent by itself: an automatic "I'm OK" would be a lie
    beepPlay(3);
  }
}

// ================================================================ trail

trail::Track track;
trail::Places places;
trail::Heading heading;
bool recording;
char track_note[32];
static char track_file[40];
static geo::Pos pending[24];
static uint32_t pending_t[24];
static int npending;
static uint32_t track_flush_at;
static const char GPX_TAIL[] = "</trkseg></trk></gpx>\n";

bool herePos(geo::Pos& p) {
  if (!gps_pos.at) return false;
  p = geo::pos(gps_pos.lat, gps_pos.lon);
  return true;
}
void placesSave() { fileSave("/places", &places, sizeof(places)); }

static void isoTime(char* s, int size, uint32_t t, const char* fmt) {
  time_t tt = t;
  struct tm tm;
  gmtime_r(&tt, &tm);
  strftime(s, size, fmt, &tm);
}

static bool track_lost;   // points that are only in memory and will not be written any more
static void trackFlush() {   // appends to the GPX file, which is complete after every write
  track_flush_at = millis() + 120000;
  if (!npending) return;
  if (!sdOpen()) { strcpy(track_note, "No SD card: kept in memory"); track_flush_at = millis() + 900000; return; }   // looking for a missing card is slow
  bool ok = true;
  if (!track_file[0]) {
    if (!SD.exists("/tracks")) SD.mkdir("/tracks");
    char t[24];
    isoTime(t, sizeof(t), pending_t[0], "%Y%m%d-%H%M%S");
    snprintf(track_file, sizeof(track_file), "/tracks/%s.gpx", t);
    File f = SD.open(track_file, FILE_WRITE);
    ok = f && f.print("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<gpx version=\"1.1\" creator=\"" PRODUCT_TITLE "\" xmlns=\"http://www.topografix.com/GPX/1/1\"><trk><trkseg>\n") && f.print(GPX_TAIL);
    if (f) f.close();
  }
  size_t size = 0;
  File f = ok ? SD.open(track_file, "r+") : File();
  if (f) size = f.size();
  ok = f && f.size() >= sizeof(GPX_TAIL) - 1 && f.seek(f.size() - (sizeof(GPX_TAIL) - 1));
  for (int i = 0; ok && i < npending; i++) {
    char t[24], line[96];
    isoTime(t, sizeof(t), pending_t[i], "%Y-%m-%dT%H:%M:%SZ");
    snprintf(line, sizeof(line), "<trkpt lat=\"%.6f\" lon=\"%.6f\"><time>%s</time></trkpt>\n", geo::lat(pending[i]), geo::lon(pending[i]), t);
    ok = f.print(line) > 0;
    size += strlen(line);
  }
  ok = ok && f.print(GPX_TAIL) > 0;
  if (f) f.close();
  if (ok) { File c = SD.open(track_file); ok = c && c.size() == size; if (c) c.close(); }   // close() doesn't report a full card
  sdClose();
  if (ok) npending = 0;
  strcpy(track_note, ok ? "Saved to the SD card" : "SD card not writable");
  if (!ok) track_file[0] = 0;
}

void trackStart() {
  track.clear();
  heading = {};
  npending = 0;
  track_lost = false;
  track_file[0] = 0;
  strcpy(track_note, "Waiting for GPS");
  recording = true;
  track_flush_at = millis() + 60000;
  gpsTrackFor(GPS_FOR_TRAIL, true);
}
void trackStop() {
  if (!recording) return;
  recording = false;
  gpsTrackFor(GPS_FOR_TRAIL, false);
  trackFlush();
}

static void trailLoop() {
  static uint32_t seen;
  if (gps_pos.at && gps_pos_ms != seen) {
    seen = gps_pos_ms;
    geo::Pos p = geo::pos(gps_pos.lat, gps_pos.lon);
    if (gps_pos.acc_m <= 50) {
      heading.update(p, gps_pos.acc_m);
      if (recording && track.add(p)) {
        if (npending < 24) { pending[npending] = p; pending_t[npending++] = gps_pos.at; }
        else track_lost = true;
      }
    }
  }
  if (recording && ((npending == 24 && strcmp(track_note, "No SD card: kept in memory")) || (npending && (int32_t)(millis() - track_flush_at) >= 0))) {
    trackFlush();
    if (npending == 24) { npending = 0; track_lost = true; }   // no card: the crumbs stay in memory, the file misses them
  }
}

// ================================================================ stores

stores::List larder;
stores::Plan plan = stores::DEFAULT_PLAN;
struct StoresFile { stores::Plan plan; stores::List list; };

void storesSave() {
  StoresFile* f = (StoresFile*)malloc(sizeof(StoresFile));
  if (!f) return;
  f->plan = plan;
  f->list = larder;
  fileSave("/stores", f, sizeof(*f));
  free(f);
}
static void storesLoad() {
  StoresFile* f = (StoresFile*)malloc(sizeof(StoresFile));
  if (!f) return;
  if (fileLoad("/stores", f, sizeof(*f))) { plan = f->plan; larder = f->list; }
  free(f);
}
uint32_t kit_skip;
void kitSave() { fileSave("/kit", &kit_skip, sizeof(kit_skip)); }
int storesImport() {
  if (!sdOpen()) return -1;
  File f = SD.open("/stores.csv");
  int n = f ? 0 : -1;
  char line[100];
  while (f && f.available()) {
    int k = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[k] = 0;
    stores::Item i;
    if (stores::parseLine(line, i) && larder.add(i)) n++;
  }
  if (f) f.close();
  sdClose();
  if (n > 0) storesSave();
  return n;
}
bool storesExport() {
  if (!sdOpen()) return false;
  File f = SD.open("/stores-saved.csv", FILE_WRITE);
  bool ok = f && f.print("name,kind,qty,each,best\n") > 0;
  static const char* const K[] = { "water", "food", "other" };
  for (int i = 0; ok && i < larder.count(); i++) {
    const stores::Item& x = larder.it[i];
    char best[10] = "", name[sizeof(x.name)];
    strcpy(name, x.name);
    for (char* p = name; *p; p++) if (*p == ',') *p = ' ';
    if (x.best) snprintf(best, sizeof(best), "%d-%02d", x.best / 12, x.best % 12 + 1);
    char each[12];
    stores::fmtEach(each, sizeof(each), x);
    ok = f.printf("%s,%s,%u,%s,%s\n", name, K[x.kind % 3], x.qty, each, best) > 0;
  }
  if (f) f.close();
  sdClose();
  return ok;
}

// ================================================================ library

#define LIB_DIR "/library/"
static char* lib_index;
static int lib_index_len;
uint16_t lib_result[LIB_RESULTS];
int lib_nresults, lib_count;
static uint8_t lib_cat_count[library::MAX_CATEGORIES];
static char lib_topics[900];   // the topics that were chosen, "" = all
char* lib_text;
library::Line* lib_lines;
int lib_nlines;

static char* readWhole(const char* path, int max, int& len) {   // a 0 is added at the end
  File f = SD.open(path);
  len = f ? f.size() : 0;
  char* b = len > 0 && len <= max ? (char*)malloc(len + 1) : NULL;
  if (b && f.read((uint8_t*)b, len) != (size_t)len) { free(b); b = NULL; }
  if (b) b[len] = 0;
  if (f) f.close();
  return b;
}

static bool rowAt(int off, library::Entry& e, char* buf, int size, const char*& kw) {
  int n = 0;
  while (off + n < lib_index_len && lib_index[off + n] != '\n' && n < size - 1) { buf[n] = lib_index[off + n]; n++; }
  buf[n] = 0;
  return library::parseRow(buf, e, kw);
}
template <typename F> static void eachRow(F fn) {
  static char buf[420];
  static library::Entry e;
  const char* kw;
  for (int o = 0; o < lib_index_len;) {
    if (rowAt(o, e, buf, sizeof(buf), kw) && manifest::topicIn(lib_topics, e.category)) fn(o, e, kw);
    while (o < lib_index_len && lib_index[o] != '\n') o++;
    o++;
  }
}

int lib_hidden, lib_away;
static bool libShown(const library::Entry& e) { return library::inRegion(e.region, (library::Region)(prefs.lib_region % library::REGIONS)); }
static void libCount() {
  lib_count = lib_away = 0;
  memset(lib_cat_count, 0, sizeof(lib_cat_count));
  eachRow([](int, const library::Entry& e, const char*) {
    if (!libShown(e)) { lib_away++; return; }
    lib_count++;
    for (int c = 0; c < library::NUM_CATEGORIES; c++) if (!strcmp(e.category, library::CATEGORIES[c])) lib_cat_count[c]++;
  });
  fileSave("/libcount", &lib_count, sizeof(lib_count));   // for the home screen, without touching the card
}
void libRegion() { if (lib_index) libCount(); }
bool libOpen() {
  if (lib_index) return true;
  if (!sdOpen()) return false;
  libraryRecover();   // if an update was cut short
  lib_index = readWhole(LIB_DIR "index.tsv", 32768, lib_index_len);
  if (!lib_index) { sdClose(); return false; }
  int tn;
  char* t = readWhole(LIB_DIR "topics.txt", sizeof(lib_topics) - 1, tn);
  strlcpy(lib_topics, t ? t : "", sizeof(lib_topics));
  free(t);
  libCount();
  return true;
}
void libUnread() {
  free(lib_text);
  free(lib_lines);
  lib_text = NULL;
  lib_lines = NULL;
  lib_nlines = 0;
}
void libClose() {
  libUnread();
  if (!lib_index) return;
  free(lib_index);
  lib_index = NULL;
  lib_nresults = 0;
  sdClose();
}
int libCategoryCount(int c) { return lib_cat_count[c]; }
void libCategory(int c) {
  lib_nresults = lib_hidden = 0;
  eachRow([c](int o, const library::Entry& e, const char*) {
    if (strcmp(e.category, library::CATEGORIES[c])) return;
    if (!libShown(e)) lib_hidden++;
    else if (lib_nresults < LIB_RESULTS) lib_result[lib_nresults++] = o;
  });
}
void libSearch(const char* query) {
  static uint8_t score[LIB_RESULTS];
  lib_nresults = lib_hidden = 0;
  eachRow([query](int o, const library::Entry& e, const char* kw) {
    int s = min(library::score(e, kw, query), 255);
    if (s && !libShown(e)) { lib_hidden++; return; }
    if (!s || (lib_nresults == LIB_RESULTS && s <= score[LIB_RESULTS - 1])) return;
    int i = lib_nresults < LIB_RESULTS ? lib_nresults++ : LIB_RESULTS - 1;
    for (; i > 0 && score[i - 1] < s; i--) { score[i] = score[i - 1]; lib_result[i] = lib_result[i - 1]; }
    score[i] = s;
    lib_result[i] = o;
  });
}
bool libEntry(int r, library::Entry& e) {
  static char buf[420];
  const char* kw;
  return lib_index && r >= 0 && r < lib_nresults && rowAt(lib_result[r], e, buf, sizeof(buf), kw);
}
bool libRead(int r) {
  library::Entry e;
  libUnread();
  if (!libEntry(r, e)) return false;
  char path[80];
  snprintf(path, sizeof(path), LIB_DIR "%s", e.path);
  int len;
  lib_text = readWhole(path, 16384, len);
  lib_lines = (library::Line*)malloc(library::MAX_LINES * sizeof(library::Line));
  if (!lib_text || !lib_lines) { libUnread(); return false; }
  lib_nlines = library::layout(lib_text, len, lib_lines, library::MAX_LINES, hall::readWrap);
  library::Line* fit = (library::Line*)realloc(lib_lines, max(lib_nlines, 1) * sizeof(library::Line));
  if (fit) lib_lines = fit;
  return lib_nlines > 0;
}

// ================================================================ map

MapInfo map_info;
// Every /maps/*.pmap on the card (field/pack.h). Only one file can be open at a time, and a trail may be recording, so a
// map is opened for each strip and closed again. Blocks of 32 rows are unpacked one by one.
struct MapFile { char file[40]; pack::Head h; };
struct MapWork { tinfl_decompressor inflate; uint8_t in[pack::BLOCK], out[pack::BLOCK]; };
#define MAX_MAPS 24
static MapFile* maps;
static int nmaps;
static MapWork* map_work;

bool mapOpen() {
  if (maps) return map_info.ok;
  memset(&map_info, 0, sizeof(map_info));
  if (!sdOpen()) return false;
  nmaps = 0;
  mapsRecover();
  if (File d = SD.open("/maps")) {
    while (nmaps < MAX_MAPS) {
      File f = d.openNextFile();
      if (!f) break;
      const char* n = strrchr(f.name(), '/');
      n = n ? n + 1 : f.name();
      int len = strlen(n);
      uint8_t b[pack::HEAD];
      if (f.isDirectory() || n[0] == '.' || len < 6 || len > 32 || strcasecmp(n + len - 5, ".pmap") || f.read(b, sizeof(b)) != sizeof(b)) continue;
      MapFile* more = (MapFile*)realloc(maps, (nmaps + 1) * sizeof(MapFile));
      if (!more) { map_info.low = true; break; }
      maps = more;
      MapFile& m = maps[nmaps];
      if (!pack::head(b, f.size(), m.h)) continue;
      snprintf(m.file, sizeof(m.file), "/maps/%s", n);
      if (!nmaps || m.h.minz < map_info.minz) map_info.minz = m.h.minz;
      if (!nmaps || m.h.maxz > map_info.maxz) map_info.maxz = m.h.maxz;
      if (!nmaps++) {
        map_info.w = m.h.w / 1e6;
        map_info.s = m.h.s / 1e6;
        map_info.e = m.h.e / 1e6;
        map_info.n = m.h.n / 1e6;
      }
    }
  }
  map_work = nmaps ? (MapWork*)malloc(sizeof(MapWork)) : NULL;
  map_info.ok = map_work;
  map_info.low |= nmaps && !map_work;
  if (!map_info.ok) { free(maps); maps = NULL; nmaps = 0; sdClose(); }
  return map_info.ok;
}
void mapClose() {
  if (!maps) return;
  free(maps);
  free(map_work);
  maps = NULL;
  map_work = NULL;
  nmaps = 0;
  map_info.ok = false;
  sdClose();
}
static bool readAt(File& f, uint32_t at, void* to, int n) { return f.seek(at) && f.read((uint8_t*)to, n) == (size_t)n; }
static bool readBlock(File& f, uint32_t at, int len) {   // into map_work->out
  if (len == pack::BLOCK) return readAt(f, at, map_work->out, len);
  if (!readAt(f, at, map_work->in, len)) return false;
  size_t in = len, out = pack::BLOCK;
  tinfl_init(&map_work->inflate);
  return tinfl_decompress(&map_work->inflate, map_work->in, &in, map_work->out, map_work->out, &out, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF) == TINFL_STATUS_DONE && out == pack::BLOCK;
}
void mapStrip(hall::Gfx& g, geo::Px corner, int zoom) {
  if (!maps) return;
  int32_t n = 1 << zoom, tx0 = corner.x >> 8, ty0 = (corner.y + g.y0) >> 8;
  uint16_t done = 0;   // tiles of this strip that are drawn: at most 2 x 2
  for (int m = 0; m < nmaps; m++) {
    const pack::Head& h = maps[m].h;
    File f;
    for (int32_t ty = ty0; ty <= (corner.y + g.y0 + g.h - 1) >> 8; ty++) {
      for (int32_t tx = tx0; tx <= (corner.x + hall::W - 1) >> 8; tx++) {
        int bit = 1 << ((ty - ty0) * 4 + tx - tx0);
        if (ty < 0 || ty >= n || (done & bit)) continue;
        int32_t t = pack::tile(h, zoom, (tx + n) % n, ty);
        if (t < 0) continue;
        if (!f) f = SD.open(maps[m].file);
        uint8_t e[4], lens[pack::TILE_HEAD], ink = 0;
        uint32_t at = 0;
        if (!f || !readAt(f, pack::entryAt(t), e, 4)) continue;
        pack::Kind kind = pack::entry(h, e[0] | e[1] << 8 | e[2] << 16 | (uint32_t)e[3] << 24, at, ink);
        if (kind == pack::NONE || (kind == pack::DATA && !readAt(f, at, lens, sizeof(lens)))) continue;
        int left = (int)(tx * 256 - corner.x), top = (int)(ty * 256 - corner.y);          // the tile on the screen
        int r0 = max(0, g.y0 - top), r1 = min(255, g.y0 + g.h - 1 - top);                  // its rows in this strip
        int c0 = max(0, -left), c1 = min(255, hall::W - 1 - left);
        if (r1 < r0 || c1 < c0) { done |= bit; continue; }
        if (kind == pack::SOLID) memset(map_work->out, ink * 17, 128);
        int have = -1, r = r0;
        for (; r <= r1; r++) {
          if (kind == pack::DATA && r / pack::BLOCK_ROWS != have) {
            uint32_t pos;
            uint16_t len;
            have = r / pack::BLOCK_ROWS;
            if (!pack::block(h, lens, at, have, pos, len) || !readBlock(f, pos, len)) break;
          }
          hall::mapRow(g, left + c0, top + r, map_work->out + (kind == pack::DATA ? r % pack::BLOCK_ROWS * 128 : 0), c0, c1 - c0 + 1);
        }
        if (r > r1) done |= bit;   // damaged: another map may have it
      }
    }
  }
}

// ================================================================ lock

// Keeps a finder out of the screens. It is not encryption: flash can be read over USB (README, "Privacy"). The one thing
// that is encrypted, with a key made from the PIN, is the saved Wi-Fi network.
struct LockFile { uint8_t len, wipe_len; uint8_t salt[8], pin[32], wipe[32]; uint8_t wrong; };   // as alpha 1 and 2 stored it, in /lock
struct LockDisk { uint32_t seq; LockFile l; uint32_t crc; };   // now in two copies: the newest good one counts
static const char* const LOCK_FILES[] = { "/pin1", "/pin2" };
static LockFile lk;
static uint32_t lock_seq, lock_until;
static bool lock_bad;       // there was a lock, but the newest copy can't be read
static bool lock_unsure;    // storage failed: flash may hold another lock than memory. Until that is settled no Wi-Fi is saved
static uint32_t fresh_count;
static uint8_t wifi_key[32];
static bool wifi_open;      // wifi_key holds the key made from the PIN
#define ZERO(x) mbedtls_platform_zeroize(&(x), sizeof(x))

// The chip's generator is only fully random with Bluetooth or Wi-Fi on, and both may be off here. Never repeating is what
// matters for these (a salt and a GCM nonce), so the time, a count and the last salt go in as well.
static void freshBytes(uint8_t* out, int n) {
  struct { uint8_t r[32], mac[6], salt[8]; uint32_t cycles, count, seq; int64_t us; } m;
  memset(&m, 0, sizeof(m));
  esp_fill_random(m.r, sizeof(m.r));
  esp_efuse_mac_get_default(m.mac);
  memcpy(m.salt, lk.salt, sizeof(m.salt));
  m.cycles = ESP.getCycleCount();
  m.count = ++fresh_count;
  m.seq = lock_seq;
  m.us = esp_timer_get_time();
  uint8_t h[32];
  mbedtls_sha256_ret((const uint8_t*)&m, sizeof(m), h, 0);
  memcpy(out, h, n);
  ZERO(m);
}

static void lockHash(uint8_t out[32], const LockFile& l, const char* pin, uint8_t use = 0) {   // use 1: the key for the saved Wi-Fi, which can't be worked out from what is stored
  uint8_t b[48];
  for (int i = 0; i < 8; i++) b[i] = l.salt[i] ^ (use ? 0xA5 : 0);
  memset(b + 8, 0, 40);
  strncpy((char*)b + 8, pin, 39);
  mbedtls_sha256_ret(b, sizeof(b), out, 0);   // the chip's own SHA: the radio is waiting
  for (int i = 0; i < 4000; i++) { memcpy(b + 8, out, 32); mbedtls_sha256_ret(b, sizeof(b), out, 0); }
  ZERO(b);
}
static bool lockSane(const LockFile& l) { return l.len <= 10 && l.wipe_len <= 10; }
static bool lockRead(const char* path, LockDisk& d) {
  return fileLoad(path, &d, sizeof(d)) && d.crc == esp_rom_crc32_le(0, (const uint8_t*)&d, offsetof(LockDisk, crc)) && lockSane(d.l);
}
static bool storageWorks() {   // "no such file" and "can't read" look the same: only a write that can be read back tells them apart
  uint32_t a = ESP.getCycleCount(), b = ~a;
  bool ok = fileSave("/probe", &a, sizeof(a)) && fileLoad("/probe", &b, sizeof(b)) && a == b;
  SPIFFS.remove("/probe");
  return ok;
}
static bool there(const char* path) {   // or its half-finished save
  char t[24];
  snprintf(t, sizeof(t), "%s.tmp", path);
  return SPIFFS.exists(path) || SPIFFS.exists(t);
}
static bool gone(const char* path) {
  char t[24];
  snprintf(t, sizeof(t), "%s.tmp", path);
  SPIFFS.remove(t);   // first: a restart now must not bring it back. Not only if it exists: that check can fail too
  SPIFFS.remove(path);
  return storageWorks() && !there(path);
}
// Stores it and reads it back. True as soon as one copy is certain: that one is the newest, so it counts from now on.
static bool lockStore(const LockFile& l) {
  LockDisk d, back;
  memset(&d, 0, sizeof(d));
  d.seq = lock_seq + 1;
  d.l = l;
  d.crc = esp_rom_crc32_le(0, (const uint8_t*)&d, offsetof(LockDisk, crc));
  bool ok = false;
  for (auto f : LOCK_FILES) if (fileSave(f, &d, sizeof(d)) && lockRead(f, back) && back.seq == d.seq) ok = true;
  lock_seq = d.seq;   // used up either way
  lock_unsure = !ok;
  if (ok) gone("/lock");
  return ok;
}
static void lockLoad() {
  memset(&lk, 0, sizeof(lk));
  lock_bad = lock_unsure = false;
  int good = 0;
  bool same = true;
  for (auto f : LOCK_FILES) {
    LockDisk d;
    for (int i = 0; i < 3; i++) {
      if (!lockRead(f, d)) continue;
      if (good && d.seq != lock_seq) same = false;
      if (!good || d.seq > lock_seq) { lk = d.l; lock_seq = d.seq; }
      good++;
      break;
    }
  }
  if (good) {
    // Both copies are written every time. If one is missing or damaged it may have been the newer: an older "no PIN" is
    // then not to be trusted, an older PIN is better than none.
    if (good == 1 && !lk.len) lock_bad = true;
    else if (good == 1 || !same) lockStore(lk);
    return;
  }
  LockFile old;
  if (fileLoad("/lock", &old, sizeof(old)) && lockSane(old)) { lk = old; return; }
  // No copy readable. This may be somebody's only map and radio, so it doesn't shut them out for good; it says so
  // on the screen, and saves no Wi-Fi until the lock is set again.
  bool works = storageWorks(), any = there("/lock");
  for (auto f : LOCK_FILES) any |= there(f);
  lock_bad = any;
  lock_unsure = !works;
}
bool lockDamaged() { return lock_bad || lock_unsure; }
bool lockSet() { return lk.len > 0; }
int lockLen() { return lk.len; }
void lockClosed() { ZERO(wifi_key); wifi_open = false; }
static void lockOpened(const char* pin) { lockHash(wifi_key, lk, pin, 1); wifi_open = true; }

struct WifiFile { uint8_t magic, sealed, iv[12], tag[16]; SavedWifi w; };
#define WIFI_FILE  "/wifi"
#define WIFI_MAGIC 0x57
bool wifiSaved() { return there(WIFI_FILE); }
bool wifiForget() { return gone(WIFI_FILE); }
bool wifiLoad(SavedWifi& out) {
  WifiFile f;
  memset(&out, 0, sizeof(out));
  // an open one under a PIN, or the other way round, is a leftover: not used
  bool ok = !lockDamaged() && fileLoad(WIFI_FILE, &f, sizeof(f)) && f.magic == WIFI_MAGIC && f.sealed == (lockSet() ? 1 : 0) && (!f.sealed || wifi_open);
  if (ok && f.sealed) {
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    ok = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, wifi_key, 256) == 0 &&
         mbedtls_gcm_auth_decrypt(&g, sizeof(f.w), f.iv, sizeof(f.iv), NULL, 0, f.tag, sizeof(f.tag), (const uint8_t*)&f.w, (uint8_t*)&out) == 0;
    mbedtls_gcm_free(&g);
  } else if (ok) out = f.w;
  ZERO(f);
  if (ok) out.ssid[sizeof(out.ssid) - 1] = out.pass[sizeof(out.pass) - 1] = 0;
  if (!ok || !out.ssid[0]) { ZERO(out); return false; }
  return true;
}
bool wifiSave(const SavedWifi& w) {
  if (lockDamaged() || (lockSet() && !wifi_open) || !wifiForget()) return false;
  if (!lockStore(lk)) return false;   // proves the lock on flash is this one, and its new number goes into the nonce
  WifiFile f;
  memset(&f, 0, sizeof(f));
  f.magic = WIFI_MAGIC;
  f.sealed = lockSet();
  bool ok = true;
  if (f.sealed) {
    freshBytes(f.iv, sizeof(f.iv));
    mbedtls_gcm_context g;
    mbedtls_gcm_init(&g);
    ok = mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, wifi_key, 256) == 0 &&
         mbedtls_gcm_crypt_and_tag(&g, MBEDTLS_GCM_ENCRYPT, sizeof(f.w), f.iv, sizeof(f.iv), NULL, 0, (const uint8_t*)&w, (uint8_t*)&f.w, sizeof(f.tag), f.tag) == 0;
    mbedtls_gcm_free(&g);
  } else f.w = w;
  ok = ok && fileSave(WIFI_FILE, &f, sizeof(f));
  ZERO(f);
  SavedWifi back;
  ok = ok && wifiLoad(back) && !memcmp(&back, &w, sizeof(w));
  ZERO(back);
  if (!ok) wifiForget();
  return ok;
}

// A saved network belongs to the PIN it was saved under, so it goes first. Nothing changes in memory until the new lock is
// certain to be there after a restart. If storage dies half way, that can be the old PIN or the new one: say so, not "unchanged".
bool lockSave(const char* pin, const char* wipe) {
  if (!wifiForget()) return false;
  LockFile n;
  memset(&n, 0, sizeof(n));
  if (pin && pin[0]) {
    freshBytes(n.salt, sizeof(n.salt));
    n.len = strlen(pin);
    lockHash(n.pin, n, pin);
    if (wipe && wipe[0]) { n.wipe_len = strlen(wipe); lockHash(n.wipe, n, wipe); }
  }
  if (!lockStore(n)) return false;
  lk = n;
  lock_bad = false;
  lock_until = 0;
  lockClosed();
  if (lk.len) lockOpened(pin);
  return true;
}
uint32_t lockWaitSecs() { int32_t d = lock_until - millis(); return lock_until && d > 0 ? d / 1000 + 1 : 0; }
static void lockDelay() { if (lk.wrong >= 5) lock_until = (millis() + min(lk.wrong - 4, 20) * 30000UL) | 1; }
LockTry lockTry(const char* pin) {
  uint8_t h[32];
  lockHash(h, lk, pin);
  if (lk.wipe_len && memcmp(h, lk.wipe, 32) == 0) return LOCK_WIPE;
  if (memcmp(h, lk.pin, 32) == 0) {
    if (lk.wrong) { lk.wrong = 0; lockStore(lk); }
    lock_until = 0;
    lockOpened(pin);
    return LOCK_OPEN;
  }
  if (lk.wrong < 250) lk.wrong++;
  lockStore(lk);   // so a restart doesn't reset the count
  lockDelay();
  return LOCK_WRONG;
}

// ================================================================ low power

// Interrupt edges are lost in light sleep, so the handlers for the radio (DIO1) and the keyboard are noted when they
// are attached (linker --wrap) and called by hand if their line is active after waking.
#define KB_INT 11
static void (*dio1_cb)(void);
static void (*kb_cb)(void*);
static void* kb_arg;
extern "C" {
void __real_attachInterrupt(uint8_t pin, void (*cb)(void), int mode);
void __wrap_attachInterrupt(uint8_t pin, void (*cb)(void), int mode) { if (pin == P_LORA_DIO_1) dio1_cb = cb; __real_attachInterrupt(pin, cb, mode); }
void __real_attachInterruptArg(uint8_t pin, void (*cb)(void*), void* arg, int mode);
void __wrap_attachInterruptArg(uint8_t pin, void (*cb)(void*), void* arg, int mode) { if (pin == KB_INT) { kb_cb = cb; kb_arg = arg; } __real_attachInterruptArg(pin, cb, arg, mode); }
}

static uint32_t busy_at;
void napHold() { busy_at = millis(); }

bool napIfIdle() {
  static uint32_t rx, tx;
  uint32_t r = radio_driver.getPacketsRecv(), t = radio_driver.getPacketsSent(), ms = millis();
  if (r != rx || t != tx) { rx = r; tx = t; busy_at = ms; }        // relays, acknowledgements and retries follow traffic
  if (!prefs.saver || !prefs.ble_off || !radio_ok || !dio1_cb || !kb_cb) return false;
  if (ms - busy_at < 5000 || ms < 60000 || gps_state == GPS_SEARCH || recording || wd.on || client.testRunning() >= 0 || M5Cardputer.Speaker.isPlaying()) return false;
  if (!radio_driver.isInRecvMode() || digitalRead(P_LORA_DIO_1) || !digitalRead(KB_INT) || !digitalRead(0)) return false;
  const struct { gpio_num_t pin; gpio_int_type_t level, edge; } W[] = { { (gpio_num_t)P_LORA_DIO_1, GPIO_INTR_HIGH_LEVEL, GPIO_INTR_POSEDGE },
                                                                      { (gpio_num_t)KB_INT, GPIO_INTR_LOW_LEVEL, GPIO_INTR_ANYEDGE }, { GPIO_NUM_0, GPIO_INTR_LOW_LEVEL, GPIO_INTR_DISABLE } };
  for (auto& w : W) { gpio_intr_disable(w.pin); gpio_wakeup_enable(w.pin, w.level); }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(1000000);
  esp_light_sleep_start();
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (auto& w : W) {
    gpio_wakeup_disable(w.pin);
    gpio_set_intr_type(w.pin, w.edge);
    if (w.edge != GPIO_INTR_DISABLE) gpio_intr_enable(w.pin);
  }
  if (digitalRead(P_LORA_DIO_1)) dio1_cb();
  if (!digitalRead(KB_INT)) kb_cb(kb_arg);
  return true;
}

// ================================================================ all of it

void fieldBegin() {
  track.clear();
  fileLoad("/roster", &roster, sizeof(roster));
  roster.loaded();
  fileLoad("/places", &places, sizeof(places));
  for (auto& p : places.p) p.name[sizeof(p.name) - 1] = 0;
  own_ever = fileLoad("/own", &own_checkin, sizeof(own_checkin));
  own_checkin.loaded();
  fileLoad("/libcount", &lib_count, sizeof(lib_count));
  lockLoad();
  lockDelay();
  storesLoad();
  if (!fileLoad("/kit", &kit_skip, sizeof(kit_skip))) kit_skip = 0;
  for (auto& i : larder.it) i.name[sizeof(i.name) - 1] = 0;
  if (!fileLoad("/help", &help, sizeof(help))) memset(&help, 0, sizeof(help));
  help.note[sizeof(help.note) - 1] = 0;
  if (help.active) { help_at = millis() + 15000; helpWantFix(); }   // a call for help survives a restart
}
void fieldLoop() {
  if (prefs.onboarded) checkinLoop();
  trailLoop();
  if (roster_dirty && (int32_t)(millis() - roster_save_at) >= 0) {
    roster_dirty = false;
    fileSave("/roster", &roster, sizeof(roster));
  }
}
void fieldFlush() {
  if (roster_dirty) fileSave("/roster", &roster, sizeof(roster));
  roster_dirty = false;
  trackStop();
  if (npending) trackFlush();   // it may have failed earlier
}
bool trackUnsaved() { return npending > 0 || track_lost; }
static void emptyDir(const char* dir) {
  for (int i = 0; i < 1000; i++) {   // reopened each time: deleting while listing skips files
    File d = SD.open(dir);
    File f = d ? d.openNextFile() : File();
    if (!f) break;
    char path[96];
    const char* n = strrchr(f.name(), '/');
    snprintf(path, sizeof(path), "%s/%s", dir, n ? n + 1 : f.name());
    f.close();
    d.close();
    if (!SD.remove(path)) break;
  }
}
void fieldWipe() {
  nvs_handle_t h;   // phone pairings. The rest of this storage may belong to a launcher
  if (nvs_open("bt_config.conf", NVS_READWRITE, &h) == ESP_OK) { nvs_erase_all(h); nvs_commit(h); nvs_close(h); }
  if (!sdOpen()) return;
  emptyDir("/tracks");
  emptyDir("/meshcore");
  SD.remove("/stores.csv");
  SD.remove("/stores-saved.csv");
  sdClose();
}
