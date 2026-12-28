#pragma once
// What's in the cupboard, and how long it lasts.
#include <stdint.h>

namespace stores {

enum Kind : uint8_t { WATER, FOOD, OTHER, KINDS };   // water: litres each; food: kcal each; other: just counted
constexpr int ITEMS = 60;
constexpr uint16_t CL = 0x8000;   // set in the `each` of water: the rest is centilitres (0.5 L = 50), otherwise whole litres
struct Item { char name[22]; Kind kind; uint16_t qty; uint16_t each; uint16_t best; };   // best: year * 12 + month - 1, 0 = none

struct Plan { uint8_t people; uint8_t litres_x2; uint16_t kcal; };   // a day: people, litres each (x2), kcal each
constexpr Plan DEFAULT_PLAN = { 2, 6, 2100 };                          // 3 litres

struct List {
  Item it[ITEMS];
  int count() const;
  bool add(const Item& i);           // merges with the same name, kind, size and date; false when full
  void remove(int i);
  void use(int i, int n);            // removes the item at zero
  void sort();                       // eat first: soonest best-before, undated last
};

struct Days { int water, food, hold; Kind weakest; };   // whole days; hold = the smaller
Days days(const List& l, const Plan& p, uint16_t month);  // food past its date isn't counted. month 0 = clock not set

uint16_t monthOf(uint32_t utc);
bool parseMonth(const char* s, uint16_t& best);   // "2027-06", "06/2027", "6/27"; empty = none
void fmtMonth(char* out, int size, uint16_t best);
bool parseLine(const char* line, Item& i);        // "name,kind,qty,each,best" from an SD card file

// What the UK government suggests having at home for three days (library/sd/library/plan/checklist.txt, beready.campaign.gov.uk,
// Open Government Licence v3.0). Its order and its things; only the names are shortened. Append only: the list of things
// somebody doesn't need is stored by position.
struct Need { char name[22]; Kind kind; uint16_t want; char hint[36]; };   // want: pieces, litres in all, or days of food; UK water: 0 = by the household
extern const Need KIT[];
extern const int KIT_COUNT;
constexpr int KIT_DAYS = 3, KIT_LITRES = 3;   // litres to drink per person per day
constexpr int OWN_NEEDS = 60;
enum Line { NOTHING, GOOD, BROKEN };          // NOTHING: empty, a comment or the heading
Line parseNeed(const char* line, Need& n);    // your own list, /mylist.csv: "name,kind,how many,note"
bool needFits(const Need* list, int n, const Need& x);   // one water and one food line (they count all there is), no name twice
int kitHave(const List& l, const Need& need);         // how many of it are in store, by name. Not for water and food: those count by days
int kitFind(const List& l, const Need& need, uint16_t month);   // the entry to use one of first (in date, if any is), -1 = none
uint32_t litres(const List& l);               // whole litres in all, rounded down
bool parseEach(Kind k, const char* s, uint16_t& each);   // water "2", "0.5", "500 ml"; food whole kcal
void fmtEach(char* out, int size, const Item& x);
}  // namespace stores
