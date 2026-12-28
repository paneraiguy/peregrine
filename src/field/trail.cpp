#include "trail.h"
#include <string.h>

namespace trail {

void Track::clear() { n = 0; step_m = 10; length_m = 0; }

bool Track::add(geo::Pos q) {
  if (n) {
    double d = geo::distM(p[n - 1], q);
    if (d < step_m) return false;
    length_m += d;
  }
  if (n == CRUMBS) {   // keep the first, the last and every other one between
    int k = 0;
    for (int i = 0; i < n; i += 2) p[k++] = p[i];
    if ((n - 1) % 2) p[k++] = p[n - 1];
    n = k;
    step_m *= 2;
  }
  p[n++] = q;
  return true;
}

int Places::count() const { int k = 0; while (k < PLACES && p[k].name[0]) k++; return k; }

bool Places::add(const char* name, geo::Pos pos, uint32_t at, PlaceKind kind) {
  int k = count(), i = 0;
  if (!name[0]) return false;
  while (i < k && (p[i].kind != kind || strncmp(p[i].name, name, sizeof(p[i].name) - 1))) i++;
  if (i == PLACES) return false;
  memset(&p[i], 0, sizeof(Place));
  strncpy(p[i].name, name, sizeof(p[i].name) - 1);
  p[i].pos = pos;
  p[i].at = at;
  p[i].kind = kind;
  return true;
}

void Places::remove(int i) {
  memmove(&p[i], &p[i + 1], (PLACES - 1 - i) * sizeof(Place));
  memset(&p[PLACES - 1], 0, sizeof(Place));
}

int backtrack(const Track& t, geo::Pos here, int at, float reach_m, bool cut) {
  if (t.n == 0) return -1;
  if (at >= t.n) at = t.n - 1;
  double ahead = 0;
  int from = at;
  for (int i = at; i >= 0; i--) {
    if (i < from) ahead += geo::distM(t.p[i], t.p[i + 1]);
    if (!cut && ahead > 150 && from - i > 1) break;   // the next stretch only: what lies further along may be out of reach on foot
    if (geo::distM(here, t.p[i]) < reach_m) at = i > 0 ? i - 1 : 0;
  }
  return at;
}

double metresBack(const Track& t, geo::Pos here, float reach_m, bool cut) {
  int at = backtrack(t, here, t.n - 1, reach_m, cut);
  if (at < 0) return 0;
  double all = 0, left = 0;
  for (int i = 1; i < t.n; i++) { double d = geo::distM(t.p[i - 1], t.p[i]); all += d; if (i <= at) left += d; }
  if (all > 0 && t.length_m > all) left *= t.length_m / all;   // thinned out: the corners it cut
  double to = geo::distM(here, t.p[at]);
  return left + (to > 100 ? to * 1.4 : to);                    // walked on after the recording stopped
}

bool Heading::update(geo::Pos here, float acc_m) {
  if (!have) { from = here; have = true; return false; }
  float need = acc_m > 8 ? acc_m : 8;   // less than the error is just jitter
  if (geo::distM(from, here) < need) return false;
  deg = geo::bearing(from, here);
  valid = true;
  from = here;
  return true;
}

}  // namespace trail
