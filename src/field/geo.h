#pragma once
// Positions, distances and map maths. No hardware headers: tests/field runs it on a computer.
#include <math.h>
#include <stdint.h>
#include <stdio.h>

namespace geo {

struct Pos { int32_t lat, lon; };   // degrees x 1e7
inline Pos pos(double lat, double lon) { return { (int32_t)lround(lat * 1e7), (int32_t)lround(lon * 1e7) }; }
inline double lat(Pos p) { return p.lat / 1e7; }
inline double lon(Pos p) { return p.lon / 1e7; }
inline bool valid(double la, double lo) { return la >= -90 && la <= 90 && lo >= -180 && lo <= 180; }   // false for NaN too

constexpr double RAD = 0.017453292519943295;

inline double distM(Pos a, Pos b) {   // great circle
  double p1 = lat(a) * RAD, p2 = lat(b) * RAD, dl = (lon(b) - lon(a)) * RAD;
  double s = sin((p2 - p1) / 2), t = sin(dl / 2), h = s * s + cos(p1) * cos(p2) * t * t;
  return 12742000.0 * asin(sqrt(h > 1 ? 1 : h));
}

inline double bearing(Pos a, Pos b) {   // degrees true, 0..360
  double p1 = lat(a) * RAD, p2 = lat(b) * RAD, dl = (lon(b) - lon(a)) * RAD;
  double d = atan2(sin(dl) * cos(p2), cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl)) / RAD;
  return d < 0 ? d + 360 : d;
}

inline const char* compass(double deg) {
  static const char* const N[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
  return N[(int)floor(deg / 45 + 0.5) & 7];
}

inline void fmtDist(char* out, int size, double m) {
  if (m < 1000) snprintf(out, size, "%d m", (int)(m + 0.5));
  else if (m < 100000) snprintf(out, size, "%.1f km", m / 1000);
  else snprintf(out, size, "%d km", (int)(m / 1000 + 0.5));
}

// Web Mercator pixels at a zoom level, 256 px tiles. Latitudes beyond the projection are clamped.
struct Px { int32_t x, y; };
inline Px project(Pos p, int zoom) {
  double la = lat(p), n = 256.0 * (1 << zoom);
  la = la > 85.0511 ? 85.0511 : la < -85.0511 ? -85.0511 : la;
  double s = sin(la * RAD);
  double x = (lon(p) + 180) / 360 * n, y = (0.5 - log((1 + s) / (1 - s)) / 12.566370614359172) * n;
  return { (int32_t)floor(x), (int32_t)floor(y) };
}
inline double metresPerPixel(double la, int zoom) { return 156543.03392 * cos(la * RAD) / (1 << zoom); }

}  // namespace geo
