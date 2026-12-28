#pragma once
// Sunrise, sunset and the moon, worked out on the device. Good to a couple of minutes away from the poles.
#include <stdint.h>

namespace sky {
enum SunState { NORMAL, NEVER_SETS, NEVER_RISES };
struct Sun { SunState state; uint32_t rise, set; };   // UTC epoch seconds, for the local day around `utc`
Sun sun(uint32_t utc, double lat, double lon);
struct Moon { float age; int lit; const char* name; };   // days since new moon, percent lit
Moon moon(uint32_t utc);
}  // namespace sky
