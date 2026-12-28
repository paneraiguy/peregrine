#include <bootloader_random.h>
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

// Two notes, over and over. The speaker takes one while it plays another and makes a third wait, and the radio with it:
// so the next is only handed over when there is room.
static uint16_t tune_hz[2], tune_ms;
static uint8_t tune_left, tune_at;
static void tuneLoop() {
  while (tune_left && M5Cardputer.Speaker.isPlaying(0) < 2) {
    M5Cardputer.Speaker.tone(tune_hz[tune_at++ & 1], tune_ms, 0, false);
    tune_left--;
  }
}
static void tunePlay(uint16_t a, uint16_t b, uint16_t ms, int notes) {
  M5Cardputer.Speaker.stop(0);
  tune_hz[0] = a; tune_hz[1] = b;
  tune_ms = ms;
  tune_at = 0;
  tune_left = notes;
  tuneLoop();
}
static void tuneStop() { tune_left = 0; M5Cardputer.Speaker.stop(); }

checkin::Roster roster;
checkin::Stamp own_checkin;
bool own_ever;
static uint32_t own_sent_ts;             // sender_ts of our last check-in message, to find its echo count
struct HelpState { uint8_t active, sent; char note[32]; uint8_t conv[CONV_ID_LEN]; };   // sent: at their time, not the extra ones
static HelpState help;
static uint32_t help_at;                 // millis() of the next repeat
static uint32_t help_retry;              // ... of the next try, after one that failed
static bool help_owed;                   // the repeat itself is still to go out, not only an extra message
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
static void groupForget() {   // who was heard belongs to the group they were heard in
  memset(&roster, 0, sizeof(roster));
  if (!fileSave("/roster2", &roster, sizeof(roster))) SPIFFS.remove("/roster2");
  own_ever = false;
  own_sent_ts = 0;
  SPIFFS.remove("/own");
  roster_dirty = false;
}
void groupSet(int channel) {
  ChannelDetails ch;
  if (!the_mesh.getChannel(channel, ch) || !ch.name[0]) return;
  uint8_t conv[CONV_ID_LEN];
  convOfChannel(conv, ch.channel);
  if (memcmp(conv, prefs.group, CONV_ID_LEN)) groupForget();
  memcpy(prefs.group, conv, CONV_ID_LEN);
  prefsSave();
}

static void rosterTouch() { roster_dirty = true; roster_save_at = millis() + 5000; }
void rosterRemove(int i) { if (i >= 0 && i < roster.count()) { roster.remove(i); rosterTouch(); } }

