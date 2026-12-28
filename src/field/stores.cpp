#include "stores.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace stores {

int List::count() const { int n = 0; while (n < ITEMS && it[n].name[0]) n++; return n; }

bool List::add(const Item& x) {
  if (!x.name[0] || !x.qty) return false;
  int n = count();
  for (int i = 0; i < n; i++) {
    Item& y = it[i];
    if (strcasecmp(y.name, x.name) || y.kind != x.kind || y.each != x.each || y.best != x.best) continue;
    y.qty = y.qty + x.qty > 9999 ? 9999 : y.qty + x.qty;
    return true;
  }
  if (n == ITEMS) return false;
  it[n] = x;
  sort();
  return true;
}

void List::remove(int i) {
  memmove(&it[i], &it[i + 1], (ITEMS - 1 - i) * sizeof(Item));
  memset(&it[ITEMS - 1], 0, sizeof(Item));
}

void List::use(int i, int n) { if (it[i].qty > n) it[i].qty -= n; else remove(i); }

void List::sort() {
  auto key = [](const Item& x) { return x.best ? x.best : 0xFFFF; };
  for (int i = 1; i < count(); i++) for (int j = i; j > 0 && key(it[j]) < key(it[j - 1]); j--) { Item t = it[j]; it[j] = it[j - 1]; it[j - 1] = t; }
}

static uint32_t centilitres(const Item& x) { return (uint32_t)x.qty * (x.each & CL ? x.each & ~CL : x.each * 100u); }
static bool kitThing(const Item& x);   // on the list, but not for people to eat: "Pet food" entered as food
bool parseEach(Kind k, const char* s, uint16_t& each) {
  char* end;
  double v = strtod(s, &end);
  bool number = end != s;
  while (*end == ' ') end++;
  char unit[7] = "";   // the whole rest must be a unit we know: "500 m" is not 500 litres
  int n = strlen(end);
  while (n && end[n - 1] == ' ') n--;
  if (n > 6) return false;
  memcpy(unit, end, n);
  each = 0;
  if (k == OTHER) return true;
  if (!number || !(v > 0)) return false;
  for (const char* p = s; p < end; p++) if (!isdigit((uint8_t)*p) && *p != '.' && *p != ' ') return false;   // no 0x10, 1e3
  if (k == FOOD) { if ((unit[0] && strcasecmp(unit, "kcal")) || v < 1 || v > 60000) return false; each = (uint16_t)(v + 0.5); return true; }
  if (!strcasecmp(unit, "ml")) v /= 1000;
  else if (!strcasecmp(unit, "cl")) v /= 100;
  else if (unit[0] && strcasecmp(unit, "l") && strcasecmp(unit, "litre") && strcasecmp(unit, "litres")) return false;
  uint32_t cl = (uint32_t)(v < 1e6 ? v * 100 + 0.001 : 1e8);   // rounded down: never more water than there is
  if (cl < 1 || cl / 100 > 9999) return false;
  if (cl % 100 == 0) each = cl / 100;
  else if (cl < CL) each = CL | cl;
  else each = cl / 100;
  return true;
}
void fmtEach(char* o, int size, const Item& x) {
  if (x.kind == WATER && x.each & CL) snprintf(o, size, "%u.%02u", (x.each & ~CL) / 100, (x.each & ~CL) % 100);
  else snprintf(o, size, "%u", x.each);
}

Days days(const List& l, const Plan& p, uint16_t month) {
  uint32_t cl = 0, kcal = 0;
  for (int i = 0; i < l.count(); i++) {
    const Item& x = l.it[i];
    if (x.kind == WATER) cl += centilitres(x);
    if (x.kind == FOOD && !kitThing(x) && !(month && x.best && x.best < month)) kcal += (uint32_t)x.qty * x.each;
  }
  uint32_t people = p.people ? p.people : 1;
  Days d;
  d.water = cl / (people * (p.litres_x2 ? p.litres_x2 : 6) * 50);
  d.food = kcal / (people * (p.kcal ? p.kcal : 2100));
  d.weakest = d.water <= d.food ? WATER : FOOD;
  d.hold = d.water <= d.food ? d.water : d.food;
  return d;
}

