#include "fetch.h"
#include <HTTPClient.h>
#include <SD.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <esp_rom_crc.h>
#include <esp_spi_flash.h>
#include <mbedtls/sha256.h>
#include <ed_25519.h>
#include "field/manifest.h"
#include "field/pack.h"
#include "field/slots.h"
#include "field/tar.h"
#include "fetch_key.h"
#include "target.h"
#include "store.h"
#include "ui.h"
#include <M5Cardputer.h>

#ifndef LIBRARY_URL
#define LIBRARY_URL "https://github.com/paneraiguy/peregrine/releases/download/library/"   // library.txt and library.tar, in a release of their own
#endif
#ifndef UPDATES_URL
#define UPDATES_URL "https://github.com/paneraiguy/peregrine/releases/download/updates/"   // firmware.txt, firmware.bin, catalog.txt (maps.txt: for alpha 2 and 3)
#endif
#ifndef MAPS_URL
#define MAPS_URL "https://github.com/paneraiguy/peregrine/releases/download/maps/"   // <id>.pmap
#endif

// Survives a restart but not a power cut, and never touches flash.
struct Request { uint32_t magic; uint8_t what; char ssid[33], pass[64]; char result[64]; uint32_t result_magic; };
RTC_NOINIT_ATTR static Request rq;
#define MAGIC 0x4C494233
#define BUF   4096

void fetchRequest(const char* ssid, const char* pass, FetchKind what) {
  memset(&rq, 0, sizeof(rq));
  rq.what = what;
  strlcpy(rq.ssid, ssid, sizeof(rq.ssid));
  strlcpy(rq.pass, pass, sizeof(rq.pass));
  rq.magic = MAGIC;
  delay(50);
  ESP.restart();
}
bool fetchPending() { return esp_reset_reason() == ESP_RST_SW && rq.magic == MAGIC; }
const char* fetchResult() {
  static char s[64];
  s[0] = 0;
  if (esp_reset_reason() == ESP_RST_SW && rq.result_magic == MAGIC) strlcpy(s, rq.result, sizeof(s));
  rq.result_magic = 0;
  return s;
}

static bool memory_lent;
static const char* title = "Library";
// Checking for updates: what became of each part. All of it is shown at the end, so that no result hides another.
static char fw_note[64], map_note[64];
static bool fw_current, fw_saved, fw_installed, checking;

static void finish(const char* what) {
  sdUnmount();
  if (checking) {
    WiFi.disconnect(true, true);
    const char* part[][2] = { { "Firmware", fw_note }, { "Install", fw_saved ? "Restart, Launcher, SD, pick it" : "" }, { "Maps", map_note }, { "Library", what } };
    for (auto& p : part) {
      if (!p[1][0]) continue;
      char s[64];
      snprintf(s, sizeof(s), "%s (press any key)", p[0]);
      uiBare(s, p[1], false);
      // a fresh press of any key or G0. Goes on by itself, so that nobody can get stuck here
      bool up = false;
      for (uint32_t t = millis(); millis() - t < 8000; delay(20)) {
        M5Cardputer.update();
        bool down = M5Cardputer.Keyboard.isPressed() || M5Cardputer.BtnA.isPressed();
        if (!down) up = true;
        else if (up) break;
      }
    }
    static char all[64];
    snprintf(all, sizeof(all), "Firmware: %s", fw_note);
    if (fw_installed) what = "Updated. Keep it on for a minute";
    else if (fw_saved) what = "New firmware on the card: install it with Launcher";
    else if (!fw_current) what = all;
    else { snprintf(all, sizeof(all), "Library: %s", what); what = all; }
  } else uiBare(title, what, false);
  WiFi.disconnect(true, true);
  memset(&rq, 0, sizeof(rq));
  strlcpy(rq.result, what, sizeof(rq.result));
  rq.result_magic = MAGIC;
  delay(1200);
  ESP.restart();
}

