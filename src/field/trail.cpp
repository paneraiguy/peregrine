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

int backtrack(const Track& t, geo::Pos here, int at, float reach_m) {
  if (t.n == 0) return -1;
  if (at >= t.n) at = t.n - 1;
  for (int i = at; i >= 0; i--) if (geo::distM(here, t.p[i]) < reach_m) at = i > 0 ? i - 1 : 0;   // also catches short cuts
  return at;
}

void Heading::update(geo::Pos here, float acc_m) {
  if (!have) { from = here; have = true; return; }
  float need = acc_m > 8 ? acc_m : 8;   // less than the error is just jitter
  if (geo::distM(from, here) < need) return;
  deg = geo::bearing(from, here);
  valid = true;
  from = here;
}

}  // namespace trail
