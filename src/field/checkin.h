#pragma once
// Check-ins over an ordinary mesh channel. The messages are plain words, so anyone in the group can read them in any
// MeshCore app; this firmware also understands them and keeps a roster.
//   I'M OK | geo:51.88900,0.90400 | 84%
//   NEED HELP | geo:51.88900,0.90400 | 84% | broken ankle
//   NEED HELP | geo:51.88900,0.90400 | position 40 min old | 84%
//   ROLL CALL
//   MEET AT | geo:51.88900,0.90400 | Church
#include <stdint.h>
#include "geo.h"

namespace checkin {

enum Kind : uint8_t { NONE, OK, HELP, ROLL_CALL, MEET };
struct Report { Kind kind; bool has_pos; geo::Pos pos; int8_t batt; char note[32]; uint8_t pos_age; };   // batt -1 = not given. pos_age: minutes, when it was sent

void encode(char* out, int size, const Report& r);
bool decode(const char* text, Report& r);   // false: an ordinary message

constexpr int PEOPLE = 16;
// When something happened, by our clock. fresh: noted since start-up, so it moves along when the clock is corrected.
// guess: noted while the clock was unset. t = 0: the time is unknown (a guess that was saved, then a restart).
struct Stamp {
  uint32_t t; uint8_t fresh, guess;
  void set(uint32_t now, bool clock_set) { t = now; fresh = 1; guess = !clock_set; }
  void clock(uint32_t was, uint32_t now) {   // the clock went from was to now
    if (t && fresh) { t = now - (was > t ? was - t : 0); guess = 0; } else if (t > now) t = now;
  }
  void loaded() { if (guess) t = 0; fresh = guess = 0; }
};
struct Person { char name[32]; Report last; Stamp at, pos_at; uint8_t alerted; };   // plain data, saved as is
struct Roster {
  Person p[PEOPLE];
  int count() const;
  Person* find(const char* name);
  // Returns the person. A full roster gives up whoever was heard longest ago, never someone who needs help.
  Person* note(const char* name, const Report& r, uint32_t now, bool clock_set = true);
  void clock(uint32_t was, uint32_t now);    // the clock was set or corrected
  void loaded();                             // after reading it back from flash
  bool overdue(const Person& q, uint32_t now, uint32_t every_s) const;   // a quarter of the interval's grace
  int helpCount() const;
  int overdueCount(uint32_t now, uint32_t every_s) const;
  void remove(int i);
  void sort(uint32_t now, uint32_t every_s);   // help first, then overdue, then most recent
};

}  // namespace checkin