struct CardSink : tar::Sink {   // library/... goes to /library.new/..., without the topics nobody wants
  File f;
  const char* topics = "";
  bool skip = false;
  int kept = 0;
  char path[100];
  uint32_t crc = 0, len = 0;
  bool wanted(const char* p) {   // library/<topic>/... Files outside a topic (the index) always
    char id[28];
    const char* q = strchr(p += 8, '/');
    if (!q) return true;
    snprintf(id, sizeof(id), "%.*s", (int)(q - p), p);
    return manifest::topicIn(topics, id);
  }
  static void where(char* out, int size, const char* p) { snprintf(out, size, "/library.new%s", p + 7); }
  // version.txt says "complete and verified": only fetchRun() may make it, so nothing in the archive may be called that,
  // file or folder. FAT ignores case and dots at the end
  static bool reserved(const char* p) {   // topics.txt as well: what was chosen here
    p += 7;
    while (*p == '/') p++;
    int n = strcspn(p, "/");
    while (n && p[n - 1] == '.') n--;
    return (n == 11 && !strncasecmp(p, "version.txt", 11)) || (n == 10 && !strncasecmp(p, "topics.txt", 10));
  }
  bool dir(const char* p) override { if (reserved(p)) return false; if (strlen(p) > 8 && !wanted(p)) return true; char s[100]; where(s, sizeof(s), p); return SD.exists(s) || SD.mkdir(s); }
  bool open(const char* p, uint32_t) override {
    char s[100];
    where(s, sizeof(s), p);
    if (reserved(p)) return false;
    skip = !wanted(p);
    if (skip) return true;
    kept++;
    for (char* q = s + 1; (q = strchr(q, '/')); q++) { *q = 0; bool ok = SD.exists(s) || SD.mkdir(s); *q = '/'; if (!ok) return false; }
    strcpy(path, s);
    crc = len = 0;
    f = SD.open(s, FILE_WRITE);
    return (bool)f;
  }
  bool write(const uint8_t* d, int n) override {
    if (skip) return true;
    crc = esp_rom_crc32_le(crc, d, n);
    len += n;
    return f.write(d, n) == (size_t)n;
  }
  bool close() override {   // read back: closing a file doesn't say whether the card took it
    if (skip) return true;
    f.close();
    f = SD.open(path);
    uint8_t b[256];
    uint32_t c = 0, l = 0;
    for (int n; f && (n = f.read(b, sizeof(b))) > 0; l += n) c = esp_rom_crc32_le(c, b, n);
    f.close();
    return c == crc && l == len;
  }
};

static bool removeTree(const char* path, int depth = 0) {
  for (int i = 0; i < 600; i++) {   // reopened each time: deleting while listing skips entries
    File d = SD.open(path);
    if (!d) return true;
    File e = d.openNextFile();
    if (!e) { d.close(); return SD.rmdir(path); }
    char s[110];
    const char* n = strrchr(e.name(), '/');
    snprintf(s, sizeof(s), "%s/%s", path, n ? n + 1 : e.name());
    bool is_dir = e.isDirectory();
    e.close();
    d.close();
    if (is_dir ? depth > 3 || !removeTree(s, depth + 1) : !SD.remove(s)) return false;
  }
  return false;
}

static uint32_t versionAt(const char* path) {   // 0 = none, or not a proper one
  File f = SD.open(path);
  long v = f && !f.isDirectory() ? f.parseInt() : 0;
  if (f) f.close();
  return v > 0 ? v : 0;
}
// /library.new gets its version.txt last, so having one means it is complete.
void libraryRecover() {
  if (SD.exists("/library")) return;
  if (versionAt("/library.new/version.txt")) SD.rename("/library.new", "/library");
  else if (SD.exists("/library.old")) SD.rename("/library.old", "/library");
}

static bool libraryUnclear() {   // still none after libraryRecover(), though there is something to recover: hands off
  return !SD.exists("/library") && (SD.exists("/library.old") || versionAt("/library.new/version.txt"));
}
// A new map takes the old one's place in two steps, the old one waiting in a folder of ours. Finishes or undoes that after a
// power cut: the old one only goes once the new one is there and whole.
#define MAPS_OLD "/maps/.peregrine-old"
static bool mapWhole(const char* path, pack::Head& h) {
  uint8_t b[pack::HEAD];
  File f = SD.open(path);
  return f && !f.isDirectory() && f.read(b, sizeof(b)) == sizeof(b) && pack::head(b, f.size(), h);
}
void mapsRecover() {
  static pack::Head h;
  for (int i = 0; i < 30; i++) {
    char old[64] = "", path[48];
    File d = SD.open(MAPS_OLD);
    if (!d) return;
    while (!old[0]) {
      File f = d.openNextFile();
      if (!f) break;
      const char* n = strrchr(f.name(), '/');
      n = n ? n + 1 : f.name();
      if (f.isDirectory() || strlen(n) > 32) continue;
      snprintf(old, sizeof(old), MAPS_OLD "/%s", n);
      snprintf(path, sizeof(path), "/maps/%s", n);
    }
    d.close();
    if (!old[0]) return;
    if (mapWhole(path, h)) { if (!SD.remove(old)) return; }
    else if (SD.exists(path) || !SD.rename(old, path)) return;   // something else is in its place: leave both
  }
}