static void timersSave();
void fieldClockSet(uint32_t was, uint32_t now) {
  for (auto& t : timers) if (t.on && t.fresh) { t.end += now - was; t.guess = false; }   // set by the wrong clock: still as long as it was
  timersSave();
  roster.clock(was, now);
  own_checkin.clock(was, now);
  if (own_ever) fileSave("/own", &own_checkin, sizeof(own_checkin));
  rosterTouch();
}
void fieldChannelLeft(const uint8_t conv[]) {
  if (memcmp(conv, prefs.group, CONV_ID_LEN) != 0) return;
  groupForget();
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
      r.pos_age = gpsAgeSecs() <= 60 ? 0 : (gpsAgeSecs() + 59) / 60;   // an old one is better than none, if it says so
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
static HelpState help_kept;   // as it is on flash
static void helpSave() {      // not at every failed try: flash wears
  if (memcmp(&help_kept, &help, sizeof(help)) && fileSave("/help", &help, sizeof(help))) help_kept = help;
}
static geo::Pos help_pos;                // the position that went out last
static bool help_pos_good;
// extra: a note or a better position in between. It doesn't count, and the next repeat still goes out when it was due.
static bool helpSend(bool extra = false) {
  if (!extra) help_owed = true;
  help_failed = memcmp(help.conv, prefs.group, CONV_ID_LEN) || !checkinSend(checkin::HELP, help.note);
  if (help_failed) help_retry = millis() + 20000;   // nothing went out: try again soon
  else {
    help_pos = geo::pos(gps_pos.lat, gps_pos.lon);
    help_pos_good = gpsAgeSecs() <= 60;
    if (help_owed) {   // whichever message it was, they have heard: this one counts
      help_owed = false;
      if (help.sent < 255) help.sent++;
      help_at = millis() + helpGap();
    }
  }
  helpSave();
  return !help_failed;
}
bool helpFailed() { return help_failed || groupIndex() < 0 || !radio_ok; }
static void helpWantFix() {
  if (!groupPrivate()) return;   // no position goes to a public one
  help_wait_fix = true;
  help_fix_before = gps_pos_ms;
  gpsRequest();
}
static bool helpMoved() {   // worth another message: they had no good position, or it is somewhere else now
  return groupPrivate() && (!help_pos_good || geo::distM(help_pos, geo::pos(gps_pos.lat, gps_pos.lon)) > 50);
}
bool helpStart() {
  memset(&help, 0, sizeof(help));
  help.active = 1;
  help_pos_good = help_wait_fix = false;
  memcpy(help.conv, prefs.group, CONV_ID_LEN);
  helpWantFix();
  return helpSend();
}
bool helpNote(const char* note) { StrHelper::strncpy(help.note, note, sizeof(help.note)); return helpSend(true); }
bool helpCancel() {
  help.active = 0;
  helpSave();
  return !memcmp(help.conv, prefs.group, CONV_ID_LEN) && checkinSend(checkin::OK, "help no longer needed");
}
bool helpUnsaved() { return memcmp(&help_kept, &help, sizeof(help)) != 0; }
bool helpActive() { return help.active; }
uint32_t helpNextSecs() { int32_t d = (help_failed ? help_retry : help_at) - millis(); return d > 0 ? d / 1000 : 0; }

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
      {
        bool kept = places.add(r.note[0] ? r.note : "Meeting place", r.pos, client.now(), trail::RALLY) && placesSave();
        snprintf(s, sizeof(s), kept ? "Meet at %.15s: saved in Trail" : "Meet %.12s: NOT SAVED, full?", r.note[0] ? r.note : "one place");
      }
      toastApp(hall::TRAIL, "", s);
      break;
    default:
      if (!roster.note(sender, r, client.now(), client.clockSynced())) break;
      rosterTouch();
      if (r.kind == checkin::HELP) {
        snprintf(s, sizeof(s), r.note[0] ? "%.16s NEEDS HELP: %.30s" : "%.24s NEEDS HELP", sender, r.note);
        toastApp(hall::CHECKIN, "", s);
        tunePlay(2600, 1800, 180, 6);
      }
  }
}

static void checkinLoop() {
  uint32_t ms = millis();
  static uint32_t save_at;
  if (helpUnsaved() && ms - save_at > 20000) { save_at = ms; helpSave(); }   // or a restart would bring back a call that was cancelled
  if (help.active) {
    if (help_wait_fix && gps_pos.at && gps_pos_ms != help_fix_before) { help_wait_fix = false; if (helpMoved()) helpSend(true); }
    else if (help_failed ? (int32_t)(ms - help_retry) >= 0 : (int32_t)(ms - help_at) >= 0) { bool extra = help_failed && !help_owed && (int32_t)(ms - help_at) < 0;   // due as well by now: one message does for both
      if (helpSend(extra)) helpWantFix(); }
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
    nag_at = ms ? ms : 1;
    toastApp(hall::CHECKIN, "", "Time to check in");   // never sent by itself: an automatic "I'm OK" would be a lie
    beepPlay(3);
  }
}

// ================================================================ trail

