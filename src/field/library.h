#pragma once
// The offline library on the SD card: /library/index.tsv plus plain text articles (format: library/README.md).
#include <stdint.h>

namespace library {

struct Entry { char path[64], category[14], title[36], region[8]; };
bool parseRow(char* line, Entry& e, const char*& keywords);   // splits in place; false for the header and broken rows
int score(const Entry& e, const char* keywords, const char* query);   // 0 = no match. Every word must match something
const char* categoryName(const char* id);
enum Region : uint8_t { EVERYWHERE, BRITAIN, AMERICA, REGIONS };
bool inRegion(const char* region, Region want);   // hides only the other country's guides: general ones and NZ always show
constexpr int MAX_CATEGORIES = 32;
extern const char* const CATEGORIES[];
extern const int NUM_CATEGORIES;

// A paged article. Lines are found by measuring with the caller's font, so this stays free of drawing code.
enum Style : uint8_t { TEXT, TITLE, HEADING, BULLET, STEP, WARNING, BLANK };
struct Line { uint16_t off; uint8_t len; Style style; bool first; };   // first: the start of its paragraph (draw the bullet)
constexpr int MAX_LINES = 700;
typedef int (*WrapFn)(Style s, const char* text, bool first);           // bytes of text that fit on one line
int layout(const char* text, int size, Line* out, int max, WrapFn wrap);
int find(const char* text, const Line* l, int n, int from, const char* query);   // next line holding query, or -1

}  // namespace library