static uint32_t installedVersion() { return versionAt("/library/version.txt"); }
bool begin(HTTPClient& http, WiFiClient& plain, WiFiClientSecure& tls, const String& url) {
  // Whoever serves the file can't change it: library.txt carries our signature over the archive's hash. So the
  // server's certificate isn't checked, and an expired root can't lock out a device that hasn't been updated for years.
  tls.setInsecure();
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(15000);
  http.useHTTP10(true);   // the archive is read as a raw stream: no chunks
  return url.startsWith("https:") ? http.begin(tls, url) : http.begin(plain, url);
}

// Some bytes of the answer within the time, 0 = none came. Whatever the connection claims, it ends.
static int take(WiFiClient* in, uint8_t* to, int max, uint32_t& last, uint32_t limit, bool& over) {
  int n = in->available();
  n = n > 0 ? in->read(to, min(n, max)) : 0;
  if (n > 0) { last = millis(); return n; }
  over = millis() - last > limit || (!in->connected() && in->available() <= 0);
  delay(2);
  return 0;
}
static char* body(HTTPClient& http, int max) {   // all of a small file, with a 0 at the end; free() it
  int size = http.getSize(), got = 0;
  WiFiClient* in = http.getStreamPtr();
  char* t = in && size > 0 && size <= max ? (char*)malloc(size + 1) : NULL;
  uint32_t last = millis(), began = last;
  bool over = false;
  while (t && got < size && !over && millis() - began < 60000) got += take(in, (uint8_t*)t + got, size - got, last, 15000, over);
  if (t && got < size) { free(t); t = NULL; }
  if (t) t[size] = 0;
  return t;
}

// A small signed file. 1 = good, 0 = not published, -1 = no answer, -2 = not ours
static int manifestGet(manifest::Kind k, const String& url, manifest::Info& m) {
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  if (!begin(http, plain, tls, url)) return -1;
  int code = http.GET();
  if (code == 404) return 0;
  char* t = code == 200 ? body(http, 1000) : NULL;
  http.end();
  if (!t) return -1;
  char msg[160];
  bool ok = manifest::parse(k, t, m, msg, sizeof(msg));
  free(t);
  if (!ok || !ed25519_verify(m.sig, (const uint8_t*)msg, strlen(msg), LIBRARY_KEY)) return -2;
  return 1;
}

// Reads the body in pieces and checks its size and hash. `use` returns false to stop.
template <class F> static bool download(const String& url, const manifest::Info& m, F use) {
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  if (!begin(http, plain, tls, url) || http.GET() != 200) return false;
  WiFiClient* in = http.getStreamPtr();
  uint8_t* buf = in && http.getSize() == (int)m.size ? (uint8_t*)malloc(BUF) : NULL;
  if (!buf) return false;
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  uint32_t got = 0, last = millis(), shown = 0;
  bool ok = true;
  while (ok && got < m.size) {
    bool over = false;
    int n = take(in, buf, min<uint32_t>(BUF, m.size - got), last, 20000, over);
    if (over) break;
    if (!n) continue;
    mbedtls_sha256_update_ret(&sha, buf, n);
    ok = use(buf, n);
    got += n;
    if (millis() - shown > 500) { shown = millis(); char s[40]; snprintf(s, sizeof(s), "Downloading, %u%%", (unsigned)((uint64_t)got * 100 / m.size)); uiBare(title, s, false); }
  }
  http.end();
  free(buf);
  uint8_t have[32];
  mbedtls_sha256_finish_ret(&sha, have);
  mbedtls_sha256_free(&sha);
  return ok && got == m.size && !memcmp(have, m.want, 32);
}
// Read back from the card: is it what was signed? 1 = yes, 0 = no, -1 = could not tell (no memory, card trouble)
static int fileCheck(const char* path, const manifest::Info& m) {
  File f = SD.open(path);
  if (!f) return -1;
  if (f.isDirectory() || f.size() != m.size) return 0;
  uint8_t* buf = (uint8_t*)malloc(BUF);
  if (!buf) return -1;
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  uint32_t got = 0;
  for (int n; got < m.size && (n = f.read(buf, BUF)) > 0; got += n) mbedtls_sha256_update_ret(&sha, buf, n);
  uint8_t have[32];
  mbedtls_sha256_finish_ret(&sha, have);
  mbedtls_sha256_free(&sha);
  free(buf);
  return got != m.size ? -1 : !memcmp(have, m.want, 32);
}
static bool room(uint64_t need) {
  uint64_t total = SD.totalBytes(), used = SD.usedBytes();
  return total > used && total - used >= need;
}

