#pragma once
// A map in one file (tools/maps/pack.py makes them): /maps/<id>.pmap. Little endian.
//   0 "PMAP", 4 version 1, 5 min zoom, 6 max zoom, 8 day made YYYYMMDD, 12 number of tiles, 16 file size,
//   20 west south east north (1e-6 degrees), 36 name (44, ends in 0), 80 per zoom: first column, first row, number of its
//   first tile, columns (2 bytes), rows (2 bytes). 512: one entry per tile, row by row: 0 = no tile, top bit set = one colour
//   (low 4 bits), otherwise where the tile is. A tile: 8 lengths (2 bytes each), then 8 blocks of 32 rows, each packed
//   with raw deflate, or plain if its length is 4096. A row is 128 bytes, two pixels a byte, left one in the high half.
#include <stdint.h>

namespace pack {
constexpr int HEAD = 512, MAX_ZOOMS = 8, BLOCK = 4096, BLOCK_ROWS = 32, TILE_HEAD = 16;
struct Zoom { uint32_t x0, y0, first; uint16_t w, h; };
struct Head {
  uint32_t made, tiles, size;
  int32_t  w, s, e, n;
  uint8_t  minz, maxz;
  char     name[44];
  Zoom     z[MAX_ZOOMS];
};
bool head(const uint8_t b[HEAD], uint32_t file_size, Head& out);      // false = not a whole pack
int32_t tile(const Head& h, int z, uint32_t x, uint32_t y);           // its number, -1 = not covered
inline uint32_t entryAt(int32_t tile) { return HEAD + 4u * tile; }    // where its entry is
enum Kind { NONE, SOLID, DATA };
Kind entry(const Head& h, uint32_t e, uint32_t& at, uint8_t& ink);
bool block(const Head& h, const uint8_t lens[TILE_HEAD], uint32_t at, int i, uint32_t& pos, uint16_t& len);   // block i of the tile at `at`
}
