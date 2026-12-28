#include <SPIFFS.h>
#include <esp_heap_caps_init.h>
#include <esp_rom_crc.h>
#include <stddef.h>
#include <esp_partition.h>
#include <nvs.h>
#include "field_app.h"
#include "store.h"
#include "ui.h"

#define LAZY_SAVE_MILLIS  5000

Prefs prefs;
uint32_t msg_seq = 0;
uint32_t msg_added = 0;

static Msg msgs[MSG_LOG_SIZE];   // oldest first
static int msg_count = 0;
static uint32_t msgs_save_at = 0;
bool storeLend() { return heap_caps_add_region((intptr_t)msgs, (intptr_t)msgs + sizeof(msgs)) == ESP_OK; }

static bool readFile(const char* path, void* dest, size_t len) {
  File f = SPIFFS.open(path, "r");
  if (!f) return false;
  bool ok = f.read((uint8_t*)dest, len) == len;
  f.close();
  return ok;
}

// A reset, power loss or full flash during a save must never lose the previous file: write "<path>.tmp", check
// it, then swap it in. SPIFFS can't rename onto an existing file, so the old one goes first; recoverFile() finishes
// a swap that a reset interrupted.
static bool writeFile(const char* path, const void* src, size_t len) {
  char tmp[32];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  File f = SPIFFS.open(tmp, "w", true);
  if (!f) return false;
  bool ok = f.write((const uint8_t*)src, len) == len;
  f.close();
  // Small files only reach flash in close(), which doesn't say whether it worked: read it back before the old one goes
  if (ok) {
    File c = SPIFFS.open(tmp, "r");
    ok = c && c.size() == len;
    uint8_t b[64];
    for (size_t at = 0; ok && at < len;) {
      size_t n = min(len - at, sizeof(b));
      ok = c.read(b, n) == n && !memcmp(b, (const uint8_t*)src + at, n);
      at += n;
    }
    if (c) c.close();
  }
  if (!ok) {   // e.g. flash full: keep the old file
    SPIFFS.remove(tmp);
    return false;
  }
  SPIFFS.remove(path);
  return SPIFFS.rename(tmp, path);
}

static void recoverFile(const char* path) {
  char tmp[32];
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  if (!SPIFFS.exists(tmp)) return;
  if (SPIFFS.exists(path)) SPIFFS.remove(tmp);   // stopped while writing the temp file: the old file is intact
  else SPIFFS.rename(tmp, path);                  // stopped after removing the old file: the temp file is complete
}

bool fileSave(const char* path, const void* src, size_t len) { return writeFile(path, src, len); }
bool fileLoad(const char* path, void* dest, size_t len) {
  recoverFile(path);
  File f = SPIFFS.open(path, "r");
  bool ok = f && f.size() == len;
  if (f) f.close();
  return ok && readFile(path, dest, len);
}

// ---- prefs ----

void prefsDefaults() {
  memset(&prefs, 0, sizeof(prefs));
  prefs.version = PREFS_VERSION;
  prefs.region = REGION_CUSTOM;
  prefs.path_hash_size = 1;
  prefs.freq = LORA_FREQ;
  prefs.bw = LORA_BW;
  prefs.sf = LORA_SF;
  prefs.cr = LORA_CR;
  prefs.tx_power = LORA_TX_POWER;
  prefs.brightness = 2;
  prefs.screen_off = 1;
  prefs.beep = 1;
  prefs.auto_add = (1 << ADV_TYPE_CHAT) | (1 << ADV_TYPE_REPEATER);
  prefs.overwrite = 1;
  prefs.share_pos = 1;
}

// Own file name, length and checksum: settings left in storage by another firmware, or damaged ones, must never pass for
// ours. Without good settings the device starts at the set-up, where nothing is transmitted.
#define PREFS_FILE "/peregrine.set"
struct PrefsFile { uint32_t crc; uint16_t len; uint16_t magic; Prefs p; };
#define PREFS_MAGIC 0x4846
#define PREFS_HEAD  offsetof(PrefsFile, p)