// Installed straight from a computer, the flash has two slots and both are ours: the new version goes into the one that isn't
// running. It has to prove itself (main.cpp) or the old one comes back. With a launcher the other slot may hold somebody's
// second firmware: then the file stays on the card and the launcher installs it.
bool ownLayout() {
  slots::App a[4];
  int n = 0;
  for (esp_partition_iterator_t i = esp_partition_find(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_ANY, NULL); i; i = esp_partition_next(i)) {
    const esp_partition_t* p = esp_partition_get(i);
    if (n < 4) a[n] = { p->address, p->size, (uint8_t)p->subtype };
    n++;
  }
  const esp_partition_t* run = esp_ota_get_running_partition();
  return n <= 4 && run && slots::ours(a, n, run->address);
}
// The layout alone could be anybody's. The file is a whole flash image: its boot loader and partition table must be the very
// ones this device starts with, so it was set up from one of our images and knows how to go back.
static bool sameBase(File& f, uint8_t* b) {   // b: 2 x 256 bytes
  int last = 0, tail = 0;
  for (int pass = 0; pass < 2; pass++) {      // 1st: where the boot loader ends in the file. 2nd: compare up to there, and the table
    if (!f.seek(0)) return false;
    for (int at = 0; at < 0x9000; at += 256) {
      if (f.read(b, 256) != 256) return false;
      if (!pass && !at && b[23] == 1) tail = 33;   // a checksum and hash follow: a tool that sets those two bytes works them out again
      if (!pass) { if (at < 0x8000) for (int i = 0; i < 256; i++) if (b[i] != 0xFF) last = at + i + 1; continue; }
      int n = at >= 0x8000 ? 256 : constrain(last - tail - at, 0, 256);
      if (!n) continue;
      if (spi_flash_read(at, b + 256, 256) != ESP_OK) return false;
      if (!at) memcpy(b + 256 + 2, b + 2, 2);   // flash mode and size: a flashing tool may set them
      if (memcmp(b, b + 256, n)) return false;
    }
  }
  return last > tail;
}
static int slotEmpty(const esp_partition_t* p, uint8_t* b) {   // 1 = erased, 0 = something is there, -1 = could not read. b: BUF bytes
  for (uint32_t at = 0; at < p->size; at += BUF) {
    if (esp_partition_read(p, at, b, BUF) != ESP_OK) return -1;
    for (int i = 0; i < BUF; i++) if (b[i] != 0xFF) return 0;
  }
  return 1;
}
// Everything is read once more here and compared with the signed hash, whatever happened to the card since the last check.
// Nothing is switched over before that. NULL = done
static const char* install(File& f, const esp_partition_t* to, const manifest::Info& m, uint8_t* buf) {
  const uint32_t APP = 0x10000;   // where the program starts in the file (scripts/package.sh)
  esp_ota_handle_t h;
  if (f.size() != m.size || m.size <= APP || m.size - APP > to->size || !f.seek(0)) return "can't be installed here";
  uiBare("Installing", "Starting. Don't switch off", false);   // erasing first takes some seconds
  if (esp_ota_begin(to, m.size - APP, &h) != ESP_OK) return "could not start";
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts_ret(&sha, 0);
  uint32_t at = 0, shown = 0;
  bool ok = true;
  while (ok && at < m.size) {
    int n = f.read(buf, min<uint32_t>(BUF, at < APP ? APP - at : m.size - at));
    ok = n > 0;
    if (!ok) break;
    mbedtls_sha256_update_ret(&sha, buf, n);
    if (at >= APP) ok = esp_ota_write(h, buf, n) == ESP_OK;
    at += n;
    if (millis() - shown > 500) { shown = millis(); char s[40]; snprintf(s, sizeof(s), "%u%%. Don't switch off", (unsigned)((uint64_t)at * 100 / m.size)); uiBare("Installing", s, false); }
  }
  uint8_t have[32];
  mbedtls_sha256_finish_ret(&sha, have);
  mbedtls_sha256_free(&sha);
  if (!ok || at != m.size || memcmp(have, m.want, 32)) { esp_ota_abort(h); return "failed, old one stays"; }
  if (esp_ota_end(h) != ESP_OK || esp_ota_set_boot_partition(to) != ESP_OK) return "failed, old one stays";
  return NULL;
}
// True = dealt with here. False = the file is on the card for a launcher or a cable.
static bool selfInstall(const char* path, const manifest::Info& m) {
  if (!ownLayout()) return false;
  const esp_partition_t* to = esp_ota_get_next_update_partition(NULL);
  uint8_t* buf = (uint8_t*)malloc(BUF);
  File f = SD.open(path);
  bool can = to && buf && f && sameBase(f, buf);
  if (can) {
    char s[40];
    snprintf(s, sizeof(s), "Install %s?", m.name);
    can = uiYes(s, "Enter: yes   Other keys: later");
    // Whatever is there is erased, and nothing in it says for sure whose it is. So the owner says so, every time.
    int empty = can ? slotEmpty(to, buf) : 1;
    if (empty < 0) { free(buf); snprintf(fw_note, sizeof(fw_note), "%s, could not check the flash", m.name); return true; }
    if (!empty) can = uiYes("Replace what is there?", "Old version or other (Enter)");
    if (!can) snprintf(fw_note, sizeof(fw_note), "%s, not installed yet", m.name);
    else {
      const char* why = install(f, to, m, buf);
      snprintf(fw_note, sizeof(fw_note), "%s %s", m.name, why ? why : "installed");
      fw_installed = !why;
    }
    f.close();
    if (fw_installed) SD.remove(path);
    free(buf);
    return true;
  }
  free(buf);
  return false;
}

