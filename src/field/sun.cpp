#include "sun.h"
#include <math.h>

namespace sky {
static const double RAD = 0.017453292519943295;

Sun sun(uint32_t utc, double lat, double lon) {   // the "sunrise equation" (Meeus, low precision)
  double days = floor(utc / 86400.0 + lon / 360) - 10957;   // whole days since 1 Jan 2000, on the local solar date
  double noon = days + 0.0008 - lon / 360;                  // mean solar noon, days from J2000 (noon 1 Jan 2000)
  double M = fmod(357.5291 + 0.98560028 * noon, 360), m = M * RAD;
  double C = 1.9148 * sin(m) + 0.02 * sin(2 * m) + 0.0003 * sin(3 * m);
  double L = fmod(M + C + 180 + 102.9372, 360) * RAD;
  double transit = noon + 0.0053 * sin(m) - 0.0069 * sin(2 * L);
  double decl = asin(sin(L) * sin(23.4397 * RAD));
  double c = (sin(-0.833 * RAD) - sin(lat * RAD) * sin(decl)) / (cos(lat * RAD) * cos(decl));
  if (c < -1) return { NEVER_SETS, 0, 0 };
  if (c > 1) return { NEVER_RISES, 0, 0 };
  double half = acos(c) / RAD / 360, epoch = 946728000.0;   // 1 Jan 2000, 12:00 UTC
  return { NORMAL, (uint32_t)lround(epoch + (transit - half) * 86400), (uint32_t)lround(epoch + (transit + half) * 86400) };
}

Moon moon(uint32_t utc) {
  const double SYNODIC = 29.530588853;
  double age = fmod((utc - 947182440.0) / 86400, SYNODIC);   // new moon of 6 Jan 2000, 18:14 UTC
  if (age < 0) age += SYNODIC;
  int lit = (int)lround((1 - cos(age / SYNODIC * 360 * RAD)) * 50);
  static const char* const N[] = { "New moon", "Waxing crescent", "First quarter", "Waxing gibbous", "Full moon", "Waning gibbous", "Last quarter", "Waning crescent" };
  return { (float)age, lit, N[(int)(age / SYNODIC * 8 + 0.5) & 7] };
}
}  // namespace sky
