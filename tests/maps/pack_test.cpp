// Reads a .pmap with the device's reader. With a folder of tiles: every tile must come out the same. Then damages it.
#include "../../src/field/pack.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <zlib.h>
typedef std::vector<uint8_t> Bytes;
static Bytes load(const std::string& p) { std::ifstream f(p, std::ios::binary); return Bytes(std::istreambuf_iterator<char>(f), {}); }
static bool inflateRaw(const uint8_t* in, int n, uint8_t* out) { z_stream z = {}; inflateInit2(&z, -15); z.next_in = (Bytef*)in; z.avail_in = n; z.next_out = out; z.avail_out = pack::BLOCK; int r = inflate(&z, Z_FINISH); bool ok = r == Z_STREAM_END && z.total_out == pack::BLOCK; inflateEnd(&z); return ok; }
static bool get(const Bytes& f, const pack::Head& h, int z, uint32_t x, uint32_t y, Bytes& out) {   // empty = no tile. Copies what it reads, so that ASan sees any read outside the file
  out.clear();
  int32_t t = pack::tile(h, z, x, y);
  if (t < 0) return true;
  uint8_t ink = 0, lens[16]; uint32_t at = 0, e; memcpy(&e, &f.at(pack::entryAt(t)), 4); f.at(pack::entryAt(t) + 3);
  switch (pack::entry(h, e, at, ink)) {
    case pack::NONE: return true;
    case pack::SOLID: out.assign(1, ink * 17); return true;
    default: break;
  }
  f.at(at + 15); memcpy(lens, &f[at], 16);
  Bytes o(32768);
  for (int b = 0; b < 8; b++) { uint32_t pos; uint16_t len; if (!pack::block(h, lens, at, b, pos, len)) return false; f.at(pos + len - 1); if (len == pack::BLOCK) memcpy(&o[b * 4096], &f[pos], len); else if (!inflateRaw(&f[pos], len, &o[b * 4096])) return false; }
  out = o;
  return true;
}
int main(int c, char** v) {
  Bytes f = load(v[1]), a; pack::Head h; int bad = 0, tiles = 0;
  if (f.size() < 512 || !pack::head(f.data(), f.size(), h)) { printf("not a pack\n"); return 1; }
  std::string root = c > 2 ? v[2] : "";
  for (int z = h.minz; z <= h.maxz; z++) { auto& q = h.z[z - h.minz]; for (uint32_t y = q.y0; y < q.y0 + q.h; y++) for (uint32_t x = q.x0; x < q.x0 + q.w; x++) {
    Bytes want = root.empty() ? Bytes() : load(root + "/" + std::to_string(z) + "/" + std::to_string(x) + "/" + std::to_string(y) + ".t4");
    if (want.size() == 32768) { bool one = want[0] >> 4 == (want[0] & 15); for (auto b : want) one &= b == want[0]; if (one) want.resize(1); }
    if (!get(f, h, z, x, y, a) || (!root.empty() && a != want)) bad++;
    tiles++; } }
  bool off = get(f, h, h.maxz, h.z[h.maxz - h.minz].x0 - 1, h.z[h.maxz - h.minz].y0, a) && a.empty() && get(f, h, h.maxz + 1, 0, 0, a) && a.empty();
  // damage: must never read outside the file or crash
  srand(1); int refused = 0;
  if (f.size() < 3000000) for (int i = 0; i < 3000; i++) { Bytes g = f; int n = 1 + rand() % 4; while (n--) g[(rand() % 3 ? rand() % std::min<size_t>(700, g.size()) : rand() % g.size())] = rand(); pack::Head k; if (!pack::head(g.data(), g.size(), k)) { refused++; continue; } for (int j = 0; j < 20; j++) { int z = k.minz + rand() % (k.maxz - k.minz + 1); auto& q = k.z[z - k.minz]; get(g, k, z, q.x0 + rand() % q.w, q.y0 + rand() % q.h, a); } }
  for (size_t cut : { size_t(512), size_t(600), f.size() - 1 }) if (pack::head(f.data(), cut, h)) bad++;
  printf("%d tiles, %d wrong, %d damaged heads refused%s\n", tiles, bad, refused, off ? "" : ", OUTSIDE NOT EMPTY");
  return bad || !off;
}