static void firmwareCheck() {
  title = "Firmware";
  uiBare(title, "Looking for a new version", false);
  manifest::Info m;
  int got = manifestGet(manifest::FIRMWARE, UPDATES_URL "firmware.txt", m);
  if (got <= 0) { strcpy(fw_note, got == -2 ? "refused, not signed by us" : got ? "no answer" : "nothing published"); return; }
  if (m.version <= FW_BUILD) { fw_current = true; strcpy(fw_note, "up to date"); return; }
  char path[48];
  snprintf(path, sizeof(path), "/peregrine-%s.bin", m.name);
  const int ABSENT = 2;
  int there = SD.exists(path) ? fileCheck(path, m) : ABSENT;
  if (there < 0) { strcpy(fw_note, "could not read the card"); return; }   // may well be fine: leave it
  if (there != 1) {
    if (there == 0 && !SD.remove(path)) { snprintf(fw_note, sizeof(fw_note), "damaged file on the card"); return; }   // nobody should install that
    if (!room((uint64_t)m.size + 2000000)) { snprintf(fw_note, sizeof(fw_note), "%s, card is full", m.name); return; }
    SD.remove("/peregrine.part");
    File out = SD.open("/peregrine.part", FILE_WRITE);
    bool ok = out && download(UPDATES_URL "firmware.bin", m, [&](const uint8_t* d, int n) { return out.write(d, n) == (size_t)n; });
    if (out) out.close();
    if (ok) { uiBare(title, "Checking the file", false); ok = fileCheck("/peregrine.part", m) == 1; }
    ok = ok && SD.rename("/peregrine.part", path);
    if (!ok) { SD.remove("/peregrine.part"); snprintf(fw_note, sizeof(fw_note), "%s, download failed", m.name); return; }
  }
  if (selfInstall(path, m)) return;
  snprintf(fw_note, sizeof(fw_note), "%s is on the card", m.name);
  fw_saved = true;
}

// ---- what is on offer (catalog.txt), and choosing from it ----
struct Offer { manifest::Item it; uint32_t have; };   // have: the day of the copy on the card, 0 = none
static Offer* offers;
static int noffers;
#define MAX_OFFERS 64

static uint32_t mapDay(const char* id) {
  char path[48];
  static pack::Head h;
  snprintf(path, sizeof(path), "/maps/%s.pmap", id);
  if (!SD.exists(path)) return 0;
  return mapWhole(path, h) ? h.made : 1;   // 1 = damaged: always older
}
static int catalogGet(bool map) {   // as manifestGet
  WiFiClient plain;
  WiFiClientSecure tls;
  HTTPClient http;
  if (!begin(http, plain, tls, UPDATES_URL "catalog.txt")) return -1;
  int code = http.GET();
  if (code == 404) return 0;
  char* t = code == 200 ? body(http, 16000) : NULL;
  http.end();
  if (!t) return -1;
  uint8_t sig[64];
  const char* p = manifest::catalog(t, sig);
  if (!p || !ed25519_verify(sig, (const uint8_t*)p, strlen(p), LIBRARY_KEY)) { free(t); return -2; }
  free(offers);
  noffers = 0;
  offers = (Offer*)malloc(MAX_OFFERS * sizeof(Offer));
  if (!offers) { free(t); return -3; }
  while (noffers < MAX_OFFERS && manifest::item(p, offers[noffers].it))
    if (offers[noffers].it.map == map) { offers[noffers].have = map ? mapDay(offers[noffers].it.id) : 0; noffers++; }
  free(t);
  return noffers ? 1 : 0;
}
static const char* catalogTrouble(int got) { return got == -2 ? "Refused: not signed by us" : got == -3 ? "Not enough memory" : got ? "The server did not answer" : "Nothing published yet"; }

