#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "checkin.h"
#include "geo.h"
#define CONV_ID_LEN 7
static uint32_t now_ms; static uint32_t millis() { return now_ms; }
struct { uint8_t group[CONV_ID_LEN]; } prefs;
struct { double lat, lon; uint32_t at; } gps_pos;
static uint32_t gps_pos_ms; static uint32_t gpsAgeSecs() { return gps_pos.at ? (now_ms - gps_pos_ms) / 1000 : UINT32_MAX; }
static bool radio_ok = true, air = true, priv = true, disk_ok = true; static int gps_asked;
static int groupIndex() { return prefs.group[0] ? 1 : -1; } static bool groupPrivate() { return priv; } static void gpsRequest() { gps_asked++; }
struct Sent { uint32_t ms; checkin::Kind kind; uint32_t age; std::string note; }; static std::vector<Sent> sent;
static bool checkinSend(checkin::Kind k, const char* note = "", const geo::Pos* = nullptr) { if (!air || !radio_ok) return false; sent.push_back({ now_ms, k, gpsAgeSecs(), note }); return true; }
static std::map<std::string, std::string> disk; static int writes;
static bool fileSave(const char* p, const void* s, size_t n) { writes++; if (!disk_ok) return false; disk[p] = std::string((const char*)s, n); return true; }
static bool fileLoad(const char* p, void* d, size_t n) { if (!disk.count(p) || disk[p].size() != n) return false; memcpy(d, disk[p].data(), n); return true; }
struct { void remove(const char* p) { disk.erase(p); } } SPIFFS;
struct StrHelper { static void strncpy(char* d, const char* s, size_t n) { snprintf(d, n, "%s", s); } };
