#pragma once
// The Hall's drawing engine: antialiased text, lines and shapes into a strip of an RGB565 screen. No hardware
// headers, so tests/hall renders the same pixels on a computer. A frame is drawn in strips (no PSRAM: 22 KB
// instead of 65), so draw code must be repeatable and must not change state.
#include <stdint.h>

namespace hall {

constexpr int W = 240, H = 135, BAND_H = 45;

struct Rgb { uint8_t r, g, b; };
constexpr uint8_t lerp8(int a, int b, int t) { return a + (b - a) * t / 256; }
constexpr Rgb mix(Rgb a, Rgb b, int t) { return { lerp8(a.r, b.r, t), lerp8(a.g, b.g, t), lerp8(a.b, b.b, t) }; }   // t 0..256

struct Glyph { uint16_t code, off; int8_t x, y; uint8_t w, h; uint16_t adv; };   // adv in quarter pixels
struct Font { const uint8_t* data; const Glyph* glyphs; uint16_t count; int8_t asc, desc; };
extern const Font HERO, FIGURE, TITLE, STRONG, BODY, LABEL, SMALL, PIXEL;

enum Align { LEFT, RIGHT, CENTER };
struct Pt { float x, y; };

uint32_t utf8Next(const char*& s);                     // 0 at the end
int textWidth(const Font& f, const char* s, int bytes = -1);
int fitBytes(const Font& f, const char* s, int width);    // bytes of s that fit in width, whole characters
int wrapBytes(const Font& f, const char* s, int width);   // the same, broken at a space when there is one

struct Gfx {
  uint16_t* buf;   // W x h pixels, byte-swapped RGB565 (what the display takes)
  int y0, h;       // the strip: screen rows y0 .. y0 + h - 1

  void put(int x, int y, Rgb c, int a = 256);   // a 0..256
  void fill(Rgb c);
  void rect(int x, int y, int w, int h, Rgb c, int a = 256);
  void glow(Rgb base, Rgb light, float cx, float cy, float rx, float ry, int strength);   // whole strip, dithered
  void line(Pt a, Pt b, float w, Rgb c);
  void path(const Pt* p, int n, float w, Rgb c, bool close = false);
  void poly(const Pt* p, int n, Rgb c);
  void disc(float x, float y, float r, Rgb c);
  void ring(float x, float y, float r, float w, Rgb c);
  void arc(float x, float y, float r, float w, float from, float to, Rgb c);   // degrees, clockwise from east
  // y = top of the line box; returns the width. max_w: cut with "…" beyond it; 0 = no limit, negative = no room, draw nothing
  int text(const Font& f, int x, int y, const char* s, Rgb c, Align al = LEFT, int max_w = 0, int bytes = -1);
};

}  // namespace hall
