#include "manifest.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace manifest {

static bool field(const char* t, const char* key, char* out, int size) {   // a whole line "key=value"
  int k = strlen(key);
  for (const char* p = t; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : p) {
    if (strncmp(p, key, k) || p[k] != '=') continue;
    int n = strcspn(p + k + 1, "\r\n");
    if (n < 1 || n >= size) return false;
    memcpy(out, p + k + 1, n);
    out[n] = 0;
    return true;
  }
  return false;
}
static bool number(const char* t, const char* key, uint32_t& out) {
  char s[11];
  if (!field(t, key, s, sizeof(s)) || strlen(s) > 9) return false;
  for (const char* p = s; *p; p++) if (!isdigit((uint8_t)*p)) return false;
  out = strtoul(s, NULL, 10);
  return out > 0;
}
static bool hex(const char* s, uint8_t* out, int n) {
  if ((int)strlen(s) != n * 2) return false;
  for (int i = 0; i < n; i++) {
    char b[3] = { s[i * 2], s[i * 2 + 1], 0 };
    if (!isxdigit((uint8_t)b[0]) || !isxdigit((uint8_t)b[1])) return false;
    out[i] = strtoul(b, NULL, 16);
  }
  return true;
}

bool parse(Kind k, const char* t, Info& o, char* msg, int size) {
  memset(&o, 0, sizeof(o));
  char sig[130];
  if (!number(t, "version", o.version) || !field(t, "sig", sig, sizeof(sig)) || !hex(sig, o.sig, 64)) return false;
  int n;
  if (k == MAPS) n = snprintf(msg, size, "maps|%u", (unsigned)o.version);
  else {
    if (!number(t, "size", o.size) || !field(t, "sha256", o.sha, sizeof(o.sha)) || !hex(o.sha, o.want, 32)) return false;
    if (k == LIBRARY) n = snprintf(msg, size, "library|%u|%u|%s", (unsigned)o.version, (unsigned)o.size, o.sha);
    else {
      if (!field(t, "name", o.name, sizeof(o.name)) || o.name[0] == '.') return false;
      for (const char* p = o.name; *p; p++) if (!isalnum((uint8_t)*p) && *p != '.' && *p != '-') return false;   // becomes a file name
      n = snprintf(msg, size, "firmware|%u|%s|%u|%s", (unsigned)o.version, o.name, (unsigned)o.size, o.sha);
    }
  }
  return n > 0 && n < size;
}

const char* catalog(const char* t, uint8_t sig[64]) {
  char s[130];
  const char* nl = t ? strchr(t, '\n') : NULL;
  if (!nl || strncmp(t, "sig=", 4) || nl - t != 4 + 128) return NULL;
  memcpy(s, t + 4, 128);
  s[128] = 0;
  return hex(s, sig, 64) && !strncmp(nl + 1, "peregrine-catalog 1\n", 20) ? nl + 1 : NULL;
}
static bool idOk(const char* s) {   // becomes a file name
  if (!*s || *s == '-') return false;
  for (; *s; s++) if (!islower((uint8_t)*s) && !isdigit((uint8_t)*s) && *s != '-') return false;
  return true;
}
static bool whole(const char* s, uint32_t& out) {
  int n = strlen(s);
  if (n < 1 || n > 9) return false;
  for (const char* p = s; *p; p++) if (!isdigit((uint8_t)*p)) return false;
  out = strtoul(s, NULL, 10);
  return true;
}
bool item(const char*& p, Item& o) {
  while (p && *p) {
    char l[220];
    int n = strcspn(p, "\n");
    bool fits = n < (int)sizeof(l);
    if (fits) { memcpy(l, p, n); l[n] = 0; }
    p += n + (p[n] == '\n');
    if (!fits) continue;
    char* f[7];
    int c = 0;
    f[c++] = l;
    for (char* q = l; *q && c < 7; q++) if (*q == '\t') { *q = 0; f[c++] = q + 1; }
    memset(&o, 0, sizeof(o));
    o.map = !strcmp(f[0], "map");
    if (c != (o.map ? 6 : 4) || (!o.map && strcmp(f[0], "topic"))) continue;
    if (!idOk(f[1]) || strlen(f[1]) >= sizeof(o.id) || !*f[2] || strlen(f[2]) >= sizeof(o.name) || !whole(f[3], o.size) || !o.size) continue;
    if (o.map && (!whole(f[4], o.made) || !hex(f[5], o.want, 32))) continue;
    strcpy(o.id, f[1]);
    strcpy(o.name, f[2]);
    return true;
  }
  return false;
}
bool topicIn(const char* list, const char* id) {
  if (!list || !*list) return true;
  int k = strlen(id);
  for (const char* p = list; *p;) {
    int n = strcspn(p, "\r\n");
    if (n == k && !strncmp(p, id, n)) return true;
    p += n;
    while (*p == '\r' || *p == '\n') p++;
  }
  return false;
}

uint32_t day(const char* s) {
  for (int i = 0; i < 10; i++) if (i == 4 || i == 7 ? s[i] != '-' : !isdigit((uint8_t)s[i])) return 0;
  return atoi(s) * 10000 + atoi(s + 5) * 100 + atoi(s + 8);
}
}