static bool anyMap() {
  File d = SD.open("/maps");
  while (d) {
    File f = d.openNextFile();
    if (!f) break;
    int n = strlen(f.name());
    if (n > 5 && !strcasecmp(f.name() + n - 5, ".pmap")) return true;
  }
  return false;
}
static void mapsCheck() {
  if (!anyMap()) return;
  int got = catalogGet(true), newer = 0;
  for (int i = 0; i < noffers && got > 0; i++) newer += offers[i].have && offers[i].have < offers[i].it.made;
  if (got <= 0) strcpy(map_note, got == -2 ? "refused, not signed by us" : "could not check");
  else if (newer) snprintf(map_note, sizeof(map_note), "%d newer: Trail, Get maps", newer);
  else strcpy(map_note, "up to date");
}

static bool pickMaps(bool* on) {   // draws, waits, and says whether to go ahead
  static char value[MAX_OFFERS][20];
  const char* names[MAX_OFFERS], *values[MAX_OFFERS];
  for (int i = 0; i < noffers; i++) {
    const Offer& o = offers[i];
    on[i] = o.have && o.have < o.it.made;   // newer ones of what you have
    if (o.have >= o.it.made) strcpy(value[i], "on the card");
    else snprintf(value[i], sizeof(value[i]), "%s%u MB", o.have ? "update, " : "", (unsigned)((o.it.size + 500000) / 1000000));
    names[i] = o.it.name;
    values[i] = value[i];
  }
  bool there[MAX_OFFERS];
  for (int i = 0; i < noffers; i++) there[i] = offers[i].have >= offers[i].it.made;   // can still be ticked, to fetch it again
  return uiPick(hall::TRAIL, "Maps to download", names, values, on, there, noffers, "D download");
}

// Maps are big and nothing else uses the bus now, so the card runs faster if it can.
static bool card_fast;
static bool cardSpeed(bool fast) {
  sdUnmount();
  card_fast = fast && sdMount(20000000);
  if (!card_fast) { sdUnmount(); return sdMount(); }
  return true;
}

