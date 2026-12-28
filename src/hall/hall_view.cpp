#include "hall_view.h"
#include <initializer_list>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "about_qr.inc"

namespace hall {

const char* const APP_NAMES[APPS] = { "Mesh", "Check-in", "Trail", "Library", "Stores", "Tools", "Settings" };
static const Rgb COLORS[APPS] = { { 126, 202, 232 }, { 238, 132, 108 }, { 146, 200, 128 }, { 186, 164, 236 },
                                  { 236, 166, 66 }, { 96, 208, 182 }, { 176, 190, 202 } };
static int room(int w) { return w > 0 ? w : -1; }   // for text(): a gap of nothing is not "no limit"
Rgb appColor(App a) { return COLORS[a]; }

void drawIcon(Gfx& g, App a, float x, float y, float r, Rgb c, Rgb bg) {
  const bool dock = r <= 6;   // 11 px: fewer, crisper strokes
  float w = dock ? 1.2f : fmaxf(1.3f, r / 9);
  auto P = [&](float px, float py) { return Pt{ x + px * r, y + py * r }; };
  switch (a) {
    case MESH: {   // a peregrine, wings out
      const Pt body[] = { P(-1, -.55f), P(-.35f, -.35f), P(0, .02f), P(.35f, -.35f), P(1, -.55f), P(.62f, .05f), P(.2f, .32f),
                          P(.16f, .75f), P(0, .95f), P(-.16f, .75f), P(-.2f, .32f), P(-.62f, .05f) };
      const Pt head[] = { P(-.12f, 0), P(0, -.5f), P(.12f, 0) };
      g.poly(body, 12, c);
      g.poly(head, 3, c);
      break;
    }
    case CHECKIN: {   // a shield with a tick
      const Pt sh[] = { P(0, -.95f), P(.8f, -.62f), P(.74f, .2f), P(0, .95f), P(-.74f, .2f), P(-.8f, -.62f) };
      const Pt tick[] = { P(-.36f, 0), P(-.08f, .3f), P(.4f, -.32f) };
      g.path(sh, 6, w, c, true);
      g.path(tick, 3, w * 1.1f, c);
      break;
    }
    case TRAIL: {
      g.ring(x, y, r * .95f, w, c);
      const Pt n[] = { P(.5f, -.55f), P(.16f, .2f), P(-.16f, -.16f) }, s[] = { P(-.5f, .55f), P(-.16f, -.2f), P(.16f, .16f) };
      g.poly(n, 3, c);
      g.poly(s, 3, mix(c, bg, 140));
      break;
    }
    case LIBRARY: {   // an open book
      const Pt l[] = { P(-.9f, -.6f), P(-.1f, -.4f), P(-.1f, .75f), P(-.9f, .55f) }, q[] = { P(.9f, -.6f), P(.1f, -.4f), P(.1f, .75f), P(.9f, .55f) };
      g.path(l, 4, w, c, true);
      g.path(q, 4, w, c, true);
      break;
    }
    case STORES: {   // a jar
      const Pt jar[] = { P(-.5f, -.5f), P(-.66f, -.24f), P(-.66f, .74f), P(-.5f, .9f), P(.5f, .9f), P(.66f, .74f), P(.66f, -.24f), P(.5f, -.5f) };
      g.path(jar, 8, w, c, true);
      g.line(P(-.52f, -.8f), P(.52f, -.8f), w * 1.5f, c);
      g.line(P(-.62f, .22f), P(.62f, .22f), w, c);
      break;
    }
    case TOOLS: {   // a lantern
      const Pt body[] = { P(-.45f, -.35f), P(.45f, -.35f), P(.6f, .7f), P(-.6f, .7f) };
      const Pt flame[] = { P(0, -.18f), P(.2f, .2f), P(0, .5f), P(-.2f, .2f) };
      g.path(body, 4, w, c, true);
      g.arc(x, y - r * .4f, r * .42f, w, 180, 360, c);
      g.poly(flame, 4, c);
      g.line(P(-.7f, .92f), P(.7f, .92f), w, c);
      break;
    }
    default: {   // settings: three sliders
      const float at[] = { .35f, -.4f, .1f };
      if (dock) {
        for (int i = 0; i < 3; i++) {
          int yy = (int)y - 3 + i * 3;
          g.rect((int)x - 5, yy, 10, 1, mix(c, bg, 90));
          g.rect((int)(x + at[i] * 8) - 1, yy, 3, 1, c);
          g.rect((int)(x + at[i] * 8), yy - 1, 1, 3, c);
        }
        break;
      }
      for (int i = 0; i < 3; i++) {
        float v = -.6f + i * .6f;
        g.line(P(-.85f, v), P(.85f, v), w, c);
        g.disc(x + at[i] * r, y + v * r, r * .2f + .5f, c);
      }
    }
  }
}

static void drawBattery(Gfx& g, int x, int y, int pct) {
  Rgb c = pct <= 10 ? WARN : INK;
  g.rect(x, y, 14, 1, c); g.rect(x, y + 6, 14, 1, c);
  g.rect(x, y, 1, 7, c); g.rect(x + 13, y, 1, 7, c);
  g.rect(x + 14, y + 2, 1, 3, c);
  g.rect(x + 2, y + 2, 1 + pct * 9 / 100, 3, c);
}

void drawHome(Gfx& g, const Status& s, const Home& m) {
  const Rgb c = COLORS[m.app];
  const float cx = m.title ? 203 : 182, cy = 78;   // clear of the long name at start-up
  g.glow(SLATE, c, cx, cy, 125, 85, 77);
  for (int i = 8; i > 0; i--) {   // the hall: gabled arches receding to a point; walking brings them past you
    float d = i + m.walk * 3, f = d * 13 + 4 + m.walk * m.walk * d * d * 3;
    int k = 26 + (int)(14 * (7 - d));
    if (k > 110) k = 110;
    if (d > 7) k = k * (int)(256 * fmaxf(0, 8 - d)) / 256;
    if (k <= 0 || f > 330) continue;
    const Pt a[] = { { cx - f, cy + f * .62f }, { cx - f, cy - f * .12f }, { cx, cy - f * .85f }, { cx + f, cy - f * .12f }, { cx + f, cy + f * .62f } };
    g.path(a, 5, 1.3f, mix(SLATE, c, k));
  }
  for (float a : { -95.f, -38.f, 38.f, 95.f }) g.line({ cx + a * .17f, cy + 11 }, { cx + a, cy + 59 }, 1, mix(SLATE, c, 41));

  float away = fabsf(m.slide);
  if (away < 1) drawIcon(g, m.app, cx + m.slide * 28, cy - 2, 25 * (1 + m.walk * .8f), mix(c, SLATE, (int)(256 * away)), SLATE);

  if (!m.title) {
  g.text(PIXEL, 7, 4, PRODUCT_NAME, mix(c, SLATE, 40));
  int left = 0;   // the figures push the rest along
  if (s.pct) {
    char t[6];
    snprintf(t, sizeof(t), "%d%%", s.batt);
    left = g.text(PIXEL, 194, 4, t, s.batt <= 10 ? WARN : INK, RIGHT) + 3;
  }
  if (s.link[0]) g.text(PIXEL, 149 - left, 4, s.link, DIM, RIGHT);
  for (int i = 0; i < 4; i++) g.rect(155 - left + i * 3, 11 - i * 2, 2, 2 + i * 2, i < s.bars ? INK : Rgb{ 80, 95, 108 });
  if (s.bars < 0) g.line({ 154.f - left, 13 }, { 167.f - left, 4 }, 1.3f, WARN);
  drawBattery(g, 176 - left, 6, s.batt);
  g.text(PIXEL, 233, 4, s.clock, INK, RIGHT);
  }

  int dx = (int)(m.slide * 40), fade = (int)(256 * away);
  g.text(HERO, 7 + dx, 24, m.title ? m.title : APP_NAMES[m.app], mix(INK, SLATE, fade));
  g.text(BODY, 8 + dx, 77, m.headline, mix(m.alert ? WARN : c, SLATE, fade), LEFT, m.title ? 165 : 146);
  g.text(LABEL, 8 + dx, 95, m.detail, mix(DIM, SLATE, fade), LEFT, m.title ? 165 : 146);

  for (int i = 0; i < APPS && !m.title; i++) {
    float x = 14 + i * 19 + (i == SETTINGS ? 7 : 0);
    Rgb ic = i == m.app ? c : Rgb{ 120, 140, 156 };
    drawIcon(g, (App)i, x, 122, 5.5f, ic, SLATE);
    if (m.badges >> i & 1 && i != m.app) g.disc(x + 7, 116, 1.8f, COLORS[i]);
    if (i == m.app) g.line({ x - 6, 132 }, { x + 6, 132 }, 1.5f, c);
  }
}

void drawHeader(Gfx& g, App a, const char* title, const char* right) {
  const Rgb c = COLORS[a];
  g.fill(SLATE);
  drawIcon(g, a, 14, 11, 7, c, SLATE);
  int rw = right && right[0] ? g.text(LABEL, W - M, 3, right, c, RIGHT, 110) + 8 : 0;
  g.text(TITLE, 27, 0, title, INK, LEFT, room(W - 27 - M - rw));
  g.rect(0, 21, W, 1, mix(SLATE, c, 115));
}

void drawFooter(Gfx& g, const char* left, const char* right) {
  int rw = right ? g.text(LABEL, W - M, FOOT_Y, right, DIM, RIGHT) + 8 : 0;
  g.text(LABEL, M, FOOT_Y, left, DIM, LEFT, room(W - 2 * M - rw));
}

void drawToast(Gfx& g, App a, const char* title, const char* text, float drop) {
  int y = (int)((drop - 1) * 24);
  g.rect(0, y, W, 22, COLORS[a]);
  g.rect(0, y + 22, W, 1, SLATE);
  drawIcon(g, a, 14, y + 11, 7, SLATE, COLORS[a]);
  int x = 27;
  if (title && title[0]) x += g.text(STRONG, x, y + 2, title, SLATE, LEFT, 80) + 9;
  g.text(LABEL, x, y + 2, text, SLATE, LEFT, room(W - x - M));
}

void drawList(Gfx& g, App a, const Row* rows, int n, int sel) {
  const Rgb c = COLORS[a];
  for (int i = 0; i < n && i < LIST_ROWS; i++) {
    int y = CONTENT_Y + i * 19;
    if (i == sel) { g.rect(0, y, W, 19, mix(SLATE, c, 62)); g.rect(0, y, 3, 19, c); }
    const Row& r = rows[i];
    int rw = 0;
    if (r.count) {   // unread: a filled pill
      char t[5];
      snprintf(t, sizeof(t), "%d", r.count);
      int w = textWidth(STRONG, t) + 10;
      g.line({ W - M - w + 7.f, y + 9.5f }, { W - M - 7.f, y + 9.5f }, 14, c);
      g.text(STRONG, W - M - w / 2, y + 1, t, SLATE, CENTER);
      rw = w + 8;
    } else if (r.value && r.value[0]) {
      rw = g.text(LABEL, W - M, y + 1, r.value, i == sel ? c : DIM, RIGHT, 120) + 8;
    }
    g.text(r.count ? TITLE : BODY, M + 3, y - (r.count ? 1 : 0), r.name, r.warn ? WARN : INK, LEFT, room(W - M - 11 - rw));
  }
}

void drawBig(Gfx& g, App a, const Big& m) {
  const Rgb c = m.warn ? WARN : INK;
  const Font& f = textWidth(HERO, m.figure) <= W - 2 * M ? HERO : TITLE;
  g.text(f, W / 2, &f == &HERO ? 16 : 32, m.figure, c, CENTER);
  for (int i = 0; i < 3; i++) if (m.line[i]) g.text(BODY, W / 2, 66 + i * 15, m.line[i], i ? DIM : COLORS[a], CENTER, W - 2 * M);
}
void drawNotice(Gfx& g, bool first) {
  drawHeader(g, SETTINGS, "At your own risk", NULL);
  static const char* const T[] = { "Test firmware. No warranty, no liability.", "It can fail when you need it most.", "Guides are general information, not medical",
                                   "advice. No doctor has checked them.", "In danger, call 999, 112 or 911 if you can." };
  for (int i = 0; i < 5; i++) g.text(LABEL, M, 26 + i * 18, T[i], i == 4 ? WARN : INK, LEFT, W - 2 * M);
  drawFooter(g, first ? "More on the GitHub page" : "Full text on GitHub", first ? "Enter: I understand" : "Enter: about");
}
void drawAbout(Gfx& g, const char* version, bool credits) {
  drawHeader(g, SETTINGS, credits ? "Credits" : PRODUCT_TITLE, version);
  if (credits) {
    static const Row R[] = { { PRODUCT_TITLE, "paneraiguy", NULL, 0, false }, { "Built on", "zbruceli's MeshCore app", NULL, 0, false },
                             { "Mesh engine", "MeshCore, meshcore.io", NULL, 0, false }, { "Maps", "OpenStreetMap (ODbL)", NULL, 0, false },
                             { "Fonts", "Barlow, Silkscreen", NULL, 0, false } };
    drawList(g, SETTINGS, R, 5, -1);
    drawFooter(g, "Guides: see each", "Enter: risk notice");
    return;
  }
  const int px = 3, side = QR_SIZE * px, x0 = W - side - 8, y0 = 26;
  g.rect(x0 - 5, y0 - 4, side + 10, side + 8, INK);
  for (int r = 0; r < QR_SIZE; r++) for (int c = 0; c < QR_SIZE; c++) if (QR_ROWS[r] >> (QR_SIZE - 1 - c) & 1) g.rect(x0 + c * px, y0 + r * px, px, px, { 0, 0, 0 });
  static const char* const T[] = { "Open source (MIT).", "Fork it, make it yours.", "Bugs, ideas, feedback:", "open an issue there." };
  for (int i = 0; i < 4; i++) g.text(LABEL, M, 26 + i * 18, T[i], i < 2 ? INK : DIM, LEFT, x0 - 12 - M);
  g.text(LABEL, M, 101, "Enter: credits", DIM);
  g.text(LABEL, M, 118, "github.com/paneraiguy/peregrine", COLORS[SETTINGS]);
}

void drawFacts(Gfx& g, App a, const Row* rows, int n) {
  for (int i = 0; i < n && i < 4; i++) {
    const Row& r = rows[i];
    int y = CONTENT_Y + 1 + i * 23;
    int vw = r.value ? g.text(TITLE, W - M, y, r.value, r.warn ? WARN : INK, RIGHT, 130) : 0;
    int nw = g.text(TITLE, M, y, r.name, INK, LEFT, 90);
    int x = M + (nw > 52 ? nw + 8 : 60);
    if (r.note) g.text(LABEL, x, y + 2, r.note, r.warn ? WARN : DIM, LEFT, room(W - M - vw - 8 - x));
    g.rect(M, y + 21, W - 2 * M, 1, mix(SLATE, r.warn ? WARN : COLORS[a], 70));
  }
}

int drawText(Gfx& g, const char* text, int top) {
  const char* at[24];
  int n = 0;
  for (const char* p = text; *p && n < 24;) {
    at[n++] = p;
    p += wrapBytes(BODY, p, W - 2 * M);
    while (*p == ' ') p++;
  }
  if (top > n - 5) top = n - 5;
  if (top < 0) top = 0;
  for (int i = top; i < n && i < top + 5; i++) g.text(BODY, M, 25 + (i - top) * 18, at[i], INK, LEFT, 0, wrapBytes(BODY, at[i], W - 2 * M));
  return top;
}
void drawEmpty(Gfx& g, App a, const char* title, const char* text) {
  drawIcon(g, a, W / 2, 46, 15, mix(COLORS[a], SLATE, 90), SLATE);
  g.text(TITLE, W / 2, 64, title, INK, CENTER, W - 2 * M);
  int y = 85;
  for (const char* p = text; *p && y < 110; y += 15) {
    int k = wrapBytes(LABEL, p, W - 2 * M);
    g.text(LABEL, W / 2, y, p, DIM, CENTER, 0, k);
    p += k;
    while (*p == ' ') p++;
  }
}

// ---- chat ----

constexpr int LINE_H = 16, COMPOSE_LH = 17;

int chatLayout(const ChatMsg* m, int n, ChatLine* out, int max) {
  int k = 0;
  for (int i = 0; i < n && k < max; i++) {
    ChatLine tmp[CHAT_LINES];   // a message can be 160 words of one letter, at worst
    int t = 0;
    tmp[t++] = { "", 0, (int8_t)i, true };
    for (const char* p = m[i].text; *p && t < CHAT_LINES;) {
      int b = wrapBytes(BODY, p, W - 2 * M);
      tmp[t++] = { p, (uint8_t)b, (int8_t)i, false };
      p += b;
      while (*p == ' ') p++;
    }
    while (t > 0 && k < max) out[k++] = tmp[--t];
  }
  return k;
}

int composeLines(const char* text) {
  int n = 0;
  for (const char* p = text; *p && n < 3; n++) p += wrapBytes(BODY, p, W - 2 * M - 4);
  return n ? n : 1;
}

int chatVisible(int compose) { return (H - 7 - compose * COMPOSE_LH - 4 - CONTENT_Y) / LINE_H; }

void drawChat(Gfx& g, const ChatMsg* m, const ChatLine* lines, int n, int scroll, const char* text, bool caret) {
  const Rgb c = COLORS[MESH];
  int comp = composeLines(text), top = H - 7 - comp * COMPOSE_LH, vis = chatVisible(comp);
  for (int r = 0; r < vis && scroll + r < n; r++) {
    const ChatLine& l = lines[scroll + r];
    const ChatMsg& q = m[l.msg];
    int y = top - 4 - (r + 1) * LINE_H;
    if (!l.head) { g.text(BODY, M, y - 1, l.s, INK, LEFT, 0, l.len); continue; }
    int tw = g.text(SMALL, W - M, y + 2, q.time, DIM, RIGHT);
    int w = g.text(STRONG, M, y, q.sender, q.out ? DIM : c, LEFT, 120);
    if (q.state && q.state[0]) g.text(SMALL, M + w + 7, y + 2, q.state, q.failed ? WARN : q.out ? c : DIM, LEFT, room(W - 2 * M - w - tw - 14));
  }
  g.rect(0, top, W, H - top, PANEL);
  int used = 0;
  for (const char* p = text; *p; used++) p += wrapBytes(BODY, p, W - 2 * M - 4);
  for (int skip = used - 3; skip > 0; skip--) text += wrapBytes(BODY, text, W - 2 * M - 4);   // the last three lines
  int y = top + 3, x = M;
  if (!*text) g.text(BODY, M + 6, y - 1, "Type, or Enter for quick replies", DIM);
  for (const char* p = text; *p;) {
    int b = wrapBytes(BODY, p, W - 2 * M - 4);
    x = M + g.text(BODY, M, y - 1, p, INK, LEFT, 0, b);
    p += b;
    if (*p) y += COMPOSE_LH;
  }
  if (caret) g.rect(x + (*text ? 1 : 0), y + 1, 2, 14, c);
}

void chatHint(char* out, int size, const char* clock, int scroll, int len, int max_len) {
  const char* newer = scroll > 0 ? "newer below" : "";
  if (len > max_len - 40) snprintf(out, size, "%d left%s%s", max_len - len, *newer ? "  " : "", newer);
  else snprintf(out, size, "%s", *newer ? newer : clock);
}

// ---- field pages ----

void drawGuide(Gfx& g, const Guide& m) {
  const Rgb c = COLORS[TRAIL];
  const float cx = 56, cy = 70, r = 38;
  g.ring(cx, cy, r, 1.6f, mix(SLATE, c, 120));
  if (m.arrow) {
    float a = m.rel * 0.0174533f, s = sinf(a), k = cosf(a);
    auto P = [&](float x, float y) { return Pt{ cx + x * k - y * s, cy + x * s + y * k }; };
    const Pt arrow[] = { P(0, -30), P(19, 20), P(0, 9), P(-19, 20) };
    g.poly(arrow, 4, c);
  } else {
    g.text(LABEL, cx, cy - 17, "Walk to", DIM, CENTER);
    g.text(LABEL, cx, cy - 2, "aim", DIM, CENTER);
  }
  g.text(TITLE, 112, 24, m.name, c, LEFT, W - 112 - M);
  int w = g.text(FIGURE, 112, 38, m.dist, INK);
  g.text(TITLE, 112 + w + 4, 55, m.unit, DIM);
  g.text(BODY, 112, 78, m.compass, INK, LEFT, W - 112 - M);
  g.text(LABEL, 112, 96, m.note, DIM, LEFT, W - 112 - M);
}

void drawSupplies(Gfx& g, const Supplies& m) {
  const Rgb c = COLORS[STORES];
  char t[24];
  snprintf(t, sizeof(t), "%d", m.hold > 999 ? 999 : m.hold);
  int w = g.text(FIGURE, M, 18, t, m.hold < 3 ? WARN : INK);
  g.text(TITLE, M + w + 5, 35, m.hold == 1 ? "day" : "days", DIM);
  snprintf(t, sizeof(t), "Water %d", m.water);
  g.text(LABEL, W - M, 25, t, m.water_first ? c : DIM, RIGHT);
  snprintf(t, sizeof(t), "Food %d", m.food);
  g.text(LABEL, W - M, 40, t, m.water_first ? DIM : c, RIGHT);
  for (int i = 0; i < m.n && i < SUPPLY_ROWS; i++) {
    const Row& r = m.rows[i];
    int y = 58 + i * 19;
    if (i == m.sel) { g.rect(0, y, W, 19, mix(SLATE, c, 62)); g.rect(0, y, 3, 19, c); }
    int rw = g.text(LABEL, W - M, y + 1, r.value, r.warn ? WARN : i == m.sel ? c : DIM, RIGHT, 110) + 8;
    g.text(BODY, M + 3, y, r.name, INK, LEFT, room(W - M - 11 - rw));
  }
}

void drawSky(Gfx& g, const Sky& m) {
  const Rgb c = COLORS[TOOLS], sun = COLORS[STORES];
  g.text(LABEL, M, 25, "Sunrise", DIM);
  g.text(FIGURE, M, 32, m.rise, INK);
  g.text(LABEL, 92, 25, "Sunset", DIM);
  g.text(FIGURE, 92, 32, m.set, INK);
  g.text(BODY, M, 72, m.left, sun, LEFT, 160);
  g.text(BODY, M, 91, m.moon, INK, LEFT, 160);
  const float cx = 204, cy = 72, r = 24;   // the moon, lit side to the right while waxing (as seen from the north)
  g.disc(cx, cy, r, mix(SLATE, c, 50));
  Pt p[34];
  float k = 1 - m.lit / 50.f;   // 1 new .. -1 full: how far the edge of the shadow bulges
  for (int i = 0; i < 17; i++) {
    float a = 3.14159265f * i / 16, y = -cosf(a) * r, x = sinf(a) * r;
    p[i] = { cx + (m.waxing ? x : -x), cy + y };
    p[33 - i] = { cx + (m.waxing ? x : -x) * k, cy + y };
  }
  if (m.lit > 1) g.poly(p, 34, { 226, 230, 220 });
}

void drawLock(Gfx& g, const Lock& m) {
  const Rgb c = COLORS[MESH];
  g.fill(SLATE);
  g.text(PIXEL, 7, 4, PRODUCT_NAME, mix(c, SLATE, 40));
  g.text(PIXEL, 233, 4, m.clock, INK, RIGHT);
  g.text(TITLE, W / 2, 32, "Locked", INK, CENTER);
  float x = W / 2.f - (m.len - 1) * 10;
  for (int i = 0; i < m.len; i++) if (i < m.typed) g.disc(x + i * 20, 70, 5, c); else g.ring(x + i * 20, 70, 5, 1.4f, mix(SLATE, c, 130));
  g.text(LABEL, W / 2, 88, m.note, m.warn ? WARN : DIM, CENTER, W - 2 * M);
  if (m.unread) {
    char t[24];
    snprintf(t, sizeof(t), m.unread == 1 ? "1 new message" : "%d new messages", m.unread);
    g.text(LABEL, W / 2, 112, t, c, CENTER);
  }
}

void drawPeople(Gfx& g, const Me& me, const Row* rows, int n, int sel) {
  const Rgb c = COLORS[CHECKIN];
  g.text(TITLE, M, 22, me.headline, me.warn ? WARN : INK, LEFT, W - 2 * M);
  g.text(LABEL, M, 40, me.detail, DIM, LEFT, W - 2 * M);
  g.rect(M, 57, W - 2 * M, 1, mix(SLATE, c, 70));
  for (int i = 0; i < n && i < PEOPLE_ROWS; i++) {
    const Row& r = rows[i];
    int y = 59 + i * 19;
    if (i == sel) { g.rect(0, y, W, 19, mix(SLATE, c, 62)); g.rect(0, y, 3, 19, c); }
    int rw = g.text(LABEL, W - M, y + 1, r.value, r.warn ? WARN : i == sel ? c : DIM, RIGHT, 130) + 8;
    g.text(BODY, M + 3, y, r.name, r.warn ? WARN : INK, LEFT, room(W - M - 11 - rw));
  }
}

static const Font& readFont(library::Style s) { return s == library::TITLE ? TITLE : s == library::HEADING ? STRONG : BODY; }
static int readIndent(library::Style s) { return s == library::BULLET ? 11 : s == library::STEP ? 15 : s == library::WARNING ? 9 : 0; }

int readWrap(library::Style s, const char* text, bool first) {
  int in = readIndent(s);
  if (s == library::STEP && first) in = 0;   // the number hangs in the margin
  return wrapBytes(readFont(s), text, W - 2 * M - in);
}

void drawReader(Gfx& g, const char* text, const library::Line* l, int n, int top) {
  const Rgb c = COLORS[LIBRARY];
  for (int i = 0; i < READ_ROWS && top + i < n; i++) {
    const library::Line& q = l[top + i];
    if (q.style == library::BLANK) continue;
    int y = CONTENT_Y + i * 16, in = readIndent(q.style);
    if (q.style == library::STEP && q.first) in = 0;
    if (q.style == library::BULLET && q.first) g.disc(M + 3, y + 9, 1.8f, c);
    if (q.style == library::WARNING) g.rect(M, y + 1, 3, 15, WARN);
    g.text(readFont(q.style), M + in, y - (q.style == library::HEADING ? 0 : 1), text + q.off,
           q.style == library::HEADING ? c : q.style == library::WARNING ? WARN : INK, LEFT, 0, q.len);
  }
}

static const Rgb MAP[16] = { { 30, 42, 54 }, { 38, 84, 124 }, { 38, 70, 54 }, { 52, 62, 72 }, { 84, 94, 104 }, { 168, 140, 96 }, { 150, 162, 172 }, { 214, 198, 130 },
                             { 236, 166, 66 }, { 238, 132, 108 }, { 130, 120, 150 }, { 120, 96, 140 }, { 90, 80, 64 }, { 240, 244, 246 }, { 18, 26, 34 }, { 96, 220, 190 } };
Rgb mapColor(int i) { return MAP[i & 15]; }

void mapRow(Gfx& g, int x, int y, const uint8_t* nib, int first, int count) {
  for (int i = 0; i < count; i++) {
    int k = first + i;
    g.put(x + i, y, MAP[k & 1 ? nib[k >> 1] & 15 : nib[k >> 1] >> 4]);
  }
}

void drawMark(Gfx& g, float x, float y, Mark kind, const char* label) {
  const Rgb c = kind == M_ME ? INK : kind == M_HELP ? WARN : kind == M_PERSON ? COLORS[CHECKIN] : COLORS[TRAIL];
  g.disc(x, y, kind == M_ME ? 5.5f : 4.5f, SLATE);
  if (kind == M_ME) { g.ring(x, y, 4, 1.6f, c); g.disc(x, y, 1.6f, COLORS[TRAIL]); } else g.disc(x, y, 3.2f, c);
  if (label && label[0]) {
    int w = textWidth(SMALL, label), lx = x + 8 + w > W ? (int)x - 8 - w : (int)x + 7;
    g.rect(lx - 2, (int)y - 7, w + 4, 14, SLATE, 190);
    g.text(SMALL, lx, (int)y - 8, label, c);
  }
}

void drawScale(Gfx& g, double mpp) {   // a round distance, 25 to 60 px wide
  static const int STEPS[] = { 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000, 100000 };
  int m = STEPS[0];
  for (int s : STEPS) if (s / mpp <= 60) m = s;
  int w = (int)(m / mpp);
  if (w < 2) return;
  char t[12];
  if (m < 1000) snprintf(t, sizeof(t), "%d m", m); else snprintf(t, sizeof(t), "%d km", m / 1000);
  g.rect(5, 114, w + 6, 18, SLATE, 180);
  g.text(SMALL, 8, 112, t, INK);
  g.rect(8, 127, w, 2, INK);
}

void drawScout(Gfx& g, const Scout& m) {
  const Rgb c = COLORS[TOOLS];
  char t[24];
  auto figure = [&](int x, int v, const char* label) {
    snprintf(t, sizeof(t), "%d", v);
    g.text(FIGURE, x, 20, t, INK);
    g.text(LABEL, x, 57, label, c);
  };
  figure(M, m.repeaters, "repeaters now");
  figure(100, m.records, "readings");
  snprintf(t, sizeof(t), "%d satellites", m.sats);
  g.text(LABEL, W - M, 57, t, m.fix ? DIM : WARN, RIGHT);
  if (m.best_snr > -100) { snprintf(t, sizeof(t), "%d dB", m.best_snr); g.text(TITLE, W - M, 30, t, INK, RIGHT); }
  const bool note = m.note && m.note[0];
  if (note) g.text(LABEL, M, 73, m.note, m.on ? WARN : INK, LEFT, W - 2 * M);
  for (int i = 0; i < 75 && m.on; i++) {   // the note takes the top of the chart
    int v = m.trace[i] > 36 ? 36 : m.trace[i];
    if (note) v = v * 22 / 36;
    if (v) g.rect(M + i * 3, 113 - v, 2, v, mix(SLATE, c, 90 + i * 2));
  }
  g.rect(M, 113, 224, 1, mix(SLATE, c, 70));
}

}  // namespace hall
