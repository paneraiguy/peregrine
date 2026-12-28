#pragma once
// The sums behind the tools. No hardware headers: tests/field runs them on a computer.
#include <stdint.h>
#include "geo.h"

namespace tools {
// Ordnance Survey grid reference, "TQ 3001 8034" (10 m squares). False outside the grid. From GPS (WGS84) by a Helmert shift:
// good to about 5 m in Britain. Ireland has a grid of its own: not this one.
bool osGrid(geo::Pos p, char* out, int size);
void osGridEN(double la, double lo, double& e, double& n);   // OSGB36 degrees to metres

struct Timer { char name[20]; uint32_t length_s, end; bool on, fresh, guess, rung; };   // end: by our clock. fresh: set since start-up. guess: that clock was not set. rung: over, and answered
constexpr int TIMERS = 6;
inline int32_t left(const Timer& t, uint32_t now) { return (int32_t)(t.end - now); }
bool parseSpan(const char* s, uint32_t& seconds);            // "10" minutes, "1:30" h:min, "45s", "2h", "8 min"; 1 s to 7 days
void fmtSpan(char* out, int size, int32_t s);                // "1:05:09", "4:03", "-0:12"

struct Return { int32_t need_s, spare_s; bool ok; };         // spare: light left after walking there. ok: at least half an hour of it
Return wayBack(double metres, bool along_trail, double kmh, int32_t light_s);   // as the crow flies: 1.4 times that is walked

inline double lightningKm(uint32_t ms) { return ms * 0.000343; }          // sound at 20 C, 343 m a second
double tilt(const float a[3], const float zero[3]);          // degrees between two readings of gravity
bool moved(const float a[3], const float rest[3]);           // a push or a turn: over 0.12 g, or over 6 degrees
double solarTilt(double lat, uint32_t utc);                  // best fixed tilt from flat for today's noon sun: up to 90 facing south, down to -90 facing north
struct Power { double wh, hours; };
Power battery(double ah, double volts, int usable_pct, double watts);

void unquote(char* line);                                    // a logbook line, "time,place,note": takes the quotes off the note, in place
struct Report { char what[41], where[41], hazards[41], hurt[21], need[41]; };
constexpr int REPORT_PARTS = 6;
// As plain messages of at most `limit` bytes each: "REPORT 1/2 14:05 ...". Returns how many, 0 = nothing in it.
int report(const Report& r, const char* clock, const char* place, int limit, char out[REPORT_PARTS][161]);
}
