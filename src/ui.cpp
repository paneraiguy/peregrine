#include "ui.h"
#include "field_app.h"
#include "ui_field.h"
#include "target.h"
#include "chat_client.h"
#include "wardrive.h"
#include "fetch.h"
#include "font_latin.h"

const uint8_t BRIGHTNESS_LEVELS[4] = { 32, 80, 160, 255 };
const uint16_t SCREEN_OFF_SECS[6] = { 15, 30, 60, 120, 300, 0 };

M5Canvas canvas(&M5Cardputer.Display);
hall::Gfx hg;
static uint16_t* strip;   // hall::W x BAND_H pixels
bool caret_on;            // blink, fixed for a whole frame

const Theme THEMES[] = {   // hall::SLATE, INK, DIM, WARN as RGB565, for screens drawn with M5GFX
  { "Hall", 0x1926, 0xEF7E, 0x9536, 0xF588 },
};
const int NUM_THEMES = sizeof(THEMES) / sizeof(THEMES[0]);
const Theme* theme = &THEMES[0];

void themeApply() { theme = &THEMES[prefs.theme < NUM_THEMES ? prefs.theme : 0]; }

static enum { DISP_ON, DISP_DIM, DISP_OFF } disp = DISP_ON;
static uint32_t last_activity = 0, last_tick = 0, last_batt_read = 0;
static uint32_t seen_added = 0, seen_seq = 0;
static bool dirty = true;
static void wake();
static char toast_who[24], toast_text[96];
static hall::App toast_app;
static uint32_t toast_at = 0;          // millis() when it appeared
static bool toast_on = false;
#define TOAST_MS  3200
#define TOAST_ANIM 130
static uint8_t batt_pct = 0;

// ---------------------------------------------------------------- primitives

static void clockText(char* s) {
  if (client.clockSynced()) fmtTime(s, client.now()); else strcpy(s, "--:--");
}

int battPercent() { return batt_pct; }

int signalBars() {   // the last packet heard
  if (!radio_ok) return -1;
  if (radio_driver.getPacketsRecv() == 0) return 0;
  float rssi = radio_driver.getLastRSSI();
  return rssi >= -90 ? 4 : rssi >= -100 ? 3 : rssi >= -110 ? 2 : rssi >= -120 ? 1 : 0;
}

void drawStatus(const char* title) {
  char s[8];
  clockText(s);
  hall::drawHeader(hg, screenApp(), title, s);
}

void drawHints(const char* hints) { hall::drawFooter(hg, hints); }

static hall::Rgb rgbOf(uint16_t color) { return color == C_ALERT ? hall::WARN : color == C_DIM ? hall::DIM : hall::INK; }

void drawRow(int row, bool sel, const char* left, const char* right, uint16_t color) {
  int y = BODY_Y + row * ROW_H;
  hall::Rgb c = hall::appColor(screenApp());
  if (sel) {
    hg.rect(0, y, SCR_W, ROW_H, hall::mix(hall::SLATE, color == C_ALERT ? hall::WARN : c, 70));
    hg.rect(0, y, 3, ROW_H, c);
  }
  int rw = right && right[0] ? hg.text(hall::LABEL, SCR_W - hall::M, y - 1, right, sel ? c : rgbOf(color), hall::RIGHT, 130) + 8 : 0;
  hg.text(hall::BODY, hall::M, y - 2, left, rgbOf(color), hall::LEFT, SCR_W - 2 * hall::M - rw);
}

void listMove(int& sel, int& top, int count, const Key& k, int rows) {
  if (count == 0) { sel = top = 0; return; }
  if (k.code == K_UP) sel = (sel + count - 1) % count;
  if (k.code == K_DOWN) sel = (sel + 1) % count;
  if (sel >= count) sel = count - 1;
  if (sel < top) top = sel;
  if (sel >= top + rows) top = sel - rows + 1;
}