// Carries on where an earlier try stopped. The whole file is read back and checked before it gets its name.
static const char* mapGet(const manifest::Item& m) {   // NULL = done
  char part[48], path[48];
  snprintf(part, sizeof(part), "/maps/%s.part", m.id);
  snprintf(path, sizeof(path), "/maps/%s.pmap", m.id);
  manifest::Info want = {};
  want.size = m.size;
  memcpy(want.want, m.want, 32);
  uint8_t* buf = (uint8_t*)malloc(BUF);
  if (!buf) return "Not enough memory";
  const char* why = NULL;
  uint32_t shown = 0;
  int code = 0, room_k = 0;
  uint32_t best = 0;   // the furthest it ever got: starting over again and again is not progress
  for (int stuck = 0, tries = 0; !why; tries++) {
    File f = SD.open(part);
    uint32_t at = f ? f.size() : 0;
    if (f) f.close();
    if (at > m.size) { SD.remove(part); at = 0; }
    if (at == m.size) break;
    if (!room((uint64_t)(m.size - at) + 2000000)) { why = "The card is full"; break; }
    if (stuck > 8 || tries > 60) {   // what it says helps to find out why
      static char s[64];
      snprintf(s, sizeof(s), "Stopped, %u MB (%d %dK %d%s)", (unsigned)(at / 1000000), code, room_k, (int)WiFi.RSSI(), memory_lent ? "" : " M");
      why = s;
      break;
    }
    if (stuck == 2 && card_fast && !cardSpeed(false)) { why = "Could not read the card"; break; }   // perhaps the card can't keep up
    bool fresh = stuck == 4 || stuck == 7;
    if (fresh) { WiFi.disconnect(); for (int i = 0; i < 20 && WiFi.status() == WL_CONNECTED; i++) delay(100); }
    if (uiStopKey()) { why = "Stopped"; break; }
    if (fresh || WiFi.status() != WL_CONNECTED) {
      WiFi.reconnect();
      for (int i = 0; i < 200 && !why && WiFi.status() != WL_CONNECTED; i++) { delay(100); if (uiStopKey()) why = "Stopped"; }
      if (why) break;
    }
    WiFiClient plain;
    WiFiClientSecure tls;
    HTTPClient http;
    uint32_t got = 0;
    if (begin(http, plain, tls, String(MAPS_URL) + m.id + ".pmap")) {
      if (at) http.addHeader("Range", String("bytes=") + at + "-");
      tls.setHandshakeTimeout(30);
      http.setConnectTimeout(15000);
      room_k = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024;   // before the connection takes its share
      code = http.GET();
      if (code < 0) { char t[8]; int e = tls.lastError(t, sizeof(t)); if (e) code = e; }          // the TLS library's own reason
      if (at && code == 200 && http.getSize() == (int)m.size) at = 0;   // the whole file again: FILE_WRITE below starts it afresh
      if ((code == 200 || code == 206) && http.getSize() == (int)(m.size - at)) {
        File out = SD.open(part, at ? FILE_APPEND : FILE_WRITE);
        WiFiClient* in = http.getStreamPtr();
        if (!out) why = "SD card not writable";
        uint32_t last = millis();
        while (out && in && at + got < m.size) {
          bool over = false;
          int n = take(in, buf, min<uint32_t>(BUF, m.size - at - got), last, 15000, over);
          if (over) break;
          if (n && out.write(buf, n) != (size_t)n) { why = "SD card not writable"; break; }
          got += n;
          if (millis() - shown > 1000) {
            shown = millis();
            char s[48];
            snprintf(s, sizeof(s), "%u of %u MB. Del: stop", (unsigned)((at + got) / 1000000), (unsigned)((m.size + 500000) / 1000000));
            uiBare(m.name, s, false);
          }
          if (uiStopKey()) { why = "Stopped"; break; }
        }
        if (out) out.close();
      }
      http.end();
    }
    if (at + got > best + 16000) { best = at + got; stuck = 0; } else stuck++;
    if (!why && at + got < m.size) for (int i = 0; i < 10 * (1 + stuck) && !why; i++) { delay(100); if (uiStopKey()) why = "Stopped"; }
  }
  free(buf);
  if (why) return why;
  uiBare(m.name, "Checking the file", false);
  int good = fileCheck(part, want);
  if (good != 1 && card_fast) { if (!cardSpeed(false)) return "Could not read the card"; good = fileCheck(part, want); }   // perhaps only the speed
  if (good < 0) return "Could not read the card";
  if (!good) { SD.remove(part); return "It arrived damaged. Try again"; }
  if (SD.exists(path)) {
    char old[64];
    snprintf(old, sizeof(old), MAPS_OLD "/%s.pmap", m.id);
    if ((!SD.exists(MAPS_OLD) && !SD.mkdir(MAPS_OLD)) || !SD.rename(path, old)) return "SD card not writable";
  }
  bool ok = SD.rename(part, path);
  mapsRecover();   // drops the old one, or brings it back
  return ok ? NULL : "SD card not writable";
}
static void getMaps() {   // never returns
  title = "Maps";
  uiBare(title, "Looking at what there is", false);
  mapsRecover();
  int got = catalogGet(true);
  if (got <= 0) finish(catalogTrouble(got));
  static bool on[MAX_OFFERS];
  if (!pickMaps(on)) finish("Nothing was changed");
  if (!SD.exists("/maps") && !SD.mkdir("/maps")) finish("SD card not writable");
  if (!cardSpeed(true)) finish("Could not read the card");
  int done = 0;
  const char* why = NULL;
  for (int i = 0; i < noffers && !why; i++) if (on[i]) { why = mapGet(offers[i].it); if (!why) done++; }
  static char s[64];
  if (why) finish(why);
  snprintf(s, sizeof(s), done ? "%d map%s on the card" : "Already up to date", done, done == 1 ? "" : "s");
  finish(s);
}

// Fills `list` with the topics to keep, one a line; "" = all. False = the question was cancelled.
static bool pickTopics(char* list, int size) {
  static bool on[MAX_OFFERS];
  static char value[MAX_OFFERS][14];
  const char* names[MAX_OFFERS], *values[MAX_OFFERS];
  for (int i = 0; i < noffers; i++) {
    on[i] = manifest::topicIn(list, offers[i].it.id);
    snprintf(value[i], sizeof(value[i]), "%u guides", (unsigned)offers[i].it.size);
    names[i] = offers[i].it.name;
    values[i] = value[i];
  }
  if (!uiPick(hall::LIBRARY, "Topics to keep", names, values, on, NULL, noffers, "D download")) return false;
  bool all = true;
  int n = 0;
  list[0] = 0;
  for (int i = 0; i < noffers; i++) { if (on[i]) n += snprintf(list + n, size - n, "%s\n", offers[i].it.id); else all = false; if (n >= size) { all = true; break; } }
  if (all) list[0] = 0;
  return true;
}

