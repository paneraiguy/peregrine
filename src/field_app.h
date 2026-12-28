#pragma once
// The services behind Check-in, Trail, Library, Stores, Tools and the lock. Screens: ui_field.cpp. Pure logic: field/.
#include <Arduino.h>
#include <FS.h>
#include "hall/hall_gfx.h"
#include "field/checkin.h"
#include "field/library.h"
#include "field/stores.h"
#include "field/trail.h"

void fieldBegin();   // after the mesh and its files are loaded
void fieldLoop();
void trackSave();
bool trackUnsaved();   // after fieldFlush(): points of the trail that the card did not take
extern uint32_t kit_skip;   // things on the suggested list that aren't needed here, one bit each
void kitSave();
void fieldFlush();   // before power off
bool fieldWipe();    // false if any of it may be left. Clears tracks, stores and coverage logs on the SD card, phone pairings (storeWipe formats the rest)
void fieldClockSet(uint32_t was, uint32_t now);   // the clock was set or corrected
void fieldChannelLeft(const uint8_t conv[]);
uint32_t gpsAgeSecs();                            // since the last fix, by uptime; UINT32_MAX = none

// ---- SD card, shared by the map, library, tracks and coverage log ----
bool sdOpen();       // counts users; mounts for the first
void sdClose();

// ---- check-in ----
extern checkin::Roster roster;
extern checkin::Stamp own_checkin;       // t = 0: never, or not known (own_ever)
extern bool own_ever;
constexpr uint32_t CHECKIN_HOURS[] = { 0, 1, 3, 6, 12, 24 };
uint32_t checkinEvery();                 // seconds, 0 = off
uint32_t overdueEvery();                 // the same, but 0 while the clock is unset: then nobody can be called late or on time
void rosterRemove(int i);
int  groupIndex();                       // channel used, -1 = none chosen yet
bool groupPrivate();                     // positions are only ever sent to a channel with its own key
void groupSet(int channel);
bool checkinSend(checkin::Kind kind, const char* note = "", const geo::Pos* at = NULL);
bool helpStart();                        // false: the first try could not be sent, it keeps trying
bool helpUnsaved();                      // storage failed: a restart would not know
bool helpCancel();                       // stops, and tells the group; false: they were not told
bool helpFailed();                       // the last try could not be sent
bool helpActive();
uint32_t helpNextSecs();
bool helpNote(const char* note);         // sends again with it
int  ownHeardBy();                       // repeaters heard passing on our last check-in; -1 = nothing sent since start-up
void fieldOnChannelText(const uint8_t conv[], const char* sender, const char* text);

// ---- trail ----
extern trail::Track track;
extern trail::Places places;
extern trail::Heading heading;
extern uint32_t heading_ms;   // when it was last certain
extern bool recording;
extern char track_note[32];              // where it is being saved, or why not
void trackStart();
void trackStop();
bool herePos(geo::Pos& p);               // the latest fix, whatever its age
bool placesSave();

// ---- stores ----
extern stores::List larder;
extern stores::Plan plan;
void storesSave();
extern char own_note[40];                // what to tell about the last ownListLoad(), or ""
int  ownListLoad();                      // /mylist.csv into own_list: how many things
void ownListFree();
extern stores::Need* own_list;
int  storesImport();                     // /stores.csv on the card: items added, -1 = no file
bool storesExport();

// ---- library ----
constexpr int LIB_RESULTS = 80;
extern uint16_t lib_result[LIB_RESULTS];   // offsets of index rows
extern int lib_nresults, lib_count;
bool libOpen();                          // loads the index (up to 24 KB) while the app is in use
void libClose();
void libCategory(int category);          // fills lib_result, in the file's order (most urgent first)
void libSearch(const char* query);       // best match first
int  libCategoryCount(int category);
extern int lib_away;                     // all guides that the choice of country hides
extern int lib_hidden;                   // matches of the last search or topic that the choice of country hides
void libRegion();                        // after prefs.lib_region changed: counts again
bool libEntry(int result, library::Entry& e);
extern char* lib_text;
extern library::Line* lib_lines;
extern int lib_nlines;
bool libRead(int result);
void libUnread();

// ---- map ----
struct MapInfo { bool ok, low; int minz, maxz; double w, s, e, n; };   // of all maps on the card; the box is the first one's. low: not enough memory for them
extern MapInfo map_info;
bool mapOpen();                          // false = no maps on the card
void mapClose();
void mapStrip(hall::Gfx& g, geo::Px corner, int zoom);   // draws the tiles behind one strip

// ---- timers: ring while the device is on, locked or not ----
#include "field/tools.h"
extern tools::Timer timers[tools::TIMERS];
bool timerSet(const char* name, uint32_t seconds);   // false = all in use
void timerStop(int i);
int  timerNext();                        // the running one that ends first, -1 = none
int  timerRinging();                     // the one that is ringing, -1 = none
void timerMissed();   // says which one was stopped while locked
void timerQuiet(bool seen);                       // stops the sound; the timer is done

// ---- motion sensor: on only while a tool needs it ----
bool motionOn();                         // false = there is none
void motionOff();
bool motionRead(float g[3]);
enum Guard : uint8_t { G_OFF, G_COUNTDOWN, G_WATCHING, G_ALARM };
extern Guard guard;
extern bool guard_tell;                  // also tell the group
void guardArm();
void guardOff();
int  guardSecs();                        // until it starts watching

// ---- logbook: /logbook.csv on the SD card ----
bool logAdd(const char* text);
constexpr int LOG_SHOWN = 40;
int  logRead(char* buf, int size, const char* line[LOG_SHOWN]);   // newest first: "2026-12-28 14:05,TQ 3001 8034,text"

void channelKeyMake(uint8_t out[16]);    // a new secret
void entropySeed();                      // first thing at start-up
void entropyBytes(uint8_t* out, size_t n);
void entropyStir();                      // at every key press: when a person presses is hard to guess
bool groupSay(const char* text);         // plain words to the group channel
int  groupLimit();                       // how long they may be

// ---- lock ----
enum LockTry { LOCK_WRONG, LOCK_OPEN, LOCK_WIPE };
bool lockSet();                          // a PIN exists
int  lockLen();
bool lockSave(const char* pin, const char* wipe);   // NULL pin = remove the lock; NULL wipe = no wipe code. False = storage trouble: after a restart it may be the old PIN or the new one, never neither. Drops the saved Wi-Fi
void lockWiped();                        // the storage was erased, and the PIN with it
bool lockLost();                         // ... and it did exist: stays locked
bool lockDamaged();                      // there was a lock, but it can't be read any more
LockTry lockTry(const char* pin);
uint32_t lockWaitSecs();                 // after wrong tries
void lockClosed();                       // the screen locks: forgets what the PIN opened

// ---- one remembered Wi-Fi network, only if asked. In flash, never on the SD card; sealed with the PIN if there is one ----
struct SavedWifi { char ssid[33], pass[64]; };
bool wifiLoad(SavedWifi& out);           // false = none, or sealed with a PIN that hasn't been typed
bool wifiSave(const SavedWifi& w);
bool wifiSaved();
bool wifiForget();

// ---- low power ----
bool napIfIdle();                        // light sleep until the radio, a key or a second passes; true if it slept
void napHold();                          // something is about to be sent: stay awake
