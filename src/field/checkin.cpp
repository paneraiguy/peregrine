#include "checkin.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace checkin {

static const struct { Kind kind; const char* word; } WORDS[] = { { OK, "I'M OK" }, { HELP, "NEED HELP" }, { ROLL_CALL, "ROLL CALL" }, { MEET, "MEET AT" } };

static void copyNote(char* out, int size, const char* s, int len) {   // no separators or control characters inside a note
  int n = 0;
  for (int i = 0; i < len && n < size - 1; i++) out[n++] = (uint8_t)s[i] < ' ' || s[i] == '|' ? ' ' : s[i];
  while (n > 0 && ((uint8_t)out[n - 1] & 0xC0) == 0x80 && n == size - 1) n--;   // don't end inside a UTF-8 character
  if (n > 0 && n >= size - 4 && (uint8_t)out[n - 1] >= 0xC0) n--;
  while (n > 0 && out[n - 1] == ' ') n--;
  out[n] = 0;
}

void encode(char* out, int size, const Report& r) {
  int n = 0;
  for (auto& w : WORDS) if (w.kind == r.kind) n = snprintf(out, size, "%s", w.word);
  if (r.has_pos && n < size) n += snprintf(out + n, size - n, " | geo:%.5f,%.5f", geo::lat(r.pos), geo::lon(r.pos));
  if (r.has_pos && r.pos_age && n < size) n += snprintf(out + n, size - n, " | position %u min old", r.pos_age);
  if (r.batt >= 0 && n < size) n += snprintf(out + n, size - n, " | %d%%", r.batt);
  if (r.note[0] && n < size) {
    char t[sizeof(r.note)];
    copyNote(t, sizeof(t), r.note, strlen(r.note));
    snprintf(out + n, size - n, " | %s", t);
  }
}

bool decode(const char* text, Report& r) {
  memset(&r, 0, sizeof(r));
  r.batt = -1;
  const char* p = nullptr;
  for (auto& w : WORDS) {
    size_t n = strlen(w.word);
    if (strncmp(text, w.word, n) == 0 && (text[n] == 0 || strncmp(text + n, " | ", 3) == 0)) { r.kind = w.kind; p = text + n; }
  }
  if (!p) return false;
  int stage = 0;   // each part once and in its place: after that it is the note, whatever it looks like
  while (*p) {
    p += 3;   // " | "
    const char* end = strstr(p, " | ");
    int len = end ? (int)(end - p) : (int)strlen(p);
    unsigned old = 0;
    int eaten = 0;
    if (stage < 1 && strncmp(p, "geo:", 4) == 0) {
      stage = 1;
      char *a, *b = nullptr;
      double la = strtod(p + 4, &a), lo = *a == ',' ? strtod(a + 1, &b) : 999;
      if (a != p + 4 && *a == ',' && b != a + 1 && geo::valid(la, lo)) { r.has_pos = true; r.pos = geo::pos(la, lo); }
    } else if (stage == 1 && r.has_pos && !strncmp(p, "position ", 9) && p[9] >= '0' && p[9] <= '9' && sscanf(p, "position %3u min old%n", &old, &eaten) == 1 && eaten == len) {
      stage = 2;
      r.pos_age = old > 255 ? 255 : old;
    } else if (stage < 3 && len >= 2 && len <= 4 && p[len - 1] == '%' && (int)strspn(p, "0123456789") == len - 1) {
      stage = 3;
      int v = atoi(p);
      if (v <= 100) r.batt = v;
    } else if (!r.note[0]) {
      stage = 4;
      copyNote(r.note, sizeof(r.note), p, len);
    }
    p += len;
  }
  return true;
}

int Roster::count() const { int n = 0; while (n < PEOPLE && p[n].name[0]) n++; return n; }

Person* Roster::find(const char* name) {
  for (int i = 0; i < count(); i++) if (strncmp(p[i].name, name, sizeof(p[i].name) - 1) == 0) return &p[i];
  return nullptr;
}

void Roster::remove(int i) {
  memmove(&p[i], &p[i + 1], (PEOPLE - 1 - i) * sizeof(Person));
  memset(&p[PEOPLE - 1], 0, sizeof(Person));
}

Person* Roster::note(const char* name, const Report& r, uint32_t now, bool clock_set) {
  if (!name[0] || (r.kind != OK && r.kind != HELP)) return nullptr;
  Person* q = find(name);
  if (!q) {
    if (count() == PEOPLE) {
      int old = -1;
      for (int i = 0; i < PEOPLE; i++) if (p[i].last.kind != HELP && (old < 0 || p[i].at.t < p[old].at.t)) old = i;
      if (old < 0) {   // everyone needs help: only another call for help displaces the oldest
        if (r.kind != HELP) return nullptr;
        old = 0;
        for (int i = 1; i < PEOPLE; i++) if (p[i].at.t < p[old].at.t) old = i;
      }
      remove(old);
    }
    q = &p[count()];
    strncpy(q->name, name, sizeof(q->name) - 1);
  }
  Report keep = q->last;
  q->last = r;
  if (!r.has_pos && keep.has_pos) { q->last.has_pos = true; q->last.pos = keep.pos; }   // the last known place is still worth having
  if (r.has_pos) q->pos_at.set(now > r.pos_age * 60u ? now - r.pos_age * 60u : 1, clock_set);
  q->at.set(now, clock_set);
  q->alerted = 0;
  return q;
}

void Roster::clock(uint32_t was, uint32_t now) { for (int i = 0; i < count(); i++) { p[i].at.clock(was, now); p[i].pos_at.clock(was, now); } }
void Roster::loaded() { for (Person& q : p) { q.name[sizeof(q.name) - 1] = q.last.note[sizeof(q.last.note) - 1] = 0; q.at.loaded(); q.pos_at.loaded(); } }

bool Roster::overdue(const Person& q, uint32_t now, uint32_t every_s) const {
  return every_s && q.last.kind != HELP && (!q.at.t || (now > q.at.t && now - q.at.t > every_s + every_s / 4));   // no known time: assume the worst
}
int Roster::helpCount() const { int n = 0; for (int i = 0; i < count(); i++) n += p[i].last.kind == HELP; return n; }
int Roster::overdueCount(uint32_t now, uint32_t every_s) const { int n = 0; for (int i = 0; i < count(); i++) n += overdue(p[i], now, every_s); return n; }

void Roster::sort(uint32_t now, uint32_t every_s) {
  auto rank = [&](const Person& q) { return q.last.kind == HELP ? 0 : overdue(q, now, every_s) ? 1 : 2; };
  for (int i = 1; i < count(); i++) for (int j = i; j > 0; j--) {
    int a = rank(p[j]), b = rank(p[j - 1]);
    if (a > b || (a == b && p[j].at.t <= p[j - 1].at.t)) break;
    Person t = p[j]; p[j] = p[j - 1]; p[j - 1] = t;
  }
}

}  // namespace checkin
