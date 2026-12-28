#pragma once
// The Hall's screens, drawn from plain data (no hardware, no mesh): hall_ui.cpp fills these in, tests/hall renders them.
#include "hall_gfx.h"
#include "../field/library.h"

namespace hall {

enum App : uint8_t { MESH, CHECKIN, TRAIL, LIBRARY, STORES, TOOLS, SETTINGS, APPS };
extern const char* const APP_NAMES[APPS];
Rgb appColor(App a);
constexpr Rgb SLATE = { 27, 38, 50 }, PANEL = { 40, 54, 68 }, INK = { 232, 238, 242 }, DIM = { 150, 166, 180 }, WARN = { 240, 176, 70 };

#define PRODUCT_NAME "PEREGRINE"     // shown on the home and start-up screens
#define PRODUCT_TITLE "Peregrine"

constexpr int CONTENT_Y = 23, FOOT_Y = 116, M = 8;   // below the header line, footer text, side margin

struct Status { char clock[6]; int8_t bars; uint8_t batt; const char* link; bool pct; };   // bars 0-4, -1 = radio off or missing; link: "BT", "WIFI" or "". pct: the battery in figures too

struct Home {
  App app;
  char headline[40], detail[48];
  bool alert;          // headline in the warning colour
  uint8_t badges;      // bit per app: something new there
  float slide;         // -1..1: arriving from the left/right, 0 = settled
  float walk;          // 0..1: how far into the hall (start-up, opening an app); 0 = standing
  const char* title;   // instead of the app's name; also hides the dock and status (start-up, power off)
};
void drawHome(Gfx& g, const Status& s, const Home& m);

void drawIcon(Gfx& g, App a, float x, float y, float r, Rgb c, Rgb bg);
void drawHeader(Gfx& g, App a, const char* title, const char* right);
void drawFooter(Gfx& g, const char* left, const char* right = nullptr);
void drawToast(Gfx& g, App a, const char* title, const char* text, float drop);   // drop 0..1

struct Row { const char* name; const char* value; const char* note; uint8_t count; bool warn; };   // note: under the name
constexpr int LIST_ROWS = 5;
void drawList(Gfx& g, App a, const Row* rows, int n, int sel);    // the rows in view; sel -1 = none
void drawFacts(Gfx& g, App a, const Row* rows, int n);            // name, note, value: up to 4
struct Big { const char* figure; const char* line[3]; bool warn; };   // one thing to read from a distance, and up to three lines
void drawBig(Gfx& g, App a, const Big& m);
void drawNotice(Gfx& g, bool first);   // use at your own risk. first: shown once, to be confirmed
void drawAbout(Gfx& g, const char* version, bool credits);
int drawText(Gfx& g, const char* text, int top);   // a note, wrapped, from line `top` on; returns the nearest line that makes sense
void drawEmpty(Gfx& g, App a, const char* title, const char* text);

struct ChatMsg { const char* sender; const char* text; const char* time; const char* state; bool out, failed; };
struct ChatLine { const char* s; uint8_t len; int8_t msg; bool head; };   // one line on screen
constexpr int CHAT_LINES = 40;
int chatLayout(const ChatMsg* m, int n, ChatLine* out, int max);   // m newest first; lines newest (bottom) first
int composeLines(const char* text);                                // 1..3
int chatVisible(int compose);                                      // lines of history that fit above it
void drawChat(Gfx& g, const ChatMsg* m, const ChatLine* lines, int n, int scroll, const char* text, bool caret);
// What the header shows in place of the clock: "newer below" when scrolled up, "12 left" near the length limit.
void chatHint(char* out, int size, const char* clock, int scroll, int len, int max_len);

// ---- field pages ----

struct Guide { const char* name; char dist[8], unit[4]; const char* compass; float rel; bool arrow; const char* note; };
void drawGuide(Gfx& g, const Guide& m);   // rel: degrees to turn right from the way you're walking; arrow false = not walking yet

struct Supplies { int hold; bool water_first; int water, food; const Row* rows; int n, sel; };
void drawSupplies(Gfx& g, const Supplies& m);
constexpr int SUPPLY_ROWS = 3;

struct Sky { const char* rise; const char* set; const char* left; const char* moon; int lit; bool waxing; };
void drawSky(Gfx& g, const Sky& m);

struct Lock { int typed, len; const char* note; bool warn; int unread; char clock[6]; };
void drawLock(Gfx& g, const Lock& m);

struct Me { const char* headline; const char* detail; bool warn; };   // your own state, above the list of people
constexpr int PEOPLE_ROWS = 3;
void drawPeople(Gfx& g, const Me& me, const Row* rows, int n, int sel);

// Reader: seven lines a page, no footer.
constexpr int READ_ROWS = 7;
int readWrap(library::Style s, const char* text, bool first);
void drawReader(Gfx& g, const char* text, const library::Line* l, int n, int top);

// Map: tile rows (4 bits a pixel) copied into the strip, then marks on top.
Rgb mapColor(int index);
void mapRow(Gfx& g, int x, int y, const uint8_t* nibbles, int first, int count);   // pixels first..first+count-1 of a tile row
enum Mark : uint8_t { M_ME, M_PLACE, M_PERSON, M_HELP };
void drawMark(Gfx& g, float x, float y, Mark kind, const char* label);
void drawScale(Gfx& g, double metres_per_px);

struct Scout { bool on; char time[9]; int repeaters, records, sats, best_snr; bool fix; uint8_t trace[75]; const char* note; };
void drawScout(Gfx& g, const Scout& m);   // trace: signal history, 0..38, oldest first

}  // namespace hall
