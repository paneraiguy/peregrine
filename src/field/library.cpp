#include "library.h"
#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace library {

static const struct { const char* id; const char* name; } NAMES[] = {
  { "first-aid", "First aid" }, { "water", "Water" }, { "food", "Food" }, { "shelter", "Shelter and warmth" }, { "power", "Power cuts" },
  { "weather", "Weather" }, { "hazards", "Hazards" }, { "plan", "Plans and go-bags" }, { "people", "People and pets" }, { "signals", "Signals and rescue" },
  { "radio", "Radio" }, { "navigation", "Finding your way" }, { "reference", "Reference" } };
const char* const CATEGORIES[] = { "first-aid", "water", "food", "shelter", "power", "weather", "hazards", "plan", "people", "signals", "radio", "navigation", "reference" };
static_assert(sizeof(CATEGORIES) / sizeof(CATEGORIES[0]) <= MAX_CATEGORIES, "MAX_CATEGORIES");
const int NUM_CATEGORIES = sizeof(CATEGORIES) / sizeof(CATEGORIES[0]);

const char* categoryName(const char* id) {
  for (auto& n : NAMES) if (!strcmp(n.id, id)) return n.name;
  return id;
}

bool inRegion(const char* r, Region want) {
  bool us = !strcmp(r, "US"), uk = !strcmp(r, "UK") || !strcmp(r, "GB") || !strcmp(r, "ENGLAND");
  return want == BRITAIN ? !us : want == AMERICA ? !uk : true;
}

static bool take(char* out, int size, const char* s) {
  int n = strlen(s);
  if (n == 0 || n >= size) return false;
  memcpy(out, s, n + 1);
  return true;
}

bool parseRow(char* line, Entry& e, const char*& keywords) {
  char* f[8];
  int n = 0;
  f[n++] = line;
  for (char* p = line; *p; p++) {
    if (*p == '\r' || *p == '\n') { *p = 0; break; }
    if (*p == '\t' && n < 8) { *p = 0; f[n++] = p + 1; }
  }
  if (n < 5 || !strcmp(f[0], "path")) return false;
  if (f[0][0] == '/' || strstr(f[0], "..")) return false;   // stays inside the library folder
  keywords = f[3];
  return take(e.path, sizeof(e.path), f[0]) && take(e.category, sizeof(e.category), f[1]) && take(e.title, sizeof(e.title), f[2]) && take(e.region, sizeof(e.region), f[4]);
}

static const char* findWord(const char* hay, const char* w, int len) {   // at the start of a word, any case
  for (const char* p = hay; *p; p++) if ((p == hay || !isalnum((uint8_t)p[-1])) && strncasecmp(p, w, len) == 0) return p;
  return nullptr;
}

int score(const Entry& e, const char* keywords, const char* query) {
  int total = 0, words = 0;
  for (const char* p = query; *p;) {
    while (*p == ' ') p++;
    int len = strcspn(p, " ");
    if (!len) break;
    words++;
    int s = 0;
    if (const char* t = findWord(e.title, p, len)) s = isalnum((uint8_t)t[len]) ? 8 : 10;   // a whole word beats a beginning
    else if (const char* k = findWord(keywords, p, len)) s = isalnum((uint8_t)k[len]) ? 4 : 6;
    else if (findWord(categoryName(e.category), p, len)) s = 2;
    if (!s) return 0;
    total += s;
    p += len;
  }
  return words ? total : 0;
}

int layout(const char* text, int size, Line* out, int max, WrapFn wrap) {
  int n = 0;
  for (int i = 0; i < size && n < max;) {
    int end = i;
    while (end < size && text[end] != '\n') end++;
    int stop = end > i && text[end - 1] == '\r' ? end - 1 : end;
    Style s = TEXT;
    int skip = 0, len = stop - i;
    const char* p = text + i;
    if (len == 0) s = BLANK;
    else if (len > 2 && !strncmp(p, "# ", 2)) { s = TITLE; skip = 2; }
    else if (len > 3 && !strncmp(p, "## ", 3)) { s = HEADING; skip = 3; }
    else if (len > 2 && !strncmp(p, "- ", 2)) { s = BULLET; skip = 2; }
    else if (len > 2 && !strncmp(p, "! ", 2)) { s = WARNING; skip = 2; }
    else if (len > 2 && isdigit((uint8_t)p[0]) && (p[1] == '.' || (isdigit((uint8_t)p[1]) && len > 3 && p[2] == '.'))) s = STEP;   // keeps its number
    if (s == BLANK) {
      if (n && out[n - 1].style != BLANK) out[n++] = { (uint16_t)i, 0, BLANK, true };
    } else {
      char buf[256];
      bool first = true;
      for (int o = i + skip; o < stop && n < max;) {
        int room = stop - o < 255 ? stop - o : 255;
        memcpy(buf, text + o, room);
        buf[room] = 0;
        int k = wrap(s, buf, first);
        if (k < 1) k = 1;
        if (k > room) k = room;
        while (o + k < stop && ((uint8_t)text[o + k] & 0xC0) == 0x80) k++;   // whole characters
        out[n++] = { (uint16_t)o, (uint8_t)k, s, first };
        first = false;
        o += k;
        while (o < stop && text[o] == ' ') o++;
      }
    }
    i = end + 1;
  }
  while (n && out[n - 1].style == BLANK) n--;
  return n;
}

int find(const char* text, const Line* l, int n, int from, const char* query) {
  int q = strlen(query);
  if (!q) return -1;
  for (int k = 0; k < n; k++) {
    int i = (from + k) % n;
    for (int o = 0; o + q <= l[i].len; o++) if (strncasecmp(text + l[i].off + o, query, q) == 0) return i;
  }
  return -1;
}

}  // namespace library