bool prefsRead(Prefs& out) {   // fields newer than the file keep what `out` holds
  static PrefsFile f;
  File h = SPIFFS.open(PREFS_FILE, "r");
  if (!h) return false;
  size_t n = h.read((uint8_t*)&f, sizeof(f)), size = h.size();
  h.close();
  if (n < PREFS_HEAD || f.magic != PREFS_MAGIC || f.len > sizeof(Prefs) || size != PREFS_HEAD + f.len || n != size) return false;
  if (f.len <= offsetof(Prefs, radio_off)) return false;   // says nothing about the radio: ask again, never assume it may transmit
  if (esp_rom_crc32_le(0, (const uint8_t*)&f.p, f.len) != f.crc || f.p.version != PREFS_VERSION) return false;
  if (f.p.radio_off > 1 || f.p.onboarded > 1) return false;
  memcpy(&out, &f.p, f.len);
  return true;
}

void prefsLoad() {
  prefsDefaults();
  recoverFile(PREFS_FILE);
  if (!prefsRead(prefs)) prefsDefaults();
}

bool prefsSave() {
  static PrefsFile f;
  f.p = prefs;
  f.len = sizeof(Prefs);
  f.magic = PREFS_MAGIC;
  f.crc = esp_rom_crc32_le(0, (const uint8_t*)&f.p, sizeof(Prefs));
  bool ok = writeFile(PREFS_FILE, &f, sizeof(f));
  if (!ok) Serial.println("prefs save failed");
  return ok;
}

// ---- quick replies ----

char quick[QUICK_COUNT][QUICK_LEN];
static const char* QUICK_DEFAULTS[QUICK_COUNT] = {
  "OK", "Yes", "No", "Thanks!", "On my way", "Running late", "Where are you?", "All good here"
};

int quickCount() {
  int n = 0;
  while (n < QUICK_COUNT && quick[n][0]) n++;
  return n;
}

void quickLoad() {
  recoverFile("/quick");
  if (readFile("/quick", quick, sizeof(quick))) {
    for (int i = 0; i < QUICK_COUNT; i++) quick[i][QUICK_LEN - 1] = 0;
    return;
  }
  memset(quick, 0, sizeof(quick));
  for (int i = 0; i < QUICK_COUNT; i++) StrHelper::strncpy(quick[i], QUICK_DEFAULTS[i], QUICK_LEN);
}

void quickSave() {
  int n = 0;   // pack: drop the gaps left by removed replies
  for (int i = 0; i < QUICK_COUNT; i++) {
    if (!quick[i][0]) continue;
    if (i != n) memcpy(quick[n], quick[i], QUICK_LEN);
    n++;
  }
  for (int i = n; i < QUICK_COUNT; i++) memset(quick[i], 0, QUICK_LEN);
  if (!writeFile("/quick", quick, sizeof(quick))) Serial.println("quick save failed");
}

// ---- rooms ----

static RoomRec rooms[ROOM_COUNT];

static int roomFind(const uint8_t key[]) {
  for (int i = 0; i < ROOM_COUNT; i++) if (memcmp(rooms[i].key, key, sizeof(rooms[i].key)) == 0) return i;
  return -1;
}

static void roomsWrite() {
  if (!writeFile("/rooms", rooms, sizeof(rooms))) Serial.println("rooms save failed");
}

static void roomDrop(int i) {
  memmove(&rooms[i], &rooms[i + 1], (ROOM_COUNT - 1 - i) * sizeof(RoomRec));
  memset(&rooms[ROOM_COUNT - 1], 0, sizeof(RoomRec));
}

void roomsLoad() {
  recoverFile("/rooms");
  if (!readFile("/rooms", rooms, sizeof(rooms))) memset(rooms, 0, sizeof(rooms));
  for (int i = 0; i < ROOM_COUNT; i++) rooms[i].pass[ROOM_PASS_LEN - 1] = 0;
}

const char* roomPass(const uint8_t key[]) {
  int i = roomFind(key);
  return i < 0 ? NULL : rooms[i].pass;
}

void roomSave(const uint8_t key[], const char* pass) {
  int i = roomFind(key);
  if (i >= 0 && strcmp(rooms[i].pass, pass) == 0) return;
  if (i < 0) {
    static const uint8_t FREE[6] = {};
    i = roomFind(FREE);
    if (i < 0) { roomDrop(0); i = ROOM_COUNT - 1; }
  }
  memcpy(rooms[i].key, key, sizeof(rooms[i].key));
  StrHelper::strncpy(rooms[i].pass, pass, ROOM_PASS_LEN);
  roomsWrite();
}

