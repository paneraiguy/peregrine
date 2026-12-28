#include <initializer_list>
#include "tools.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sun.h"

namespace tools {

void osGridEN(double la, double lo, double& e, double& n) {   // Ordnance Survey, "A guide to coordinate systems in Great Britain", annexe C
  const double a = 6377563.396, b = 6356256.909, F0 = 0.9996012717, p0 = 49 * geo::RAD, l0 = -2 * geo::RAD, N0 = -100000, E0 = 400000;
  const double e2 = 1 - b * b / (a * a), k = (a - b) / (a + b), k2 = k * k, k3 = k2 * k;
  const double p = la * geo::RAD, l = lo * geo::RAD, s = sin(p), c = cos(p), t2 = tan(p) * tan(p);
  const double v = a * F0 / sqrt(1 - e2 * s * s), r = a * F0 * (1 - e2) / pow(1 - e2 * s * s, 1.5), h2 = v / r - 1, d = l - l0;
  const double M = b * F0 * ((1 + k + 1.25 * k2 + 1.25 * k3) * (p - p0) - (3 * k + 3 * k2 + 2.625 * k3) * sin(p - p0) * cos(p + p0) +
                             (1.875 * k2 + 1.875 * k3) * sin(2 * (p - p0)) * cos(2 * (p + p0)) - 35.0 / 24 * k3 * sin(3 * (p - p0)) * cos(3 * (p + p0)));
  const double c3 = c * c * c, c5 = c3 * c * c;
  n = M + N0 + v / 2 * s * c * d * d + v / 24 * s * c3 * (5 - t2 + 9 * h2) * pow(d, 4) + v / 720 * s * c5 * (61 - 58 * t2 + t2 * t2) * pow(d, 6);
  e = E0 + v * c * d + v / 6 * c3 * (v / r - t2) * pow(d, 3) + v / 120 * c5 * (5 - 18 * t2 + t2 * t2 + 14 * h2 - 58 * t2 * h2) * pow(d, 5);
}

bool osGrid(geo::Pos q, char* out, int size) {
  const double la = geo::lat(q), lo = geo::lon(q);
  if (la < 49.7 || la > 61.0 || lo < -8.8 || lo > 2.1) return false;
  if ((lo < -5.95 && la > 51.3 && la < 55.45) || (lo < -5.4 && la > 53.9 && la < 55.25)) return false;   // Ireland. Kintyre and St Davids are not
  if ((lo > 1.45 && la < 51.1) || (lo > -4.5 && la < 50.15)) return false;                              // France
  double p = la * geo::RAD, l = lo * geo::RAD;              // WGS84 to a point in space, shifted, and back on the Airy ellipsoid
  const double A = 6378137, E2 = 0.00669437999014, a = 6377563.396, b = 6356256.909, e2 = 1 - b * b / (a * a);
  double v = A / sqrt(1 - E2 * sin(p) * sin(p));
  double x = v * cos(p) * cos(l), y = v * cos(p) * sin(l), z = v * (1 - E2) * sin(p);
  const double S = 1 + 20.4894e-6, as = geo::RAD / 3600, rx = -0.1502 * as, ry = -0.2470 * as, rz = -0.8421 * as;
  double X = -446.448 + x * S - y * rz + z * ry, Y = 125.157 + x * rz + y * S - z * rx, Z = -542.060 - x * ry + y * rx + z * S;
  double h = sqrt(X * X + Y * Y);
  p = atan2(Z, h * (1 - e2));
  for (int i = 0; i < 6; i++) { v = a / sqrt(1 - e2 * sin(p) * sin(p)); p = atan2(Z + e2 * v * sin(p), h); }
  double e, n;
  osGridEN(p / geo::RAD, atan2(Y, X) / geo::RAD, e, n);
  if (e < 0 || n < 0 || e >= 700000 || n >= 1300000) return false;
  int e100 = (int)(e / 100000), n100 = (int)(n / 100000);
  int l1 = (19 - n100) - (19 - n100) % 5 + (e100 + 10) / 5, l2 = (19 - n100) * 5 % 25 + e100 % 5;
  if (l1 > 7) l1++;   // no I
  if (l2 > 7) l2++;
  snprintf(out, size, "%c%c %04d %04d", 'A' + l1, 'A' + l2, (int)fmod(e, 100000) / 10, (int)fmod(n, 100000) / 10);
  return true;
}

void unquote(char* line) {
  char* p = strchr(line, ',');
  p = p ? strchr(p + 1, ',') : nullptr;
  if (!p || *++p != '"') return;
  char* o = p;
  const char* s = p + 1;
  if (s[0] == '\'' && s[1] && strchr("=+-@", s[1])) s++;
  while (*s) {
    if (*s == '"') { if (s[1] != '"') break; s++; }
    *o++ = *s++;
  }
  *o = 0;
}

bool parseSpan(const char* s, uint32_t& out) {
  while (*s == ' ') s++;
  if (!isdigit((uint8_t)*s)) return false;
  char num[12] = "";   // digits and a point only: strtod also takes 1e2 and 0x10
  size_t len = strspn(s, "0123456789.");
  if (len >= sizeof(num)) return false;
  memcpy(num, s, len);
  char* e;
  double v = strtod(num, &e);
  if (*e) return false;
  e = (char*)s + len;
  double sec;
  if (*e == ':') {
    if (strchr(s, '.') || !isdigit((uint8_t)e[1])) return false;
    long m = strtol(e + 1, &e, 10);
    if (m > 59) return false;
    sec = v * 3600 + m * 60;
  } else {
    while (*e == ' ') e++;
    char u[8] = "";
    int n = 0;
    while (isalpha((uint8_t)*e) && n < 7) u[n++] = tolower((uint8_t)*e++);
    auto is = [&](std::initializer_list<const char*> w) { for (auto x : w) if (!strcmp(u, x)) return true; return false; };
    if (is({ "h", "hr", "hrs", "hour", "hours" })) sec = v * 3600;
    else if (is({ "s", "sec", "secs", "second", "seconds" })) sec = v;
    else if (is({ "m", "min", "mins", "minute", "minutes" })) sec = v * 60;
    else if (!n) sec = v * 60;
    else return false;
  }
  while (*e == ' ') e++;
  if (*e || !(sec >= 1 && sec <= 7 * 86400)) return false;
  out = (uint32_t)(sec + 0.5);
  return true;
}
void fmtSpan(char* o, int size, int32_t s) {
  const char* sign = s < 0 ? "-" : "";
  uint32_t t = s < 0 ? -(int64_t)s : s;
  if (t >= 3600) snprintf(o, size, "%s%u:%02u:%02u", sign, (unsigned)(t / 3600), (unsigned)(t / 60 % 60), (unsigned)(t % 60));
  else snprintf(o, size, "%s%u:%02u", sign, (unsigned)(t / 60), (unsigned)(t % 60));
}

Return wayBack(double m, bool trail, double kmh, int32_t light) {
  Return r = {};
  if (!(m >= 0) || !(kmh > 0)) return r;
  double s = m * (trail ? 1 : 1.4) / (kmh / 3.6);
  r.need_s = s > 1e7 ? 10000000 : (int32_t)s;
  r.spare_s = light - r.need_s;
  r.ok = r.spare_s >= 1800;
  return r;
}

double tilt(const float a[3], const float z[3]) {
  double d = 0, x = 0, y = 0;
  for (int i = 0; i < 3; i++) { d += (double)a[i] * z[i]; x += (double)a[i] * a[i]; y += (double)z[i] * z[i]; }
  if (x < 1e-6 || y < 1e-6) return 0;
  d /= sqrt(x * y);
  return acos(d > 1 ? 1 : d < -1 ? -1 : d) / geo::RAD;
}
bool moved(const float a[3], const float r[3]) {
  double d = 0;
  for (int i = 0; i < 3; i++) d += ((double)a[i] - r[i]) * ((double)a[i] - r[i]);
  return d > 0.12 * 0.12 || tilt(a, r) > 6;
}
double solarTilt(double la, uint32_t utc) {
  double day = fmod(utc / 86400.0 - 10957.5 + 10, 365.25);          // days since the December solstice, near enough
  double decl = -23.44 * cos(2 * 3.14159265358979 * day / 365.25), t = la - decl;
  return t > 90 ? 90 : t < -90 ? -90 : t;
}
Power battery(double ah, double v, int pct, double w) {
  Power p = { ah * v * pct / 100, 0 };
  p.hours = w > 0 ? p.wh / w : 0;
  return p;
}

int report(const Report& r, const char* clock, const char* place, int limit, char out[REPORT_PARTS][161]) {
  char f[6][64];
  int n = 0;
  auto put = [&](const char* k, const char* v) { if (v && v[0]) snprintf(f[n++], sizeof(f[0]), "%s: %s", k, v); };
  put("What", r.what);
  put("Where", r.where);
  put("At", place);
  put("Hazards", r.hazards);
  put("Hurt", r.hurt);
  put("Need", r.need);
  if (!(r.what[0] || r.where[0] || r.hazards[0] || r.hurt[0] || r.need[0]) || limit < 90) return 0;
  if (limit > 160) limit = 160;
  int parts = 0;
  for (int pass = 0; pass < 2; pass++) {   // first to count, then with "1/2" in it
    int total = parts, len = 0;
    parts = 0;
    for (int i = 0; i < n; i++) {
      int need = strlen(f[i]) + 3;
      if (!parts || len + need > limit) {
        if (parts == REPORT_PARTS) return 0;   // can't happen with fields this short
        len = snprintf(out[parts], 161, "REPORT %d/%d %s", parts + 1, total ? total : 9, clock);
        parts++;
      }
      len += snprintf(out[parts - 1] + len, 161 - len, " | %s", f[i]);
    }
  }
  return parts;
}
}