bool editText(char* buf, int max_len, const Key& k) {
  int len = strlen(buf);
  if (k.code == K_DEL && len > 0) {   // a whole character (a name set in the app may have accents)
    while (len > 1 && (buf[len - 1] & 0xC0) == 0x80) len--;
    buf[len - 1] = 0;
    return true;
  }
  if (k.code == K_CHAR && len < max_len && k.ch >= ' ' && k.ch <= '~') {
    buf[len] = k.ch;
    buf[len + 1] = 0;
    return true;
  }
  return false;
}

// Text being edited, wrapped; the last `rows` lines, with the cursor.
void drawInput(int row, const char* buf, int rows) {
  const int w = SCR_W - 2 * hall::M - 4;
  int n = 0;
  for (const char* p = buf; *p; n++) p += hall::wrapBytes(hall::BODY, p, w);
  for (; n > rows; n--) buf += hall::wrapBytes(hall::BODY, buf, w);
  int y = BODY_Y + row * ROW_H, x = hall::M;
  hg.rect(0, y - 3, SCR_W, rows * ROW_H + 6, hall::PANEL);
  while (*buf) {
    int b = hall::wrapBytes(hall::BODY, buf, w);
    x = hall::M + hg.text(hall::BODY, hall::M, y - 2, buf, hall::INK, hall::LEFT, 0, b);
    buf += b;
    if (*buf) y += ROW_H;
  }
  if (caret_on) hg.rect(x + 1, y + 1, 2, 13, hall::appColor(screenApp()));
}

static void toastSet(hall::App app, const char* who, const char* text) {
  toast_app = app;
  StrHelper::strncpy(toast_who, who, sizeof(toast_who));
  StrHelper::strncpy(toast_text, text, sizeof(toast_text));
  toast_at = millis();
  toast_on = true;
  dirty = true;
}
static bool toastBusy() { return toast_on && toast_app != hall::MESH && millis() - toast_at < 2000; }   // a check-in alert isn't covered by its own message
void toastClear() { toast_on = false; dirty = true; }
void toast(const char* text) { toastSet(screenApp(), "", text); }
// On a locked screen: that something happened, not what or who.
static const char* lockedText(hall::App app, const char* text) {
  return !uiLocked() || app == hall::LIBRARY ? text : app == hall::CHECKIN ? "Check-in alert: unlock to read" : app == hall::TRAIL ? "New meeting place" : app == hall::TOOLS ? "Timer or alarm" : "New message";
}
void toastApp(hall::App app, const char* who, const char* text) { toastSet(app, uiLocked() ? "" : who, lockedText(app, text)); wake(); }
void toastFrom(const char* who, const char* text) { toastSet(hall::MESH, uiLocked() ? "" : who, lockedText(hall::MESH, text)); }

static float toastDrop() {   // 0 = gone, 1 = fully down
  if (!toast_on) return 0;
  uint32_t t = millis() - toast_at;
  if (t >= TOAST_MS) { toast_on = false; return 0; }
  uint32_t edge = t < TOAST_MS / 2 ? t : TOAST_MS - t;
  return edge >= TOAST_ANIM ? 1 : (float)edge / TOAST_ANIM;
}

// Draws a frame strip by strip. canvas is told the whole screen starts above the strip in memory and is clipped to it.
template <typename F> static void frame(F draw) {
  if (!strip) {   // no memory for the strip: say so rather than show nothing
    M5Cardputer.Display.drawString("Out of memory", 8, 60);
    Serial.println("UI: no memory for the strip buffer");
    return;
  }
  caret_on = (millis() / 500) & 1;
  for (int y = 0; y < hall::H; y += hall::BAND_H) {
    hg = { strip, y, hall::BAND_H };
    canvas.setBuffer((void*)((uintptr_t)strip - y * SCR_W * 2), SCR_W, hall::H, 16);
    canvas.setClipRect(0, y, SCR_W, hall::BAND_H);
    canvas.setFont(&FontLatin8x16);
    draw();
    if (prefs.night && !fieldFullLight()) for (int i = 0; i < SCR_W * hall::BAND_H; i++) {   // everything in shades of red
      uint16_t v = strip[i] << 8 | strip[i] >> 8;
      int l = max(max(v >> 11, (v >> 6) & 31), v & 31);
      v = (l * 7 / 8) << 11;
      strip[i] = v << 8 | v >> 8;
    }
    M5Cardputer.Display.pushImage(0, y, SCR_W, hall::BAND_H, (const lgfx::swap565_t*)strip);
  }
}