void roomForget(const uint8_t key[]) {
  int i = roomFind(key);
  if (i < 0) return;
  roomDrop(i);
  roomsWrite();
}

// ---- contacts ----

struct ContactRec {   // on-flash form of ContactInfo (minus the cached shared secret)
  uint8_t  pub_key[PUB_KEY_SIZE];
  char     name[32];
  uint8_t  type, flags, out_path_len;
  uint8_t  out_path[MAX_PATH_SIZE];
  uint32_t last_advert_timestamp, lastmod;
  int32_t  gps_lat, gps_lon;
};

bool contactsLoad(BaseChatMesh& mesh) {
  File f = SPIFFS.open("/contacts", "r");
  if (!f) return false;
  ContactRec r;
  while (f.read((uint8_t*)&r, sizeof(r)) == sizeof(r)) {
    ContactInfo c;
    memset(&c, 0, sizeof(c));
    c.id = mesh::Identity(r.pub_key);
    memcpy(c.name, r.name, sizeof(c.name));
    c.type = r.type;
    c.flags = r.flags;
    c.out_path_len = r.out_path_len;
    memcpy(c.out_path, r.out_path, sizeof(c.out_path));
    c.last_advert_timestamp = r.last_advert_timestamp;
    c.lastmod = r.lastmod;
    c.gps_lat = r.gps_lat;
    c.gps_lon = r.gps_lon;
    if (!mesh.addContact(c)) break;
  }
  f.close();
  return true;
}

// ---- channels ----

bool channelsLoad(BaseChatMesh& mesh) {
  ChannelDetails chs[8];   // pre-v0.3 /channels: always 8 records (the limit then), whatever it is now
  if (!readFile("/channels", chs, sizeof(chs))) return false;
  for (int i = 0; i < 8; i++) mesh.setChannel(i, chs[i]);
  return true;
}

// ---- message log ----

int msgCount() { return msg_count; }

Msg* msgAt(int i) { return &msgs[i]; }

static void msgRemove(int i) {
  memmove(&msgs[i], &msgs[i + 1], (msg_count - i - 1) * sizeof(Msg));
  msg_count--;
}

Msg* msgAdd() {
  if (msg_count == MSG_LOG_SIZE) {
    // evict the oldest message of the conversation with the most messages,
    // so a busy Public channel can't push out a quiet DM thread
    int victim = 0, most = 0;
    for (int i = 0; i < msg_count; i++) {
      int n = 0;
      for (int j = i; j < msg_count; j++) n += memcmp(msgs[j].conv, msgs[i].conv, CONV_ID_LEN) == 0;
      if (n > most) { most = n; victim = i; }
    }
    msgRemove(victim);
  }
  Msg* m = &msgs[msg_count++];
  memset(m, 0, sizeof(*m));
  msg_seq++;
  msg_added++;
  msgsChanged();
  return m;
}

void msgsChanged() { msgs_save_at = (millis() + LAZY_SAVE_MILLIS) | 1; }   // 0 = nothing to save

void msgsShift(uint32_t since, int32_t by) {   // the clock is set for the first time: those that came in since start-up move with it
  for (int i = 0; i < msg_count; i++) if (msgs[i].ts >= since && msgs[i].ts < since + 90 * 86400) msgs[i].ts += by;
  msgsChanged();
  msg_seq++;
}

void msgsDeleteConv(const uint8_t conv[]) {
  for (int i = msg_count - 1; i >= 0; i--) {
    if (memcmp(msgs[i].conv, conv, CONV_ID_LEN) == 0) msgRemove(i);
  }
  msg_seq++;
  msgsChanged();
}

void msgsLoad() {
  recoverFile("/msgs");
  File f = SPIFFS.open("/msgs", "r");
  if (!f) return;
  while (msg_count < MSG_LOG_SIZE && f.read((uint8_t*)&msgs[msg_count], sizeof(Msg)) == sizeof(Msg)) {
    Msg& m = msgs[msg_count++];
    if (m.status == ST_SENDING) m.status = ST_FAILED;   // retries don't survive a reboot
  }
  f.close();
}

