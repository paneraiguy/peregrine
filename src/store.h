#pragma once
// Persistent state of the device UI: its prefs and the message log. Contacts, channels and node settings belong to
// MeshCore's companion engine (DataStore: /contacts3, /channels2, /prefs.json). Flash FS = SPIFFS.

#include <Arduino.h>
#include <helpers/BaseChatMesh.h>

#define PREFS_VERSION   1
#define REGION_CUSTOM   0xFF

struct Prefs {
  uint8_t version;
  uint8_t onboarded;        // 0 = never transmit, show onboarding
  uint8_t region;           // index into PRESETS, or REGION_CUSTOM (label only; values are in NodePrefs)
  // name and radio settings live in NodePrefs (shared with the app) since v0.3; these are only read to migrate
  uint8_t path_hash_size;   // 1..3
  char    name[32];
  float   freq, bw;
  uint8_t sf, cr;
  int8_t  tx_power;
  uint8_t brightness;       // index into BRIGHTNESS_LEVELS
  uint8_t screen_off;       // index into SCREEN_OFF_SECS
  uint8_t beep;
  int8_t  tz_hours;
  uint8_t reserved;         // v1 files end here (this byte was struct padding, so it may hold 0)
  // fields below were added after v1: older (shorter) files simply keep the defaults
  uint8_t auto_add;         // (migration only) bit (1 << ADV_TYPE_*) = auto-add that node type
  uint8_t overwrite;        // (migration only) contacts full: replace the oldest non-favourite
  uint8_t ble_off;          // 1 = Bluetooth (phone app link) disabled
  uint8_t theme;            // index into THEMES (colour scheme), 0 = amber
  uint8_t test_tab;         // 1 = show the 6 TST tab (packets, stats, RSSI)
  uint8_t gps;              // 1 = set the clock from the GPS
  uint8_t night;            // 1 = red screen, to keep your night vision
  uint8_t saver;            // 1 = light sleep while the screen and Bluetooth are off
  uint8_t checkin_every;    // index into CHECKIN_HOURS
  uint8_t share_pos;        // 1 = "I'm OK" carries the position (private groups only)
  uint8_t group[7];         // conversation id of the check-in channel, [0] = 0: none
  uint8_t radio_off;        // 1 = the mesh radio sleeps and nothing is ever sent (no antenna, flights); read at boot
  uint8_t batt_pct;         // 1 = the battery in figures on the home screen
  uint8_t lib_region;       // library::Region: whose guides are shown, 0 = all
};

extern Prefs prefs;
bool storeLend();            // only while fetch.cpp runs alone: gives the message log's memory to the heap. There is no way back but a restart
void prefsDefaults();
void prefsLoad();
bool prefsRead(Prefs& out);   // what is stored now; false = nothing valid
bool prefsSave();   // false = not stored: the old settings come back at the next start
bool fileSave(const char* path, const void* src, size_t len);   // on flash, safe against a reset half way
bool fileLoad(const char* path, void* dest, size_t len);        // false and dest untouched unless the size matches

// ---- quick replies (/quick: QUICK_COUNT x QUICK_LEN raw chars, frozen layout; absent = defaults) ----

#define QUICK_COUNT 8
#define QUICK_LEN   48        // incl. the terminating 0
extern char quick[QUICK_COUNT][QUICK_LEN];   // used ones packed at the front, the rest empty
int  quickCount();
void quickLoad();
void quickSave();             // packs, then saves

// ---- room servers we logged in to (/rooms: ROOM_COUNT raw RoomRec, frozen layout; oldest first, key 0 = free) ----

#define ROOM_COUNT     16
#define ROOM_PASS_LEN  16     // MeshCore's limit of 15 + the terminating 0
struct RoomRec { uint8_t key[6]; char pass[ROOM_PASS_LEN]; };   // key = public key prefix
void roomsLoad();
const char* roomPass(const uint8_t key[]);                   // NULL = never logged in ("" is a valid password)
void roomSave(const uint8_t key[], const char* pass);        // when full, forgets the oldest
void roomForget(const uint8_t key[]);

// pre-v0.3 contact / channel files, read once to migrate into the companion engine; false if absent
bool contactsLoad(BaseChatMesh& mesh);
bool channelsLoad(BaseChatMesh& mesh);

// ---- message log (one list for all conversations; when full, the busiest conversation loses its oldest) ----

#define MSG_LOG_SIZE  96
#define CONV_ID_LEN   7       // [0] = CONV_*, [1..6] = contact pubkey prefix / channel secret prefix
enum { CONV_CHANNEL = 1, CONV_DM = 2 };
enum { ST_RECV = 0, ST_SENDING, ST_SENT, ST_ACKED, ST_FAILED };

struct Msg {
  uint32_t ts;          // our clock, for display
  uint32_t sender_ts;   // timestamp in the packet (kept across DM retries)
  uint32_t ack;         // expected ACK crc (outgoing DM). Incoming room post: its author's public key prefix
  uint32_t deadline;    // millis() when the current DM attempt times out
  uint8_t  conv[CONV_ID_LEN];
  uint8_t  out;         // 1 = sent by us
  uint8_t  status;      // ST_*
  uint8_t  attempt;      // outgoing DM: retry number. Outgoing channel msg: repeaters heard re-sending it
  uint8_t  unread;
  char     text[MAX_TEXT_LEN + 1];   // channel msgs keep MeshCore's "sender: text" form
};

void msgsShift(uint32_t since, int32_t by);
extern uint32_t msg_seq;    // bumps on any message change (UI redraws)
extern uint32_t msg_added;  // bumps on every new message (UI notifies)
int  msgCount();
Msg* msgAt(int i);          // 0 = oldest
Msg* msgAdd();              // evicts when full
void msgsDeleteConv(const uint8_t conv[]);
void msgsChanged();         // schedule a lazy save
void msgsLoad();

void storeLoop();           // performs lazy saves
void storeFlush();          // saves anything pending now (before power off)
void storeWipe();           // factory reset
void storageMount();         // at start-up, once the screen works
int pinMarked();            // 1 a PIN was set, 0 there is none, -1 nobody can tell
bool pinMark(bool on);
void cardNoted();
bool cardNotWiped();        // the last one could not clear the SD card