void uiBare(const char* headline, const char* detail, bool alert) {   // start-up and power off
  if (disp == DISP_OFF) { M5Cardputer.Display.wakeup(); applyBrightness(); }   // a reset from the phone may find it dark
  hall::Home m = {};
  m.title = PRODUCT_TITLE;
  m.alert = alert;
  StrHelper::strncpy(m.headline, headline, sizeof(m.headline));
  StrHelper::strncpy(m.detail, detail, sizeof(m.detail));
  hall::Status st = {};
  st.link = "";
  frame([&] { hall::drawHome(hg, st, m); });
}

void fmtTime(char* dest, uint32_t ts) {
  int32_t t = (int32_t)(ts % 86400) + prefs.tz_hours * 3600;
  t = (t + 86400) % 86400;
  sprintf(dest, "%02d:%02d", (int)(t / 3600), (int)(t / 60 % 60));
}

void fmtAge(char* dest, uint32_t ts) {
  uint32_t now = client.now();
  uint32_t secs = now > ts ? now - ts : 0;
  if (ts == 0) strcpy(dest, "-");
  else if (secs < 60) strcpy(dest, "now");
  else if (secs < 3600) sprintf(dest, "%um", (unsigned)(secs / 60));
  else if (secs < 86400) sprintf(dest, "%uh", (unsigned)(secs / 3600));
  else sprintf(dest, "%ud", (unsigned)(secs / 86400));
}

// ---------------------------------------------------------------- UTF-8 text (FontLatin8x16: one 8 px column each)

static bool fontHas(uint32_t c) {
  return c <= 0xFFFF &&
         std::binary_search(FONT_LATIN_INDEX, FONT_LATIN_INDEX + FontLatin8x16.indexsize, (uint16_t)c);
}

// Decodes one character at p (advanced past it); malformed or cut-off sequences give 0xFFFD.
static uint32_t utf8Next(const char*& p) {
  uint8_t b = *p++;
  if (b < 0x80) return b;
  int more = b >= 0xF0 ? 3 : b >= 0xE0 ? 2 : b >= 0xC0 ? 1 : 0;
  if (more == 0) return 0xFFFD;   // stray continuation byte
  uint32_t c = b & (0x3F >> more);
  for (; more; more--) {
    if ((*p & 0xC0) != 0x80) return 0xFFFD;
    c = (c << 6) | (*p++ & 0x3F);
  }
  return c;
}

int utf8Len(const char* s) {
  int n = 0;
  while (*s) { utf8Next(s); n++; }
  return n;
}

const char* utf8Skip(const char* s, int chars) {
  while (*s && chars-- > 0) utf8Next(s);
  return s;
}

// Copies at most max_cols characters the font can show: control characters become spaces, characters it lacks
// (emoji, CJK...) '?'. Returns the columns used.
int fitText(char* dest, size_t size, const char* src, int max_cols) {
  size_t n = 0;
  int cols = 0;
  while (*src && cols < max_cols) {
    const char* start = src;
    uint32_t c = utf8Next(src);
    size_t len = src - start;
    if (c < ' ') { c = ' '; len = 1; start = " "; }
    else if (!fontHas(c)) { len = 1; start = "?"; }
    if (n + len >= size) break;
    memcpy(dest + n, start, len);
    n += len;
    cols++;
  }
  dest[n] = 0;
  return cols;
}

// ---------------------------------------------------------------- input