static void msgsSave() {
  if (!writeFile("/msgs", msgs, msg_count * sizeof(Msg))) Serial.println("msgs save failed");
}

// ---- housekeeping ----

void storeLoop() {
  uint32_t now = millis();
  if (msgs_save_at && (int32_t)(now - msgs_save_at) >= 0) {
    msgs_save_at = 0;
    msgsSave();
  }
}

void storeFlush() {
  if (!msgs_save_at) return;
  msgs_save_at = 0;
  msgsSave();
}

bool storeErase() {
  bool card = fieldWipe();
  bool ok = SPIFFS.format() || SPIFFS.format();
  if (ok) lockWiped();
  if (!card) {
    uiBare("SD card or phone link", "NOT cleared. Check the card", true);   // now, and again after the restart
    uint8_t b = 1;
    if (ok) fileSave("/unwiped", &b, 1);
    delay(5000);
  }
  return ok;
}
bool cardNotWiped() {   // until the first page after it was answered
  uint8_t b;
  return fileLoad("/unwiped", &b, 1);
}
void cardNoted() { SPIFFS.remove("/unwiped"); }
void storeWipe() {
  uiBare("Erasing", "Keep it on", false);
  if (!storeErase()) { uiBare("NOT ERASED", "The storage doesn't answer", true); delay(6000); }
  ESP.restart();
}
// Kept apart from the storage they are about (NVS): that it was ours, and that a PIN was set.
// 1 = yes, 0 = no. The other two are not the same as no: never noted, and can't be read (-1)
static const int NEVER_NOTED = 2;
static int markRead(const char* key) {
  nvs_handle_t h;
  uint8_t v = 0;
  esp_err_t e = nvs_open("peregrine", NVS_READONLY, &h);
  if (e == ESP_ERR_NVS_NOT_FOUND) return NEVER_NOTED;
  if (e != ESP_OK) return -1;
  e = nvs_get_u8(h, key, &v);
  nvs_close(h);
  return e == ESP_OK ? v != 0 : e == ESP_ERR_NVS_NOT_FOUND ? NEVER_NOTED : -1;
}
static bool markSet(const char* key, bool on) {
  for (int i = 0; i < 3; i++) {
    nvs_handle_t h;
    if (nvs_open("peregrine", NVS_READWRITE, &h) != ESP_OK) continue;
    bool ok = nvs_set_u8(h, key, on) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (ok && markRead(key) == on) return true;
  }
  return false;
}
int pinMarked() { int m = markRead("pin"); return m == 0 || m == 1 ? m : -1; }
bool pinMark(bool on) { return markRead("pin") == on || markSet("pin", on); }

static bool storageBlank() {
  const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
  static uint32_t b[256];
  for (uint32_t at = 0; p && at < p->size; at += sizeof(b)) {
    if (esp_partition_read(p, at, b, sizeof(b)) != ESP_OK) return false;
    for (uint32_t w : b) if (w != 0xFFFFFFFF) return false;
  }
  return p != NULL;
}
// Storage that can't be read. Empty: it is set up. Anything else is only erased when the owner says so: it may be another
// firmware's, or ours with a PIN and messages in it, and then a restart may help.
void storageMount() {
  int ours = markRead("used");
  if (ours == NEVER_NOTED) ours = 0;
  if (!SPIFFS.begin(false)) {
    if (!storageBlank()) {
      if (!ours) while (!uiYes("Set up the storage?", "Erases what is there. Enter")) { }
      else while (!(uiYes("Storage can't be read", "Restart it. Or Enter: erase") && uiYes("Erase it all?", "Settings, messages. Enter: yes"))) { }
    }
    uiBare("Setting up", "It takes a minute. Keep it on", false);
    while (!SPIFFS.begin(true)) { uiBare("Storage is broken", "Trying again", true); delay(5000); }
    lockWiped();
  }
  if (ours != 1) markSet("used", true);   // or at the next start-up
}
// The phone app's own factory reset (linker --wrap): ours, so it also clears the card and the pairings, and leaves a launcher alone
extern "C" bool __wrap__ZN9DataStore16formatFileSystemEv(void*) { return storeErase(); }