static void run(void*) {
  Request r = rq;
  rq.magic = 0;   // one try, whatever happens
  memset(rq.pass, 0, sizeof(rq.pass));
  const bool updates = r.what == FETCH_UPDATES;
  if (updates) title = "Updates";
  if (r.what == FETCH_MAPS) title = "Maps";
  pinMode(P_LORA_NSS, OUTPUT);
  digitalWrite(P_LORA_NSS, HIGH);   // the radio shares the card's bus
  if (!sdMount()) { memset(&r.pass, 0, sizeof(r.pass)); finish("No SD card found"); }
  libraryRecover();
  uiBare(title, "Joining your Wi-Fi", false);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(r.ssid, r.pass);
  memset(&r.pass, 0, sizeof(r.pass));
  for (uint32_t t = millis(); WiFi.status() != WL_CONNECTED;) { if (millis() - t > 25000) finish("No Wi-Fi. Is it 2.4 GHz?"); delay(100); }
  WiFi.setSleep(false);   // twice as fast
  if (r.what == FETCH_MAPS) getMaps();
  if (updates) {
    checking = true;
    firmwareCheck();
    mapsCheck();
    title = "Library";
  }

  String base = LIBRARY_URL;
  if (File f = SD.open("/library-url.txt")) {   // another server (tests, a local copy); the signature must still be ours
    base = f.readStringUntil('\n');
    base.trim();
    f.close();
    if (!base.endsWith("/")) base += "/";
  }
  uiBare(title, "Looking for a new version", false);
  manifest::Info m;
  int found = manifestGet(manifest::LIBRARY, base + "library.txt", m);
  if (found <= 0) finish(found == 0 ? "No library published yet" : found == -1 ? "The server did not answer" : "Refused: not signed by us");
  static char topics[900], had[900];
  if (SD.exists("/library/topics.txt")) {
    File f = SD.open("/library/topics.txt");
    int size = f ? f.size() : 0;
    if (size < 1 || size >= (int)sizeof(had) || f.read((uint8_t*)had, size) != (size_t)size) finish("Could not read the card");
    f.close();
  }
  if (!installedVersion() && SD.exists("/library/version.txt")) finish("Could not read library/version.txt");
  strlcpy(topics, had, sizeof(topics));
  if (libraryUnclear()) finish("Could not read the card");
  if (m.version < installedVersion()) finish("yours is newer than ours");
  if (!updates) {
    int got = catalogGet(false);
    if (got > 0) { if (!pickTopics(topics, sizeof(topics))) finish("Nothing was changed"); }
    else if (installedVersion()) finish(catalogTrouble(got));
    else { uiBare("No list of topics", "Taking all of them", false); delay(2500); }
    free(offers);
    offers = NULL;
    noffers = 0;
  }
  if (m.version == installedVersion() && !strcmp(topics, had)) finish(updates ? "up to date" : "Already up to date");
  if (!room((uint64_t)m.size * 3 + 4000000)) finish("Not enough space on the card");

  if (!removeTree("/library.new")) finish("SD card not writable");
  static tar::Reader un;
  static CardSink sink;
  sink.topics = topics;
  un.begin(&sink);
  bool ok = download(base + "library.tar", m, [&](const uint8_t* d, int n) { return un.feed(d, n); });
  sink.f.close();
  if (!ok || un.state != tar::DONE) { removeTree("/library.new"); finish(un.state == tar::BAD ? un.error : "Failed. The old one is unchanged"); }

  uiBare("Library", "Putting it in place", false);
  if (topics[0]) {
    File f = SD.open("/library.new/topics.txt", FILE_WRITE);
    bool ok = f && f.print(topics) == strlen(topics);
    if (f) f.close();
    f = SD.open("/library.new/topics.txt");
    ok = ok && f && f.size() == strlen(topics) && f.readString() == topics;
    if (f) f.close();
    if (!ok) { removeTree("/library.new"); finish("SD card not writable"); }
  }
  if (File f = SD.open("/library.new/version.txt", FILE_WRITE)) { f.println(m.version); f.close(); }
  File v = SD.open("/library.new/version.txt");
  bool marked = v && (uint32_t)v.parseInt() == m.version;
  if (v) v.close();
  if (!marked) { removeTree("/library.new"); finish("SD card not writable"); }
  if (SD.exists("/library")) {   // only then is library.old a leftover
    if (!removeTree("/library.old") || !SD.rename("/library", "/library.old")) finish("SD card not writable");
  }
  if (!SD.rename("/library.new", "/library")) { SD.rename("/library.old", "/library"); finish("SD card not writable"); }
  removeTree("/library.old");
  int count = sink.kept - 1;
  fileSave("/libcount", &count, sizeof(count));   // for the home screen
  char s[40];
  snprintf(s, sizeof(s), checking ? "installed, %d guides" : "Library installed, %d guides", count);
  finish(s);
}
void fetchRun(bool lent) {   // a task of its own: checking signatures needs more stack than Arduino's loop has
  memory_lent = lent;
  if (xTaskCreatePinnedToCore(run, "fetch", 16384, NULL, 1, NULL, 1) != pdPASS) { memset(&rq, 0, sizeof(rq)); ESP.restart(); }
  vTaskDelete(NULL);   // this one's stack is wanted too
}
