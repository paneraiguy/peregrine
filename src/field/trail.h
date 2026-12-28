#pragma once
// Breadcrumbs and saved places, in a fixed amount of memory.
#include <stdint.h>
#include "geo.h"

namespace trail {

constexpr int CRUMBS = 400, PLACES = 24;

struct Track {
  geo::Pos p[CRUMBS];
  int n;
  float step_m;          // distance between crumbs; doubles each time the track fills up and is thinned
  double length_m;
  void clear();
  bool add(geo::Pos q);  // true when it was far enough from the last one to keep
};

enum PlaceKind : uint8_t { PLACE, RALLY, CAR, WATER_POINT };
struct Place { char name[16]; geo::Pos pos; uint32_t at; PlaceKind kind; };
struct Places {
  Place p[PLACES];
  int count() const;
  bool add(const char* name, geo::Pos pos, uint32_t at, PlaceKind kind);   // same name and kind: moves it. false when full
  void remove(int i);
};

// Following the track back: the crumb to walk to now, moving towards the start. at = where the last call left off (n to begin).
int backtrack(const Track& t, geo::Pos here, int at, float reach_m, bool cut = false);

// Heading from movement (there is no compass): valid after walking a few metres.
// To the start along the trail. cut: from the point nearest the start that is within reach, if one may cross to it: a trail that
// passes close by may be on the other side of a river.
double metresBack(const Track& t, geo::Pos here, float reach_m, bool cut = false);
struct Heading {
  geo::Pos from; bool have, valid; float deg;
  bool update(geo::Pos here, float acc_m);   // true: a new direction
};

}  // namespace trail
