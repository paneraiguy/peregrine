#pragma once
// May the device replace its own firmware? Only with the flash laid out as our own image lays it out: two slots, both ours.
// A launcher lays it out differently and may keep somebody else's firmware there.
#include <stdint.h>

namespace slots {
struct App { uint32_t at, size; uint8_t subtype; };   // subtype: 0x10 = ota_0, 0x11 = ota_1, 0x00 factory, 0x20 test
constexpr uint32_t FIRST = 0x10000, SECOND = 0x340000, SIZE = 0x330000;   // default_8MB.csv
inline bool ours(const App* a, int n, uint32_t running) {
  if (n != 2 || (running != FIRST && running != SECOND)) return false;
  const App &x = a[0].at < a[1].at ? a[0] : a[1], &y = a[0].at < a[1].at ? a[1] : a[0];
  return x.at == FIRST && y.at == SECOND && x.size == SIZE && y.size == SIZE && x.subtype == 0x10 && y.subtype == 0x11;
}
struct Probation {   // true once the program has run for half a minute, then every 10 s for as long as it is asked
  bool started = false, asked = false;
  uint32_t since = 0, last = 0;
  bool due(uint32_t now) {
    if (!started) { started = true; since = now; return false; }
    if (asked ? now - last < 10000 : now - since < 30000) return false;
    asked = true;
    last = now;
    return true;
  }
};
}
