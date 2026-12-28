#include "tar.h"
#include <stdio.h>
#include <string.h>

namespace tar {

bool safePath(const char* p) {   // library/..., lower-case letters, digits and - _ . only, no empty or dotted parts
  if (strncmp(p, "library/", 8) || strlen(p) > 80) return false;
  for (const char* q = p; *q; q++) {
    bool ok = (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '-' || *q == '_' || *q == '.' || *q == '/';
    if (!ok || (*q == '/' && (q[1] == '/' || q[1] == '.'))) return false;
  }
  return true;
}

void Reader::begin(Sink* s) { memset(this, 0, sizeof(*this)); sink = s; }

static bool octal(const uint8_t* f, int n, uint32_t& v) {
  v = 0;
  int i = 0;
  while (i < n && f[i] == ' ') i++;
  for (; i < n && f[i] >= '0' && f[i] <= '7'; i++) { if (v >> 28) return false; v = v * 8 + (f[i] - '0'); }
  return i == n || f[i] == 0 || f[i] == ' ';
}

bool Reader::feed(const uint8_t* d, int n) {
  auto bad = [&](const char* why) { snprintf(error, sizeof(error), "%s", why); state = BAD; return false; };
  while (n > 0) {
    if (state == BAD) return false;
    if (state == DONE) return true;   // trailing zeros
    if (state == HEADER) {
      int k = 512 - have < n ? 512 - have : n;
      memcpy(head + have, d, k);
      have += k; d += k; n -= k;
      if (have < 512) return true;
      have = 0;
      bool zero = true;
      for (uint8_t b : head) zero &= b == 0;
      if (zero) { state = DONE; continue; }
      uint32_t sum = 0, want, size;
      for (int i = 0; i < 512; i++) sum += i >= 148 && i < 156 ? ' ' : head[i];
      if (!octal(head + 148, 8, want) || sum != want) return bad("Damaged file");
      if (!octal(head + 124, 12, size)) return bad("Damaged file");
      char path[101];
      memcpy(path, head, 100);
      path[100] = 0;
      if (head[345]) return bad("Name too long");   // the prefix field: we never make these
      const char* p = strncmp(path, "./", 2) ? path : path + 2;
      int len = strlen(p);
      char type = head[156] ? head[156] : '0';
      if (type == '5') {
        char t[101];
        strcpy(t, p);
        if (len && t[len - 1] == '/') t[len - 1] = 0;
        if (strcmp(t, "library") && !safePath(t)) return bad("Unexpected folder");
        if (size || !sink->dir(t)) return bad("SD card not writable");
        continue;
      }
      if (type != '0') return bad("Unexpected entry");
      if (!safePath(p) || p[len - 1] == '/') return bad("Unexpected file name");
      if (size > MAX_FILE || ++files > MAX_FILES) return bad("Too big");
      if (!sink->open(p, size)) return bad("SD card not writable");
      left = size;
      state = DATA;
      have = 0;
      if (!left) { if (!sink->close()) return bad("SD card not writable"); state = HEADER; }
      // padding is worked out when the data ends
      head[0] = (uint8_t)(size & 255); head[1] = (uint8_t)(size >> 8 & 1);
      continue;
    }
    int k = left < (uint32_t)n ? (int)left : n;
    if (state == DATA) {
      if (!sink->write(d, k)) return bad("SD card full");
      left -= k;
      if (!left) {
        if (!sink->close()) return bad("SD card full");
        left = (512 - (head[0] | head[1] << 8)) & 511;
        state = left ? PAD : HEADER;
      }
    } else {   // PAD
      left -= k;
      if (!left) state = HEADER;
    }
    d += k; n -= k;
  }
  return true;
}

}  // namespace tar