// Maps Cardputer keys to UI keys. Arrows are Fn + ; . , /  and ` is Esc (back).
static bool readKey(Key& k) {
  static char prev_word[8];
  static Key held;
  static uint32_t held_since = 0, last_repeat = 0;
  auto& kb = M5Cardputer.Keyboard;

  if (kb.isChange()) {
    auto& ks = kb.keysState();
    k = { K_NONE, 0, ks.fn };
    if (ks.enter) k.code = K_ENTER;
    else if (ks.del) k.code = K_DEL;
    else if (ks.tab) k.code = K_TAB;
    else {
      // newest printable key = one that wasn't down before (handles typing rollover)
      for (char c : ks.word) {
        if (!strchr(prev_word, c)) { k.ch = c; break; }
      }
      if (k.ch) {
        k.code = K_CHAR;
        if (k.ch == '`') k.code = K_BACK;
        else if (ks.fn && k.ch == ';') k.code = K_UP;
        else if (ks.fn && k.ch == '.') k.code = K_DOWN;
        else if (ks.fn && k.ch == ',') k.code = K_LEFT;
        else if (ks.fn && k.ch == '/') k.code = K_RIGHT;
      }
    }
    int n = 0;
    for (char c : ks.word) if (n < (int)sizeof(prev_word) - 1) prev_word[n++] = c;
    prev_word[n] = 0;

    held = k;
    held_since = last_repeat = millis();
    return k.code != K_NONE;
  }

  // auto-repeat for delete and arrows
  bool repeatable = held.code == K_DEL || (held.code >= K_UP && held.code <= K_RIGHT);
  uint32_t t = millis();
  if (repeatable && kb.isPressed() && t - held_since > 400 && t - last_repeat > 70) {
    last_repeat = t;
    k = held;
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- choosing what to download (fetch.cpp)

bool uiStopKey() {
  M5Cardputer.update();
  Key k;
  return readKey(k) && (k.code == K_DEL || k.code == K_BACK);
}

bool uiYes(const char* headline, const char* detail) {
  uiBare(headline, detail, false);
  bool up = false;   // a key still held from before is no answer
  for (uint32_t t = millis(); millis() - t < 60000; delay(10)) {
    M5Cardputer.update();
    Key k;
    bool key = readKey(k);
    if (!M5Cardputer.Keyboard.isPressed()) up = true;
    else if (key && up) return k.code == K_ENTER || (k.code == K_CHAR && toupper(k.ch) == 'Y');
  }
  return false;
}

bool uiPick(hall::App app, const char* title, const char* const* names, const char* const* values, bool* on, const bool* have, int n, const char* go) {
  int at = 0, first = 0;
  uint32_t last = millis();
  for (bool draw = true; millis() - last < 300000; delay(10)) {
    if (draw) {
      hall::Row rows[hall::LIST_ROWS];
      char name[hall::LIST_ROWS][52], right[16];
      int marked = 0, shown = 0;
      for (int i = 0; i < n; i++) marked += on[i];
      for (int i = first; i < n && shown < hall::LIST_ROWS; i++, shown++) {
        snprintf(name[shown], sizeof(name[shown]), "%s %s", on[i] ? "[x]" : "[  ]", names[i]);
        rows[shown] = { name[shown], values[i], NULL, 0, false };
      }
      snprintf(right, sizeof(right), "%d of %d", marked, n);
      frame([&] {
        hall::drawHeader(hg, app, title, right);
        hall::drawList(hg, app, rows, shown, at - first);
        hall::drawFooter(hg, "Enter tick   A all", marked ? go : "` cancel");
      });
      draw = false;
    }
    M5Cardputer.update();
    Key k;
    if (!readKey(k)) continue;
    last = millis();
    draw = true;
    char c = k.code == K_CHAR ? tolower(k.ch) : 0;
    if (k.code == K_BACK) return false;
    if (k.code == K_ENTER || c == ' ') on[at] = !on[at];
    if ((k.code == K_UP || c == ';') && at) at--;
    if ((k.code == K_DOWN || c == '.') && at < n - 1) at++;
    if (at < first) first = at;
    if (at >= first + hall::LIST_ROWS) first = at - hall::LIST_ROWS + 1;
    if (c == 'a') {
      bool all = true;
      for (int i = 0; i < n; i++) all &= on[i] || (have && have[i]);
      for (int i = 0; i < n; i++) on[i] = !all && !(have && have[i]);
    }
    if (c == 'd') for (int i = 0; i < n; i++) if (on[i]) return true;
  }
  return false;
}

// ---------------------------------------------------------------- display power

static void setDisplay(int state) {
  if (state == disp) return;
  if (state == DISP_OFF) {
    M5Cardputer.Display.setBrightness(0);
    M5Cardputer.Display.sleep();
    setCpuFrequencyMhz(80);
  } else {
    if (disp == DISP_OFF) {
      setCpuFrequencyMhz(240);
      M5Cardputer.Display.wakeup();
      dirty = true;
    }
    uint8_t b = BRIGHTNESS_LEVELS[prefs.brightness];
    M5Cardputer.Display.setBrightness(state == DISP_DIM ? b / 4 + 1 : b);
  }
  disp = (decltype(disp))state;
}

static uint32_t last_key = 0;   // unlike last_activity, not moved by incoming messages
void uiScreenOn() { last_activity = millis(); }
void uiStayOn() { last_activity = last_key = millis(); }

static void wake() {
  last_activity = millis();
  setDisplay(DISP_ON);
}

// new-message sounds (SET Beep): 1 = short high (the original), 2 = rising chirp, 3 = falling ding. A second
// tone queues behind the first on the same channel, so nothing waits here.
void beepPlay(int kind) {
  switch (kind % 4) {
    case 1: M5Cardputer.Speaker.tone(2800, 60); break;
    case 2: M5Cardputer.Speaker.tone(2000, 50, 0); M5Cardputer.Speaker.tone(3000, 70, 0, false); break;
    case 3: M5Cardputer.Speaker.tone(3500, 40, 0); M5Cardputer.Speaker.tone(2300, 140, 0, false); break;
  }
}

void applyBrightness() {
  disp = DISP_DIM;   // force a re-apply
  setDisplay(DISP_ON);
}

static void powerTick() {
  uint32_t secs = SCREEN_OFF_SECS[prefs.screen_off];
  if (millis() - last_key > (secs ? secs : 300) * 1000) uiLock();   // even if messages keep the screen on
  if (secs == 0) return;
  uint32_t idle = millis() - last_activity;
  if (idle > secs * 1000) { if (disp != DISP_OFF) uiLock(); setDisplay(DISP_OFF); }
  else if (idle > secs * 500) setDisplay(DISP_DIM);
}

// ---------------------------------------------------------------- battery and power off

// Every 10 s: warn at 10 % and 5 % (once each, until it's charged past 20 %), power off after 30 s under
// BATT_EMPTY_MV. Readings under 2.5 V mean no battery is measured (on USB with the switch off): ignored.
static void batteryCheck() {
  static uint8_t warned = 0, low_reads = 0;
  int mv = board.getBattMilliVolts();
  batt_pct = board.battPercent();

  if (mv > 2500 && mv < BATT_EMPTY_MV) {
    if (++low_reads >= 3) powerOffScreen(true);
  } else {
    low_reads = 0;
  }
  if (mv <= 2500) return;
  if (batt_pct > 20) warned = 0;
  uint8_t level = batt_pct <= 5 ? 2 : batt_pct <= 10 ? 1 : 0;
  if (level > warned) {
    warned = level;
    char s[COLS + 1];
    snprintf(s, sizeof(s), level == 2 ? "Battery %d%%: charge now" : "Battery low: %d%%", batt_pct);
    toast(s);
    if (prefs.beep % 4) M5Cardputer.Speaker.tone(1400, 150);
    wake();
  }
}

void powerOffScreen(bool empty) {
  M5Cardputer.Display.wakeup();
  M5Cardputer.Display.setBrightness(BRIGHTNESS_LEVELS[prefs.brightness]);
  uiBare(empty ? "Battery empty" : "Powering off", empty ? "Charge it, then press G0" : "Press G0 to turn on", empty);
  delay(2500);
  powerOff();
}

// ---------------------------------------------------------------- main loop

void uiAlloc() {
  strip = (uint16_t*)heap_caps_malloc(SCR_W * hall::BAND_H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}

void uiSplash() {
  M5Cardputer.Display.setRotation(1);
  uiBare("Starting", "The first time takes a minute", false);
}

void uiBegin() {
  M5Cardputer.Display.setRotation(1);
  batt_pct = board.battPercent();
  seen_added = msg_added;
  go(uiFirst());
  if (uiLocked()) go(S_LOCK);
  const char* got = fetchResult();
  if (got[0]) toastApp(hall::LIBRARY, "", got);
  if (!radio_ok && !prefs.radio_off) toast("No radio: check the LoRa cap");
  if (cardNotWiped()) toast("SD card or phone link NOT cleared");
  if (lockDamaged() && !uiLocked()) toast("PIN lock unreadable: set it again");
  wake();
}

bool uiLoop() {
  M5Cardputer.update();
  uint32_t t = millis();

  Key k;
  if (readKey(k)) {
    entropyStir();
    bool was_off = disp == DISP_OFF;
    last_key = t;
    wake();
    if (timerRinging() >= 0) {   // any key stops the ringing, locked or not, and does nothing else
      timerQuiet(!uiLocked());
      dirty = true;
    } else if (!was_off) {   // the key that wakes the screen is not acted on
      if (!uiLocked()) timerMissed();
      screenKey(k);
      dirty = true;
    } else if (!uiLocked()) timerMissed();
  }

  // G0: a short press sends a flood advert; held 3 s it powers off (a hint after 1 s)
  static uint32_t g0_down = 0;
  static bool g0_hint = false;
  if (M5Cardputer.BtnA.wasPressed()) { g0_down = t ? t : 1; g0_hint = false; wake(); }
  if (g0_down && M5Cardputer.BtnA.isPressed()) {
    if (t - g0_down >= 3000) { g0_down = 0; powerOffScreen(false); }
    else if (t - g0_down >= 1000 && !g0_hint) { g0_hint = true; toast("Keep holding to power off"); }
  }
  if (g0_down && M5Cardputer.BtnA.wasReleased()) {
    if (!g0_hint && uiLocked()) { }   // a finder doesn't get to transmit
    else if (!g0_hint && prefs.onboarded && !radioReady()) { }   // it says why
    else if (!g0_hint && prefs.onboarded) toast(client.sendAdvert(true) ? "Advert sent (flood)" : "Advert failed");
    else if (g0_hint) toast("Power off cancelled");
    g0_down = 0;
  }

  switch (client.loginResult()) {
    case LOGIN_OK:        toast("Logged in to the room"); break;
    case LOGIN_READ_ONLY: toast("Logged in (read only)"); break;
    case LOGIN_FAILED:    toast("No reply: password or range?"); break;
  }

  if (msg_added != seen_added) {
    seen_added = msg_added;
    Msg* m = msgAt(msgCount() - 1);
    if (!m->out) {
      beepPlay(prefs.beep);
      if (!screenShowsConv(m->conv)) {
        ContactInfo* c = m->conv[0] == CONV_DM ? client.contactByConv(m->conv) : NULL;
        if (!(m->conv[0] == CONV_CHANNEL && toastBusy())) toastFrom(c ? c->name : "", m->text);
      }
      wake();
    }
  }
  if (msg_seq != seen_seq) {
    seen_seq = msg_seq;
    dirty = true;
  }
  if (disp != DISP_OFF && screenTick()) dirty = true;   // live screens (test tab)

  if (t - last_tick > 500) {   // clock, signal, cursor blink
    last_tick = t;
    if (screenStale()) dirty = true;
    if (t - last_batt_read > 10000 || last_batt_read == 0) {
      last_batt_read = t;
      batteryCheck();
    }
  }

  static float shown_drop = 0;
  float drop = toastDrop();
  if (drop != shown_drop) dirty = true;

  if (dirty && disp != DISP_OFF) {
    screenPrepare();
    frame([&] {
      if (screenNeedsFill()) hg.fill(hall::SLATE);
      screenDraw();
      if (drop > 0) hall::drawToast(hg, toast_app, toast_who, toast_text, drop);
    });
    shown_drop = drop;
    dirty = false;
  }

  powerTick();
  return disp == DISP_OFF;
}
