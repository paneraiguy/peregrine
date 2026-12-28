#include "hall_gfx.h"
#include <math.h>
#include <string.h>

namespace hall {
#include "hall_fonts.inc"

static inline uint16_t pack(Rgb c) {
  uint16_t v = (c.r >> 3) << 11 | (c.g >> 2) << 5 | c.b >> 3;
  return v << 8 | v >> 8;
}
static inline Rgb unpack(uint16_t s) {
  uint16_t v = s << 8 | s >> 8;
  uint8_t r = v >> 11, g = (v >> 5) & 63, b = v & 31;
  return { (uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 2 | g >> 4), (uint8_t)(b << 3 | b >> 2) };
}
static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int cover(float d) { return d <= 0 ? 0 : d >= 1 ? 256 : (int)(d * 256); }

void Gfx::put(int x, int y, Rgb c, int a) {
  y -= y0;
  if (a <= 0 || (unsigned)x >= (unsigned)W || (unsigned)y >= (unsigned)h) return;
  uint16_t& p = buf[y * W + x];
  p = pack(a >= 256 ? c : mix(unpack(p), c, a));
}

void Gfx::fill(Rgb c) {
  uint16_t v = pack(c);
  for (int i = 0; i < W * h; i++) buf[i] = v;
}

void Gfx::rect(int x, int y, int w, int hh, Rgb c, int a) {
  int x1 = clampi(x + w, 0, W), y1 = clampi(y + hh, y0, y0 + h);
  for (int j = clampi(y, y0, y0 + h); j < y1; j++) for (int i = clampi(x, 0, W); i < x1; i++) put(i, j, c, a);
}

// (1 - distance)^2 x 255, by squared distance x 512. In flash: SRAM is what this device is short of.
static const uint8_t FALL[512] = {
  255, 232, 224, 217, 211, 207, 202, 198, 195, 191, 188, 185, 182, 180, 177, 175, 172, 170, 168, 166, 164, 162, 160, 158, 156, 154, 153, 151, 149, 148, 146, 144,
  143, 141, 140, 139, 137, 136, 134, 133, 132, 131, 129, 128, 127, 126, 125, 123, 122, 121, 120, 119, 118, 117, 116, 115, 114, 113, 112, 111, 110, 109, 108, 107,
  106, 105, 104, 103, 103, 102, 101, 100, 99, 98, 97, 97, 96, 95, 94, 94, 93, 92, 91, 90, 90, 89, 88, 88, 87, 86, 86, 85, 84, 83, 83, 82,
  81, 81, 80, 80, 79, 78, 78, 77, 76, 76, 75, 75, 74, 73, 73, 72, 72, 71, 71, 70, 70, 69, 68, 68, 67, 67, 66, 66, 65, 65, 64, 64,
  63, 63, 62, 62, 61, 61, 60, 60, 59, 59, 58, 58, 58, 57, 57, 56, 56, 55, 55, 54, 54, 54, 53, 53, 52, 52, 51, 51, 51, 50, 50, 49,
  49, 49, 48, 48, 48, 47, 47, 46, 46, 46, 45, 45, 45, 44, 44, 43, 43, 43, 42, 42, 42, 41, 41, 41, 40, 40, 40, 39, 39, 39, 38, 38,
  38, 38, 37, 37, 37, 36, 36, 36, 35, 35, 35, 34, 34, 34, 34, 33, 33, 33, 32, 32, 32, 32, 31, 31, 31, 31, 30, 30, 30, 30, 29, 29,
  29, 28, 28, 28, 28, 27, 27, 27, 27, 27, 26, 26, 26, 26, 25, 25, 25, 25, 24, 24, 24, 24, 24, 23, 23, 23, 23, 22, 22, 22, 22, 22,
  21, 21, 21, 21, 21, 20, 20, 20, 20, 20, 19, 19, 19, 19, 19, 18, 18, 18, 18, 18, 18, 17, 17, 17, 17, 17, 16, 16, 16, 16, 16, 16,
  15, 15, 15, 15, 15, 15, 14, 14, 14, 14, 14, 14, 14, 13, 13, 13, 13, 13, 13, 12, 12, 12, 12, 12, 12, 12, 11, 11, 11, 11, 11, 11,
  11, 11, 10, 10, 10, 10, 10, 10, 10, 10, 9, 9, 9, 9, 9, 9, 9, 9, 8, 8, 8, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7,
  7, 7, 7, 7, 7, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4,
  4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2,
  2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
  1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

// Falls off as (1 - distance)^2. This is the biggest job in a frame and the mesh radio waits for it, so it runs on
// tables: no square roots or divisions per pixel.
void Gfx::glow(Rgb base, Rgb light, float cx, float cy, float rx, float ry, int strength) {
  static const uint8_t BAYER[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
  Rgb shade[97];   // by strength; dithered below, as 565 has 5-6 bits a channel and plain steps show as rings
  if (strength > 96) strength = 96;
  for (int k = 0; k <= strength; k++) shade[k] = mix(base, light, k);   // at most 3/8 of the way: + 7 can't overflow
  int16_t dx2[W];
  for (int i = 0; i < W; i++) { float d = (i - cx) / rx; dx2[i] = (int16_t)(d * d * 1024); }
  for (int j = 0; j < h; j++) {
    float d = (y0 + j - cy) / ry;
    int dy2 = (int)(d * d * 1024);
    const uint8_t* bay = BAYER[(y0 + j) & 3];
    uint16_t* p = buf + j * W;
    for (int i = 0; i < W; i++) {
      int q = dx2[i] + dy2;
      Rgb c = shade[q >= 1024 ? 0 : FALL[q >> 1] * strength >> 8];
      int k = bay[i & 3];
      p[i] = pack({ (uint8_t)(c.r + (k >> 1)), (uint8_t)(c.g + (k >> 2)), (uint8_t)(c.b + (k >> 1)) });
    }
  }
}

void Gfx::line(Pt a, Pt b, float w, Rgb c) {
  const float r = w / 2, lim = r + 0.5f, vx = b.x - a.x, vy = b.y - a.y, len2 = vx * vx + vy * vy;
  const float inv = len2 > 0 ? 1 / len2 : 0, slant = fabsf(vy) > 0.01f ? 1 / vy : 0, reach = lim * sqrtf(len2) * fabsf(slant);
  const float left = fminf(a.x, b.x) - lim, right = fmaxf(a.x, b.x) + lim;
  int ya = clampi((int)floorf(fminf(a.y, b.y) - lim), y0, y0 + h), yb = clampi((int)ceilf(fmaxf(a.y, b.y) + lim), y0 - 1, y0 + h - 1);
  for (int y = ya; y <= yb; y++) {
    float py = y + 0.5f - a.y, lo = left, hi = right;
    if (slant != 0) {   // only the part of the row near the line, not its whole bounding box
      float mid = a.x + py * vx * slant;
      lo = fmaxf(lo, mid - reach);
      hi = fminf(hi, mid + reach);
    }
    int xa = clampi((int)floorf(lo) - 1, 0, W), xb = clampi((int)ceilf(hi), -1, W - 1);
    for (int x = xa; x <= xb; x++) {
      float px = x + 0.5f - a.x, t = (px * vx + py * vy) * inv;
      t = t < 0 ? 0 : t > 1 ? 1 : t;
      float dx = px - t * vx, dy = py - t * vy, d2 = dx * dx + dy * dy;
      if (d2 < lim * lim) put(x, y, c, cover(lim - sqrtf(d2)));
    }
  }
}

void Gfx::path(const Pt* p, int n, float w, Rgb c, bool close) {
  for (int i = 0; i + 1 < n; i++) line(p[i], p[i + 1], w, c);
  if (close && n > 2) line(p[n - 1], p[0], w, c);
}

void Gfx::poly(const Pt* p, int n, Rgb c) {   // even-odd, 4 x 4 samples a pixel
  float lo = p[0].y, hi = p[0].y;
  for (int i = 1; i < n; i++) { lo = fminf(lo, p[i].y); hi = fmaxf(hi, p[i].y); }
  int ya = clampi((int)floorf(lo), y0, y0 + h), yb = clampi((int)ceilf(hi), y0 - 1, y0 + h - 1);
  uint8_t acc[W];
  for (int y = ya; y <= yb; y++) {
    memset(acc, 0, sizeof(acc));
    for (int s = 0; s < 4; s++) {
      float sy = y + (s + 0.5f) / 4, xs[16];
      int k = 0;
      for (int i = 0; i < n && k < 16; i++) {
        Pt a = p[i], b = p[(i + 1) % n];
        if ((a.y > sy) != (b.y > sy)) xs[k++] = a.x + (sy - a.y) * (b.x - a.x) / (b.y - a.y);
      }
      for (int i = 1; i < k; i++) for (int j = i; j > 0 && xs[j] < xs[j - 1]; j--) { float t = xs[j]; xs[j] = xs[j - 1]; xs[j - 1] = t; }
      for (int i = 0; i + 1 < k; i += 2) {
        int q0 = clampi((int)ceilf(xs[i] * 4 - 0.5f), 0, W * 4), q1 = clampi((int)ceilf(xs[i + 1] * 4 - 0.5f), 0, W * 4);
        for (int q = q0; q < q1; q++) acc[q >> 2]++;
      }
    }
    for (int x = 0; x < W; x++) if (acc[x]) put(x, y, c, acc[x] * 16);
  }
}

void Gfx::disc(float x, float y, float r, Rgb c) { line({ x, y }, { x, y }, r * 2, c); }

void Gfx::ring(float cx, float cy, float r, float w, Rgb c) { arc(cx, cy, r, w, 0, 360, c); }

void Gfx::arc(float cx, float cy, float r, float w, float from, float to, Rgb c) {
  float o = r + w / 2 + 1;
  int xa = clampi((int)(cx - o), 0, W), xb = clampi((int)(cx + o), -1, W - 1);
  int ya = clampi((int)(cy - o), y0, y0 + h), yb = clampi((int)(cy + o), y0 - 1, y0 + h - 1);
  for (int y = ya; y <= yb; y++) for (int x = xa; x <= xb; x++) {
    float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
    int a = cover(w / 2 + 0.5f - fabsf(sqrtf(dx * dx + dy * dy) - r));
    if (!a) continue;
    if (to - from < 360) {
      float deg = atan2f(dy, dx) * 57.29578f;
      if (deg < 0) deg += 360;
      if (deg < from || deg > to) continue;
    }
    put(x, y, c, a);
  }
}

// ---- text ----

uint32_t utf8Next(const char*& s) {
  uint8_t c = *s;
  if (!c) return 0;
  s++;
  if (c < 0x80) return c;
  int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
  uint32_t v = more == 3 ? c & 7 : more == 2 ? c & 15 : more == 1 ? c & 31 : '?';
  while (more-- && ((uint8_t)*s & 0xC0) == 0x80) v = v << 6 | ((uint8_t)*s++ & 63);
  return v;
}

static const Glyph* find(const Font& f, uint32_t code) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    int m = (lo + hi) / 2;
    if (f.glyphs[m].code == code) return &f.glyphs[m];
    if (f.glyphs[m].code < code) lo = m + 1; else hi = m - 1;
  }
  return code == '?' ? nullptr : find(f, '?');   // emoji and other scripts
}

static int width4(const Font& f, const char* s, const char* end) {
  int w = 0;
  while (s < end) {
    const Glyph* g = find(f, utf8Next(s));
    if (g) w += g->adv;
  }
  return w;
}

int textWidth(const Font& f, const char* s, int bytes) {
  return (width4(f, s, s + (bytes < 0 ? (int)strlen(s) : bytes)) + 3) / 4;
}

int fitBytes(const Font& f, const char* s, int width) {
  const char* p = s;
  int w = 0;
  while (*p) {
    const char* q = p;
    const Glyph* g = find(f, utf8Next(q));
    if (g) w += g->adv;
    if (w > width * 4) break;
    p = q;
  }
  return p - s;
}

int wrapBytes(const Font& f, const char* s, int width) {
  int n = fitBytes(f, s, width);
  if (!s[n]) return n;
  if (n == 0) { const char* p = s; utf8Next(p); return p - s; }   // never stuck
  if (s[n] == ' ') return n;
  for (int i = n; i > n / 3; i--) if (s[i - 1] == ' ') return i;
  return n;
}

int Gfx::text(const Font& f, int x, int y, const char* s, Rgb c, Align al, int max_w, int bytes) {
  if (max_w < 0) return 0;
  const char* end = s + (bytes < 0 ? (int)strlen(s) : bytes);
  int w = (width4(f, s, end) + 3) / 4;
  bool cut = max_w > 0 && w > max_w;
  const int dots = cut ? textWidth(f, "…") : 0;
  if (cut) {
    end = s + fitBytes(f, s, max_w - dots);
    while (end > s && end[-1] == ' ') end--;
    w = (width4(f, s, end) + 3) / 4 + dots;
  }
  if (al == RIGHT) x -= w; else if (al == CENTER) x -= w / 2;
  if (y - 3 > y0 + h || y + f.asc + f.desc < y0) return w;   // accents rise up to 3 px above the line box
  int pen = x * 4;
  const char* tail = "…";
  for (;;) {
    if (s >= end) {
      if (!cut) break;
      cut = false;
      s = tail;
      end = tail + strlen(tail);
    }
    const Glyph* g = find(f, utf8Next(s));
    if (!g) continue;
    int gx = ((pen + 2) >> 2) + g->x, stride = (g->w + 1) / 2;
    for (int j = 0; j < g->h; j++) {
      int sy = y + g->y + j;
      if (sy < y0 || sy >= y0 + h) continue;
      const uint8_t* row = f.data + g->off + j * stride;
      for (int i = 0; i < g->w; i++) {
        int v = i & 1 ? row[i >> 1] & 15 : row[i >> 1] >> 4;
        if (v) put(gx + i, sy, c, v * 256 / 15);
      }
    }
    pen += g->adv;
  }
  return w;
}

}  // namespace hall