uint16_t monthOf(uint32_t utc) {   // civil from days (Howard Hinnant)
  uint32_t z = utc / 86400 + 719468, era = z / 146097, doe = z - era * 146097;
  uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  uint32_t mp = (5 * doy + 2) / 153, m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
  return y * 12 + m - 1;
}

bool parseMonth(const char* s, uint16_t& best) {
  best = 0;
  while (*s == ' ') s++;
  if (!*s) return true;
  int a = 0, b = 0, used = 0;
  if (sscanf(s, "%d%*[-/. ]%d%n", &a, &b, &used) != 2 || s[used]) return false;
  int y = a > 12 ? a : b, m = a > 12 ? b : a;
  if (y < 100) y += 2000;
  if (m < 1 || m > 12 || y < 2000 || y > 2100) return false;
  best = y * 12 + m - 1;
  return true;
}

void fmtMonth(char* out, int size, uint16_t best) {
  static const char* const M[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
  if (best) snprintf(out, size, "%s %d", M[best % 12], best / 12); else snprintf(out, size, "no date");
}

bool parseLine(const char* line, Item& i) {
  memset(&i, 0, sizeof(i));
  char f[5][24] = {};
  int n = 0, k = 0;
  for (const char* p = line; *p && *p != '\r' && *p != '\n'; p++) {
    if (*p == ',') { if (++n > 4) return false; k = 0; continue; }
    if (k < 23) f[n][k++] = *p;
  }
  if (n < 2 || !f[0][0]) return false;
  if (!strcasecmp(f[1], "water")) i.kind = WATER; else if (!strcasecmp(f[1], "food")) i.kind = FOOD; else if (!strcasecmp(f[1], "other")) i.kind = OTHER; else return false;
  int qty = atoi(f[2]);
  if (qty < 1 || qty > 9999 || !parseEach(i.kind, f[3], i.each)) return false;
  strncpy(i.name, f[0], sizeof(i.name) - 1);
  i.qty = qty;
  return parseMonth(f[4], i.best);
}


const Need KIT[] = {
  { "Bottled water", WATER, 0, "To drink: 3 L each a day, 3 days" },
  { "Food for 3 days", FOOD, KIT_DAYS, "Keeps, needs no cooking" },
  { "Hand sanitiser", OTHER, 1, "" }, { "Wet wipes", OTHER, 1, "" }, { "Bathroom products", OTHER, 1, "" },
  { "Torch", OTHER, 1, "Safer than candles" }, { "Spare batteries", OTHER, 1, "" },
  { "Blankets", OTHER, 1, "" }, { "Sleeping bags", OTHER, 1, "" }, { "Warm clothing", OTHER, 1, "" },
  { "FM radio", OTHER, 1, "Battery or wind up" }, { "Power bank", OTHER, 1, "Keep it charged" },
  { "Cash and cards", OTHER, 1, "Coins and notes" }, { "Copies of documents", OTHER, 1, "IDs, insurance, on paper" },
  { "Phone numbers", OTHER, 1, "Written down, medicines too" },
  { "First aid kit", OTHER, 1, "" }, { "Medicines", OTHER, 1, "And medical supplies" },
  { "Baby formula", OTHER, 1, "Ready-made is best" }, { "Nappies and wipes", OTHER, 1, "" },
  { "Pet food", OTHER, 1, "" }, { "Water for pets", OTHER, 1, "" } };
const int KIT_COUNT = sizeof(KIT) / sizeof(KIT[0]);
static_assert(sizeof(KIT) / sizeof(KIT[0]) <= 32, "one bit each");

// One line of CSV: up to 4 fields, "quoted, with commas" and "" for a quote. The first , or ; outside quotes is the separator of
// this line (some countries' spreadsheets write ;). False if a field is too long, or there are more of them.
static bool split(const char* p, char f[4][48]) {
  char sep = 0;
  int n = 0, k = 0;
  bool quoted = false;
  for (;; p++) {
    char c = *p;
    if (c == '\n' || (c == '\r' && (!p[1] || p[1] == '\n'))) c = 0;   // the end of the line
    if (c == '\r') return false;
    if (quoted && c) {
      if (c == '"' && p[1] == '"') p++;
      else if (c == '"') { quoted = false; continue; }
    } else {
      if (quoted) return false;                                  // never closed
      if (c == '"' && !k) { quoted = true; continue; }
      if ((c == ',' || c == ';') && !sep) sep = c;
      if (!c || c == sep) {
        while (k && f[n][k - 1] == ' ') k--;
        f[n][k] = 0;
        if (!c) return true;
        if (++n == 4) return false;
        k = 0;
        continue;
      }
      if (c == ' ' && !k) continue;
    }
    if (k == 47) return false;
    f[n][k++] = c;
  }
}
Line parseNeed(const char* line, Need& o) {
  memset(&o, 0, sizeof(o));
  char f[4][48] = {};
  if (!strncmp(line, "\xEF\xBB\xBF", 3)) line += 3;   // spreadsheets put this in front
  while (*line == ' ') line++;
  if (!*line || *line == '\r' || *line == '\n' || *line == '#') return NOTHING;
  if (!split(line, f)) return BROKEN;
  if (!strcasecmp(f[0], "name") && !strcasecmp(f[1], "kind")) return NOTHING;
  if (!f[0][0]) return f[1][0] || f[2][0] || f[3][0] ? BROKEN : NOTHING;   // ,,, is an empty spreadsheet row
  if (strlen(f[0]) >= sizeof(o.name)) return BROKEN;       // cut short, two things could become one
  if (!strcasecmp(f[1], "water")) o.kind = WATER; else if (!strcasecmp(f[1], "food")) o.kind = FOOD; else if (!f[1][0] || !strcasecmp(f[1], "other")) o.kind = OTHER; else return BROKEN;
  if (o.kind != OTHER) for (auto& k : KIT) if (k.kind == OTHER && !strcasecmp(f[0], k.name)) return BROKEN;   // "Pet food" is not food for people
  int want = f[2][0] ? 0 : 1;
  for (const char* p = f[2]; *p; p++) { if (!isdigit((uint8_t)*p) || (want = want * 10 + *p - '0') > 9999) return BROKEN; }
  if (!want) return BROKEN;
  o.want = want;
  strcpy(o.name, f[0]);
  strncpy(o.hint, f[3], sizeof(o.hint) - 1);
  return GOOD;
}
bool needFits(const Need* list, int n, const Need& x) {
  for (int i = 0; i < n; i++) if ((x.kind != OTHER && list[i].kind == x.kind) || !strcasecmp(list[i].name, x.name)) return false;
  return true;
}

int kitHave(const List& l, const Need& need) {
  int n = 0;
  for (int i = 0; i < l.count(); i++) if (l.it[i].kind == OTHER && !strcasecmp(l.it[i].name, need.name)) n += l.it[i].qty;
  return n;
}
static bool kitThing(const Item& x) {
  for (auto& k : KIT) if (k.kind == OTHER && !strcasecmp(x.name, k.name)) return true;
  return false;
}
int kitFind(const List& l, const Need& need, uint16_t month) {   // the list is sorted: the first is the soonest out of date
  int old = -1;
  for (int i = 0; i < l.count(); i++) {
    const Item& x = l.it[i];
    if (x.kind != need.kind || (x.kind == OTHER ? strcasecmp(x.name, need.name) != 0 : kitThing(x))) continue;
    if (!(month && x.best && x.best < month)) return i;
    if (old < 0) old = i;
  }
  return old;
}
uint32_t litres(const List& l) {
  uint32_t cl = 0;
  for (int i = 0; i < l.count(); i++) if (l.it[i].kind == WATER) cl += centilitres(l.it[i]);
  return cl / 100;
}
}  // namespace stores