trail::Track track;
trail::Places places;
trail::Heading heading;
uint32_t heading_ms;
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
bool placesSave() { return fileSave("/places", &places, sizeof(places)); }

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
  if (!sdOpen()) { strcpy(track_note, "No SD card (in memory)"); track_flush_at = millis() + 900000; return; }   // looking for a missing card is slow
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
  strcpy(track_note, !ok ? "SD card not writable" : track_lost ? "Points are missing" : "Saved to the SD card");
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
      if (heading.update(p, gps_pos.acc_m)) heading_ms = millis();
      if (recording && track.add(p)) {
        if (npending < 24) { pending[npending] = p; pending_t[npending++] = gps_pos.at; }
        else track_lost = true;
      }
    }
  }
  if (recording && ((npending == 24 && strcmp(track_note, "No SD card (in memory)")) || (npending && (int32_t)(millis() - track_flush_at) >= 0))) {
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
stores::Need* own_list;
void ownListFree() { free(own_list); own_list = NULL; }
char own_note[40];
int ownListLoad() {
  ownListFree();
  own_note[0] = 0;
  if (!sdOpen()) { strcpy(own_note, "No SD card: showing the UK list"); return 0; }
  int n = 0, bad = 0;
  if (SD.exists("/mylist.csv")) {
    File f = SD.open("/mylist.csv");
    own_list = (stores::Need*)malloc(stores::OWN_NEEDS * sizeof(stores::Need));
    if (!f || !own_list) strcpy(own_note, f ? "Not enough memory for your list" : "Can't read mylist.csv");
    else if (f.size() > 20000) strcpy(own_note, "mylist.csv is too long (20 KB)");
    else {
      char line[200];
      int k = 0;
      bool longer = false;
      uint32_t left = f.size();
      while (left) {
        int c = f.read();
        if (c < 0) { strcpy(own_note, "Can't read all of mylist.csv"); break; }
        left--;
        if (c != '\n') {
          if (c && k < (int)sizeof(line) - 1) line[k++] = c; else longer = true;   // a 0 has no business in text
          if (left) continue;
        }
        line[k] = 0;
        stores::Need x;
        stores::Line got = longer ? stores::BROKEN : stores::parseNeed(line, x);
        if (got == stores::GOOD && n < stores::OWN_NEEDS && stores::needFits(own_list, n, x)) own_list[n++] = x;
        else if (got != stores::NOTHING) bad++;
        k = 0;
        longer = false;
      }
      if (bad && !own_note[0]) snprintf(own_note, sizeof(own_note), "mylist.csv: %d line%s left out", bad, bad == 1 ? "" : "s");
      else if (!n && !own_note[0]) strcpy(own_note, "mylist.csv is empty");
    }
    if (f) f.close();
  }
  sdClose();
  if (!n) ownListFree();
  return n;
}
void kitSave() { fileSave("/kit", &kit_skip, sizeof(kit_skip)); }
int storesImport() {
  if (!sdOpen()) return -1;
  File f = SD.open("/stores.csv");
  int n = f ? 0 : -1;
  char line[100];
  if (f && f.size() > 20000) { f.close(); sdClose(); return -2; }   // 60 things fit: this is something else
  bool whole = true;
  while (f && f.available() && larder.count() < stores::ITEMS) {
    int k = f.readBytesUntil('\n', line, sizeof(line) - 1);
    line[k] = 0;
    bool start = whole;
    whole = k < (int)sizeof(line) - 1;
    if (line[0] == '\'') memmove(line, line + 1, strlen(line));   // storesExport put it there
    if (!start || !whole) continue;   // part of a line that is too long
    stores::Item i;
    if (stores::parseLine(line, i) && larder.add(i)) n++;
  }
  if (f) f.close();
  sdClose();
  if (n > 0) storesSave();
  return n;
}
bool storesExport() {
  static const char HEAD[] = "name,kind,qty,each,best\n";
  if (!sdOpen()) return false;
  File f = SD.open("/stores-saved.tmp", FILE_WRITE);
  bool ok = f && f.print(HEAD) == sizeof(HEAD) - 1;
  uint32_t want = sizeof(HEAD) - 1;
  static const char* const K[] = { "water", "food", "other" };
  for (int i = 0; ok && i < larder.count(); i++) {
    const stores::Item& x = larder.it[i];
    char best[10] = "", name[sizeof(x.name)];
    strcpy(name, x.name);
    for (char* p = name; *p; p++) if (*p == ',') *p = ' '; else if (*p == '"') *p = '\'';
    if (x.best) snprintf(best, sizeof(best), "%d-%02d", x.best / 12, x.best % 12 + 1);
    char each[12];
    stores::fmtEach(each, sizeof(each), x);
    int n = f.printf("%s%s,%s,%u,%s,%s\n", strchr("=+-@", name[0]) ? "'" : "", name, K[x.kind % 3], x.qty, each, best);
    ok = n > 0;
    want += n;
  }
  if (f) f.close();
  if (ok) { File c = SD.open("/stores-saved.tmp"); ok = c && c.size() == want; if (c) c.close(); }   // close() doesn't report a full card
  if (ok) { SD.remove("/stores-saved.csv"); ok = SD.rename("/stores-saved.tmp", "/stores-saved.csv"); } else SD.remove("/stores-saved.tmp");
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

// ================================================================ timers

tools::Timer timers[tools::TIMERS];
static int ringing = -1;             // the latest of those that are due: one sound for all
static bool due[tools::TIMERS];
static uint32_t ring_since, ring_beep;

static void timersSave() { fileSave("/timers", timers, sizeof(timers)); }
static void timersLoad() {
  if (!fileLoad("/timers", timers, sizeof(timers))) memset(timers, 0, sizeof(timers));
  for (auto& t : timers) {
    t.name[sizeof(t.name) - 1] = 0;
    if (t.on && t.guess) memset(&t, 0, sizeof(t));   // the clock was never set: nobody knows how long is left
    t.fresh = false;
    if (t.length_s > 7 * 86400) memset(&t, 0, sizeof(t));
  }
}
bool timerSet(const char* name, uint32_t seconds) {
  tools::Timer* old = NULL;   // one that has ended gives way, the oldest first
  for (auto& t : timers) if (t.on && t.rung && (!old || (int32_t)(t.end - old->end) < 0)) old = &t;
  bool room = false;
  for (auto& t : timers) room |= !t.on;
  if (!room && old) old->on = false;
  for (auto& t : timers) {
    if (t.on) continue;
    memset(&t, 0, sizeof(t));
    StrHelper::strncpy(t.name, name[0] ? name : "Timer", sizeof(t.name));
    t.length_s = seconds;
    t.end = client.now() + seconds;
    t.on = t.fresh = true;
    t.guess = !client.clockSynced();
    timersSave();
    return true;
  }
  return false;
}
void timerStop(int i) {
  if (i < 0 || i >= tools::TIMERS) return;
  due[i] = false;
  if (ringing == i) {
    ringing = -1;
    for (int k = 0; k < tools::TIMERS; k++) if (due[k]) ringing = k;
    if (ringing < 0) tuneStop();
  }
  memset(&timers[i], 0, sizeof(timers[i]));
  timersSave();
}
int timerNext() {
  int best = -1;
  for (int i = 0; i < tools::TIMERS; i++) if (timers[i].on && !timers[i].rung && (best < 0 || (int32_t)(timers[i].end - timers[best].end) < 0)) best = i;
  return best;
}
int timerRinging() { return ringing; }
static int missed = -1, nmissed;   // stopped before anybody could read which
void timerQuiet(bool seen) {   // they stay in the list, as ended
  for (int i = 0; i < tools::TIMERS; i++) if (due[i]) {
    due[i] = false;
    timers[i].rung = true;
    if (!seen) { missed = i; nmissed++; }
  }
  ringing = -1;
  tuneStop();
  timersSave();
}
void timerMissed() {
  if (!nmissed) return;
  char s[48];
  if (nmissed > 1) snprintf(s, sizeof(s), "%d timers ended: see Timers", nmissed); else snprintf(s, sizeof(s), "%s: time was up", timers[missed].name);
  nmissed = 0;
  toastApp(hall::TOOLS, "", s);
}
static void timerLoop() {
  uint32_t ms = millis();
  for (int i = 0; i < tools::TIMERS; i++) {
    if (!timers[i].on || timers[i].rung || due[i] || tools::left(timers[i], client.now()) > 0) continue;
    due[i] = true;
    ringing = i;
    ring_since = ms;
    ring_beep = ms - 5000;
    char s[48];
    int32_t late = -tools::left(timers[i], client.now());
    if (late > 90) { char l[16]; tools::fmtSpan(l, sizeof(l), late); snprintf(s, sizeof(s), "%s: ended %s ago", timers[i].name, l); }
    else snprintf(s, sizeof(s), "%s: time is up", timers[i].name);
    int n = 0;
    for (bool d : due) n += d;
    if (n > 1) snprintf(s, sizeof(s), "%d timers are up: see Timers", n);
    toastApp(hall::TOOLS, "", s);
  }
  if (ringing < 0) return;
  if (ms - ring_since > 120000) { timerQuiet(false); return; }   // nobody there: it stops by itself after two minutes
  uiScreenOn();
  if (ms - ring_beep < 1500) return;
  ring_beep = ms;
  tunePlay(3000, 2400, 160, 3);
}

// ================================================================ motion sensor and movement alarm

static bool motion_on;
static uint8_t motion_addr;
bool motionOn() {   // the library can start the sensor, but not put it to sleep: that is done here
  if (motion_on) return true;
  if (!motion_addr) {   // left off at start-up: this takes a third of a second. No bus given: it is the keyboard's too, and must not be restarted
    if (!M5.Imu.begin(nullptr, M5.getBoard())) return false;
    for (uint8_t a : { 0x68, 0x69 }) if (M5.In_I2C.readRegister8(a, 0x00, 400000) == 0x24) motion_addr = a;   // BMI270
  } else {
    M5.In_I2C.writeRegister8(motion_addr, 0x7C, 0x00, 400000);   // PWR_CONF: awake
    delay(1);
  }
  if (motion_addr) M5.In_I2C.writeRegister8(motion_addr, 0x7D, 0x04, 400000);   // PWR_CTRL: only the accelerometer
  motion_on = M5.Imu.isEnabled();
  return motion_on;
}
void motionOff() {
  if (!motion_on || guard != G_OFF) return;
  if (motion_addr) {
    M5.In_I2C.writeRegister8(motion_addr, 0x7D, 0x00, 400000);
    M5.In_I2C.writeRegister8(motion_addr, 0x7C, 0x01, 400000);   // suspended: a few microamps
  }
  motion_on = false;
}
bool motionRead(float g[3]) {
  if (!motion_on) return false;
  M5.Imu.update();
  return M5.Imu.getAccel(&g[0], &g[1], &g[2]) && (g[0] || g[1] || g[2]);
}

Guard guard = G_OFF;
bool guard_tell;
static float guard_rest[3];
static uint32_t guard_at, guard_look, guard_told;
static int guard_hits;
void guardArm() {
  if (!motionOn()) return;
  guard = G_COUNTDOWN;
  guard_at = millis();
  guard_told = 0;
}
void guardOff() {
  guard = G_OFF;
  tuneStop();
  motionOff();
}
int guardSecs() { return guard == G_COUNTDOWN ? max(0, 10 - (int)((millis() - guard_at) / 1000)) : 0; }
static void guardLoop() {
  if (guard == G_OFF) return;
  uint32_t ms = millis();
  if (ms - guard_look < 100) return;
  guard_look = ms;
  float g[3];
  bool ok = motionRead(g);
  if (guard == G_COUNTDOWN) {
    if (ms - guard_at < 10000 || !ok) return;
    memcpy(guard_rest, g, sizeof(g));
    guard_hits = 0;
    guard = G_WATCHING;
    M5Cardputer.Speaker.tone(2000, 60);
    return;
  }
  if (guard == G_WATCHING) {
    guard_hits = ok && tools::moved(g, guard_rest) ? guard_hits + 1 : 0;
    if (guard_hits < 2) return;   // one odd reading is not a burglar
    guard = G_ALARM;
    guard_at = ms;
    toastApp(hall::TOOLS, "", "Movement!");
    if (guard_tell && groupPrivate() && (!guard_told || ms - guard_told > 300000)) { if (groupSay("ALARM: my device was moved")) guard_told = ms ? ms : 1; }
    return;
  }
  if (ms - guard_at > 30000) {   // sounds for half a minute, then watches again from wherever it lies now
    if (ok) memcpy(guard_rest, g, sizeof(g));
    guard_hits = 0;
    guard = G_WATCHING;
    tuneStop();
    return;
  }
  if (!tune_left && !M5Cardputer.Speaker.isPlaying()) tunePlay(3200, 1800, 200, 4);
}

// ================================================================ logbook, and words to the group

bool logAdd(const char* text) {
  if (!text[0] || !sdOpen()) return false;
  char when[24] = "no clock", where[24] = "", line[400];
  if (client.clockSynced()) isoTime(when, sizeof(when), client.now() + prefs.tz_hours * 3600, "%Y-%m-%d %H:%M");
  geo::Pos p;
  if (herePos(p) && gpsAgeSecs() < 1800 && !tools::osGrid(p, where, sizeof(where))) snprintf(where, sizeof(where), "%.5f %.5f", geo::lat(p), geo::lon(p));
  // the note as one quoted cell, and never one that a spreadsheet takes for a formula
  int n = snprintf(line, sizeof(line), "%s,%s,\"%s", when, where, strchr("=+-@", text[0]) ? "'" : "");
  for (const char* c = text; *c && n < (int)sizeof(line) - 5; c++) {
    if (*c == '"') line[n++] = '"';
    line[n++] = *c == '\n' || *c == '\r' ? ' ' : *c;
  }
  line[n++] = '"';
  line[n++] = '\n';
  bool fresh = !SD.exists("/logbook.csv");
  File f = SD.open("/logbook.csv", FILE_APPEND);
  uint32_t before = f ? f.size() : 0;
  bool ok = f && (!fresh || f.print("time,place,note\n") > 0) && f.write((const uint8_t*)line, n) == (size_t)n;
  if (f) f.close();
  if (ok) { File c = SD.open("/logbook.csv"); ok = c && c.size() >= before + (fresh ? 16 : 0) + n; if (c) c.close(); }   // close() doesn't report a full card
  sdClose();
  return ok;
}
int logRead(char* buf, int size, const char* line[LOG_SHOWN]) {
  int n = 0;
  if (!sdOpen()) return -1;
  File f = SD.exists("/logbook.csv") ? SD.open("/logbook.csv") : File();
  if (f) {
    uint32_t len = f.size(), from = len > (uint32_t)size - 1 ? len - (size - 1) : 0;
    int got = f.seek(from) ? f.read((uint8_t*)buf, min<uint32_t>(len - from, size - 1)) : 0;
    if (got < 0) got = 0;
    buf[got] = 0;
    for (int i = 0; i < got; i++) if (!buf[i] || buf[i] == '\r') buf[i] = ' ';   // edited on a computer, or damaged
    char* s = buf;
    if (from) { s = strchr(buf, '\n'); s = s ? s + 1 : buf + got; }   // the first one is cut in half
    for (int e = got; e > 0 && n < LOG_SHOWN;) {
      while (e > s - buf && buf[e - 1] == '\n') buf[--e] = 0;
      int b = e;
      while (b > s - buf && buf[b - 1] != '\n') b--;
      if (b >= e) break;
      if (strncmp(buf + b, "time,place,", 11)) {
        tools::unquote(buf + b);
        line[n++] = buf + b;
      }
      e = b;
    }
    f.close();
  }
  sdClose();
  return n;
}
bool groupSay(const char* text) {
  int ch = groupIndex();
  return ch >= 0 && radio_ok && client.sendChannel(ch, text);
}
int groupLimit() { return MAX_TEXT_LEN - (int)strlen(client.node().node_name) - 2; }   // the mesh puts "name: " in front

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
static uint8_t pool[32];    // real randomness from start-up (entropySeed), stirred at every key press
static bool wifi_open;      // wifi_key holds the key made from the PIN
#define ZERO(x) mbedtls_platform_zeroize(&(x), sizeof(x))

// The chip's generator is only fully random with Bluetooth or Wi-Fi on, and both may be off here. Never repeating is what
// matters for these (a salt and a GCM nonce), so the time, a count and the last salt go in as well.
static void freshBytes(uint8_t* out, int n) {
  struct { uint8_t r[32], pool[32], mac[6], salt[8]; uint32_t cycles, count, seq; int64_t us; } m;
  memset(&m, 0, sizeof(m));
  esp_fill_random(m.r, sizeof(m.r));
  memcpy(m.pool, pool, sizeof(m.pool));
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
  ZERO(h);
}

void entropyStir() {
  struct { uint8_t p[32], r[16]; uint32_t cycles; int64_t us; } m;
  memset(&m, 0, sizeof(m));
  memcpy(m.p, pool, sizeof(pool));
  esp_fill_random(m.r, sizeof(m.r));
  m.cycles = ESP.getCycleCount();
  m.us = esp_timer_get_time();
  mbedtls_sha256_ret((const uint8_t*)&m, sizeof(m), pool, 0);
  ZERO(m);
}
void channelKeyMake(uint8_t out[16]) {   // the chip's generator, the moments of every key pressed so far, and freshBytes()'s mix
  uint8_t m[48], h[32];
  entropyStir();
  freshBytes(m, 16);
  memcpy(m + 16, pool, 32);
  mbedtls_sha256_ret(m, sizeof(m), h, 0);
  memcpy(out, h, 16);
  ZERO(m);
  ZERO(h);
  entropyStir();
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
static bool anyLock() { return there(LOCK_FILES[0]) || there(LOCK_FILES[1]) || there("/lock"); }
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
#define WIPED_FILE "/wiped"
void lockWiped() {   // also if the power goes before the mark is cleared, or if it can't be
  uint8_t b = 1;
  fileSave(WIPED_FILE, &b, 1);
  if (pinMark(false)) SPIFFS.remove(WIPED_FILE);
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
    if (!lock_bad) pinMark(lk.len);
    return;
  }
  LockFile old;
  if (fileLoad("/lock", &old, sizeof(old)) && lockSane(old)) { lk = old; pinMark(lk.len); return; }
  // No copy readable, but there was one (these files exist only once a PIN was set): stays locked. The way out is a restart,
  // or erasing messages and settings; maps and guides stay on the card, so nobody is shut out of those for good.
  bool works = storageWorks(), any = there("/lock");
  for (auto f : LOCK_FILES) any |= there(f);
  uint8_t b;
  int mark = pinMarked();       // kept elsewhere: the files may be gone, or not even seen
  if (!any && works && fileLoad(WIPED_FILE, &b, 1)) { mark = 0; if (pinMark(false)) SPIFFS.remove(WIPED_FILE); }   // erased on purpose
  lock_bad = any || mark == 1 || (mark < 0 && !works);   // unknown, and no way to find out: stays locked too
  if (!lock_bad && works && mark < 0) pinMark(false);
  lock_unsure = !works;
}
bool lockDamaged() { return lock_bad || lock_unsure; }
bool lockLost() { return lock_bad; }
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
  if ((lk.len || anyLock()) && !lockStore(lk)) return false;   // proves the lock on flash is this one, and its new number goes into the nonce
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
  if (!(pin && pin[0]) && !lk.len && !lockDamaged() && !anyLock()) return true;   // there is none to remove
  LockFile n;
  memset(&n, 0, sizeof(n));
  if (pin && pin[0]) {
    freshBytes(n.salt, sizeof(n.salt));
    n.len = strlen(pin);
    lockHash(n.pin, n, pin);
    if (wipe && wipe[0]) { n.wipe_len = strlen(wipe); lockHash(n.wipe, n, wipe); }
  }
  if (n.len && !gone(WIPED_FILE)) return false;
  if (!lockStore(n)) return false;
  // After the files: if the power goes in between, the next start-up reads them and marks it. Without its mark a PIN isn't promised
  if (n.len && !pinMark(true)) { lockStore(lk); return false; }
  if (!n.len) pinMark(false);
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
  if (!prefs.saver || !prefs.ble_off || bluetoothBegun() || !radio_ok || !dio1_cb || !kb_cb) return false;
  if (ms - busy_at < 5000 || ms < 60000 || gps_state == GPS_SEARCH || recording || wd.on || timerNext() >= 0 || guard != G_OFF || client.testRunning() >= 0 || M5Cardputer.Speaker.isPlaying()) return false;
  if (!radio_driver.isInRecvMode() || digitalRead(P_LORA_DIO_1) || !digitalRead(KB_INT) || !digitalRead(0)) return false;
  const struct { gpio_num_t pin; gpio_int_type_t level, edge; } W[] = { { (gpio_num_t)P_LORA_DIO_1, GPIO_INTR_HIGH_LEVEL, GPIO_INTR_POSEDGE },
                                                                      { (gpio_num_t)KB_INT, GPIO_INTR_LOW_LEVEL, GPIO_INTR_ANYEDGE }, { GPIO_NUM_0, GPIO_INTR_LOW_LEVEL, GPIO_INTR_DISABLE } };
  for (auto& w : W) { gpio_intr_disable(w.pin); gpio_wakeup_enable(w.pin, w.level); }
  esp_sleep_enable_gpio_wakeup();
  esp_sleep_enable_timer_wakeup(1000000);
  bool slept = esp_light_sleep_start() == ESP_OK;
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  for (auto& w : W) {
    gpio_wakeup_disable(w.pin);
    gpio_set_intr_type(w.pin, w.edge);
    if (w.edge != GPIO_INTR_DISABLE) gpio_intr_enable(w.pin);
  }
  if (digitalRead(P_LORA_DIO_1)) dio1_cb();
  if (!digitalRead(KB_INT)) kb_cb(kb_arg);
  return slept;
}

// ================================================================ all of it

// The chip's generator is only certain to be random while Wi-Fi or Bluetooth runs, or with this source on. That one uses the
// ADC, so: once, first thing in setup().
void entropySeed() {
  bootloader_random_enable();
  uint8_t r[64];
  for (int i = 0; i < 4; i++) {
    delay(2);
    esp_fill_random(r, sizeof(r));
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_starts_ret(&sha, 0);
    mbedtls_sha256_update_ret(&sha, pool, sizeof(pool));
    mbedtls_sha256_update_ret(&sha, r, sizeof(r));
    mbedtls_sha256_finish_ret(&sha, pool);
    mbedtls_sha256_free(&sha);
  }
  bootloader_random_disable();
  mbedtls_platform_zeroize(r, sizeof(r));
}

void entropyBytes(uint8_t* out, size_t n) {   // from the pool, for keys that are made while nothing else is a sure source
  while (n) {
    uint8_t h[32];
    entropyStir();
    freshBytes(h, sizeof(h));
    size_t k = min(n, sizeof(h));
    memcpy(out, h, k);
    out += k;
    n -= k;
    ZERO(h);
  }
  entropyStir();
}

void fieldBegin() {
  track.clear();
  fileLoad("/roster2", &roster, sizeof(roster));
  roster.loaded();
  fileLoad("/places", &places, sizeof(places));
  for (auto& p : places.p) p.name[sizeof(p.name) - 1] = 0;
  own_ever = fileLoad("/own", &own_checkin, sizeof(own_checkin));
  own_checkin.loaded();
  fileLoad("/libcount", &lib_count, sizeof(lib_count));
  timersLoad();
  lockLoad();
  lockDelay();
  storesLoad();
  if (!fileLoad("/kit", &kit_skip, sizeof(kit_skip))) kit_skip = 0;
  for (auto& i : larder.it) i.name[sizeof(i.name) - 1] = 0;
  if (!fileLoad("/help", &help, sizeof(help))) {
    memset(&help, 0, sizeof(help));
    if (fileLoad("/help", &help, offsetof(HelpState, conv))) memcpy(help.conv, prefs.group, CONV_ID_LEN);   // from alpha 7
  }
  help.note[sizeof(help.note) - 1] = 0;
  help_kept = help;
  SPIFFS.remove("/roster");   // alpha 7: shorter names, and no telling which group
  if (help.active) { help_at = millis() + 15000; help_owed = true; helpWantFix(); }   // a call for help survives a restart
}
void fieldLoop() {
  tuneLoop();
  timerLoop();
  guardLoop();
  if (prefs.onboarded) checkinLoop();
  trailLoop();
  if (roster_dirty && (int32_t)(millis() - roster_save_at) >= 0) {
    roster_dirty = false;
    fileSave("/roster2", &roster, sizeof(roster));
  }
}
void fieldFlush() {
  if (wd.on) wdStop();
  helpSave();
  if (roster_dirty) fileSave("/roster2", &roster, sizeof(roster));
  roster_dirty = false;
  trackStop();
  if (npending) trackFlush();   // it may have failed earlier
}
void trackSave() { if (npending) trackFlush(); }
bool trackUnsaved() { return npending > 0 || track_lost; }
static bool emptyDir(const char* dir) {   // true once it is seen to be empty, or was never there
  if (!SD.exists(dir)) return true;
  for (int i = 0; i < 20000; i++) {   // reopened each time: deleting while listing skips files
    File d = SD.open(dir);
    if (!d) return false;
    File f = d.openNextFile();
    if (!f) return true;
    char path[96];
    const char* n = strrchr(f.name(), '/');
    snprintf(path, sizeof(path), "%s/%s", dir, n ? n + 1 : f.name());
    f.close();
    d.close();
    if (!SD.remove(path)) return false;
  }
  return false;
}
bool fieldWipe() {
  nvs_handle_t h;   // phone pairings. The rest of this storage may belong to a launcher
  bool paired = false;   // some may be left
  esp_err_t e = nvs_open("bt_config.conf", NVS_READONLY, &h);
  if (e == ESP_OK) { nvs_close(h); e = nvs_open("bt_config.conf", NVS_READWRITE, &h); }
  if (e == ESP_OK) { paired = nvs_erase_all(h) != ESP_OK || nvs_commit(h) != ESP_OK; nvs_close(h); }
  else paired = e != ESP_ERR_NVS_NOT_FOUND;
  if (wd.on) wdStop();   // neither may hold a file open, or write one after this
  trackStop();
  if (!sdOpen()) return false;
  bool ok = emptyDir("/tracks") && !paired;
  ok = emptyDir("/meshcore") && ok;
  for (auto f : { "/stores.csv", "/stores-saved.csv", "/stores-saved.tmp", "/mylist.csv", "/logbook.csv" }) { SD.remove(f); ok = !SD.exists(f) && ok; }
  sdClose();
  return ok;
}
