#include "pack.h"
#include <string.h>

namespace pack {
static uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t u16(const uint8_t* p) { return p[0] | p[1] << 8; }

bool head(const uint8_t b[HEAD], uint32_t file_size, Head& o) {
  memset(&o, 0, sizeof(o));
  if (memcmp(b, "PMAP", 4) || b[4] != 1) return false;
  o.minz = b[5];
  o.maxz = b[6];
  o.made = u32(b + 8);
  o.tiles = u32(b + 12);
  o.size = u32(b + 16);
  o.w = (int32_t)u32(b + 20);
  o.s = (int32_t)u32(b + 24);
  o.e = (int32_t)u32(b + 28);
  o.n = (int32_t)u32(b + 32);
  memcpy(o.name, b + 36, sizeof(o.name) - 1);
  if (o.size != file_size || o.size > 0x7fffffff || o.maxz < o.minz || o.maxz > 18 || o.maxz - o.minz >= MAX_ZOOMS) return false;
  if (o.tiles < 1 || o.tiles > 500000 || entryAt(o.tiles) > o.size || o.w >= o.e || o.s >= o.n) return false;
  if (o.w < -180000000 || o.e > 180000000 || o.s < -86000000 || o.n > 86000000) return false;
  uint32_t next = 0;
  for (int i = 0; i <= o.maxz - o.minz; i++) {
    const uint8_t* p = b + 80 + i * 16;
    Zoom& z = o.z[i];
    z.x0 = u32(p);
    z.y0 = u32(p + 4);
    z.first = u32(p + 8);
    z.w = u16(p + 12);
    z.h = u16(p + 14);
    uint32_t side = 1u << (o.minz + i);
    if (z.first != next || !z.w || !z.h || z.x0 >= side || z.y0 >= side || z.w > side - z.x0 || z.h > side - z.y0) return false;
    if ((uint32_t)z.w * z.h > o.tiles - next) return false;
    next += (uint32_t)z.w * z.h;
  }
  return next == o.tiles;
}

int32_t tile(const Head& h, int zoom, uint32_t x, uint32_t y) {
  if (zoom < h.minz || zoom > h.maxz) return -1;
  const Zoom& z = h.z[zoom - h.minz];
  if (x < z.x0 || y < z.y0 || x - z.x0 >= z.w || y - z.y0 >= z.h) return -1;
  return z.first + (y - z.y0) * z.w + (x - z.x0);
}

Kind entry(const Head& h, uint32_t e, uint32_t& at, uint8_t& ink) {
  if (e & 0x80000000u) { ink = e & 15; return SOLID; }
  if (e < entryAt(h.tiles) || e > h.size - TILE_HEAD) return NONE;   // 0, or damaged
  at = e;
  return DATA;
}

bool block(const Head& h, const uint8_t l[TILE_HEAD], uint32_t at, int i, uint32_t& pos, uint16_t& len) {
  if (i < 0 || i > 7) return false;
  pos = at + TILE_HEAD;
  for (int k = 0; k <= i; k++) {
    len = u16(l + k * 2);
    if (len < 1 || len > BLOCK) return false;
    if (k < i) pos += len;
  }
  return pos <= h.size && len <= h.size - pos;
}
}
