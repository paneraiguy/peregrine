#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include "../../src/field/checkin.h"
#include "../../src/field/library.h"
#include "../../src/field/stores.h"
#include "../../src/field/sun.h"
#include "../../src/field/manifest.h"
#include "../../src/field/pack.h"
#include "../../src/field/slots.h"
#include "../../src/field/tar.h"
#include "../../src/field/trail.h"
#include <map>
#include <vector>
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static uint32_t utc(int y, int mo, int d, int h = 0, int mi = 0) { tm t{}; t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = d; t.tm_hour = h; t.tm_min = mi; return timegm(&t); }
static bool near(double a, double b, double e) { return fabs(a - b) <= e; }

int main() {
  // geo: London to Paris 343.5 km, bearing about 148
  geo::Pos lon = geo::pos(51.5074, -0.1278), par = geo::pos(48.8566, 2.3522);
  CHECK(near(geo::distM(lon, par), 343500, 1000)); CHECK(near(geo::bearing(lon, par), 148.1, 0.5)); CHECK(!strcmp(geo::compass(148), "SE")); CHECK(!strcmp(geo::compass(359), "N"));
  CHECK(near(geo::distM(geo::pos(0, 179.99), geo::pos(0, -179.99)), 2224, 10));
  char b[200]; geo::fmtDist(b, sizeof b, 999.4); CHECK(!strcmp(b, "999 m")); geo::fmtDist(b, sizeof b, 12345); CHECK(!strcmp(b, "12.3 km"));
  geo::Px t = geo::project(lon, 10); CHECK(t.x / 256 == 511 && t.y / 256 == 340);   // the known tile 10/511/340
  CHECK(geo::valid(51, 0) && !geo::valid(91, 0) && !geo::valid(NAN, 0));

  // sun: published times (UTC), 3 minutes' tolerance
  sky::Sun s = sky::sun(utc(2026, 6, 21, 12), 51.5074, -0.1278); CHECK(near(s.rise, utc(2026, 6, 21, 3, 43), 180)); CHECK(near(s.set, utc(2026, 6, 21, 20, 21), 180));
  s = sky::sun(utc(2026, 12, 21, 12), 51.5074, -0.1278); CHECK(near(s.rise, utc(2026, 12, 21, 8, 4), 180)); CHECK(near(s.set, utc(2026, 12, 21, 15, 53), 180));
  s = sky::sun(utc(2026, 3, 20, 20), 39.7392, -104.9903); CHECK(near(s.rise, utc(2026, 3, 20, 13, 3), 240)); CHECK(near(s.set, utc(2026, 3, 21, 1, 11), 240));   // Denver
  CHECK(sky::sun(utc(2026, 6, 21), 69.65, 18.96).state == sky::NEVER_SETS); CHECK(sky::sun(utc(2026, 12, 21), 69.65, 18.96).state == sky::NEVER_RISES);
  CHECK(!strcmp(sky::moon(utc(2026, 8, 28, 4)).name, "Full moon")); CHECK(sky::moon(utc(2026, 8, 12, 18)).lit <= 2);   // eclipses of August 2026

  // check-ins
  using namespace checkin;
  Report r{}, q{}; r.kind = HELP; r.has_pos = true; r.pos = geo::pos(51.889, -0.904); r.batt = 84; strcpy(r.note, "broken | ankle");
  encode(b, sizeof b, r); CHECK(!strcmp(b, "NEED HELP | geo:51.88900,-0.90400 | 84% | broken   ankle"));
  CHECK(decode(b, q) && q.kind == HELP && q.has_pos && q.batt == 84 && q.pos.lon == -9040000 && !strcmp(q.note, "broken   ankle"));
  CHECK(decode("I'M OK", q) && q.kind == OK && !q.has_pos && q.batt == -1); CHECK(!decode("I'M OKAY", q)); CHECK(!decode("i'm ok", q)); CHECK(!decode("", q));
  CHECK(decode("I'M OK | geo:999,5 | 300%", q) && !q.has_pos && q.batt == -1); CHECK(decode("I'M OK | ", q)); CHECK(decode("I'M OK | geo: | | %", q)); CHECK(decode("I'M OK | geo:51.5,abc", q) && !q.has_pos); CHECK(decode("I'M OK | geo:51.5", q) && !q.has_pos); CHECK(decode("I'M OK | geo:,1", q) && !q.has_pos);
  CHECK(decode("NEED HELP | a note far longer than the thirty one characters that fit in here ééééé", q) && strlen(q.note) < sizeof q.note);
  static Roster ro; Report ok{}; ok.kind = OK; ok.batt = -1;
  CHECK(ro.note("Ann", r, 1000)); CHECK(ro.note("Bob", ok, 2000)); CHECK(!ro.note("", ok, 1)); CHECK(ro.count() == 2 && ro.helpCount() == 1);
  CHECK(ro.note("Ann", ok, 3000)->last.has_pos); CHECK(ro.helpCount() == 0);   // keeps the last known place
  CHECK(!ro.overdue(ro.p[1], 2000 + 4500, 3600)); CHECK(ro.overdue(ro.p[1], 2000 + 4501, 3600)); CHECK(!ro.overdue(ro.p[1], 1, 3600)); CHECK(!ro.overdue(ro.p[1], 9999999, 0));
  ro.note("Cat", r, 100); ro.sort(3100, 3600); CHECK(!strcmp(ro.p[0].name, "Cat"));
  for (int i = 0; i < 40; i++) { snprintf(b, sizeof b, "P%d", i); ro.note(b, ok, 5000 + i); } CHECK(ro.count() == PEOPLE && ro.find("Cat"));
  for (int i = 0; i < 40; i++) { snprintf(b, sizeof b, "H%d", i); ro.note(b, r, 6000 + i); } CHECK(ro.helpCount() == PEOPLE && !ro.note("New", ok, 7000) && ro.note("New", r, 7000));

  static Roster rb; rb.note("Old", r, 9000); rb.loaded(); CHECK(rb.p[0].at.t == 9000 && !rb.p[0].at.fresh);
  Report okp = r; okp.kind = OK; rb.note("New", okp, 500, false); rb.note("Ahead", ok, 99999); rb.loaded(); CHECK(rb.find("New")->at.t == 0 && rb.find("New")->pos_at.t == 0);   // restarted before the clock was set
  CHECK(rb.overdue(*rb.find("New"), 9100, 3600) && !rb.overdue(*rb.find("New"), 9100, 0));
  rb.note("New", ok, 650, false); rb.clock(700, 20000);
  CHECK(rb.find("Old")->at.t == 9000 && rb.find("New")->at.t == 19950 && !rb.find("New")->at.guess && rb.find("New")->pos_at.t == 0 && rb.find("Ahead")->at.t == 20000);
  rb.clock(20100, 50100); CHECK(rb.find("New")->at.t == 49950 && rb.find("Old")->at.t == 9000);   // the first clock was wrong: what we noted moves with it
  rb.clock(50100, 30100); CHECK(rb.find("New")->at.t == 29950);
  rb.note("Old", ok, 31000); CHECK(rb.find("Old")->last.has_pos && rb.find("Old")->pos_at.t == 9000);   // an old place keeps its age
  rb.note("Old", ok, 300, false); rb.clock(400, 40000); CHECK(rb.find("Old")->pos_at.t == 9000 && rb.find("Old")->at.t == 39900);

  // stores
  using namespace stores;
  static List l; Item it{};
  CHECK(parseLine("Water 6x2L,water,12,2,2027-06", it) && l.add(it)); CHECK(parseLine("Beans,food,20,350,3/26\r\n", it) && l.add(it)); CHECK(parseLine("Torch,other,1,0,", it) && l.add(it)); CHECK(parseLine("Rice 1kg,food,4,3500", it) && l.add(it));
  CHECK(!parseLine("Bad,drink,1,1", it)); CHECK(!parseLine("Bad,food,0,1", it)); CHECK(!parseLine("Bad,food,2,0", it)); CHECK(!parseLine("Bad,food,2,1,13/27", it)); CHECK(!parseLine("a,b", it)); CHECK(!parseLine("a,food,1,1,1/27,x", it));
  CHECK(!strcmp(l.it[0].name, "Beans") && l.count() == 4);
  Days d = days(l, { 2, 6, 2100 }, 0); CHECK(d.water == 4 && d.food == 5 && d.hold == 4 && d.weakest == WATER);   // 24 L / 6; 21000 / 4200
  d = days(l, { 2, 6, 2100 }, monthOf(utc(2026, 4, 1))); CHECK(d.food == 3);   // the beans are past their date
  d = days(l, { 2, 6, 2100 }, monthOf(utc(2026, 3, 31))); CHECK(d.food == 5);
  CHECK(monthOf(utc(2026, 12, 28)) == 2026 * 12 + 11); CHECK(monthOf(utc(2028, 2, 29)) == 2028 * 12 + 1);
  l.use(0, 5); CHECK(l.it[0].qty == 15); l.use(0, 99); CHECK(l.count() == 3); d = days(l, { 0, 0, 0 }, 0); CHECK(d.water >= 0);
  for (int i = 0; i < 80; i++) { snprintf(it.name, sizeof it.name, "I%d", i); it.kind = OTHER; it.qty = 1; l.add(it); } CHECK(l.count() == ITEMS);

  // trail
  static trail::Track tr; tr.clear();
  for (int i = 0; i < 3000; i++) tr.add(geo::pos(51.0 + i * 0.0001, 0));   // 11 m apart, 33 km
  CHECK(tr.n <= trail::CRUMBS && tr.n > 150); CHECK(near(tr.length_m, 33347, 200)); CHECK(tr.p[0].lat == 510000000);
  CHECK(!tr.add(tr.p[tr.n - 1]));
  int at = trail::backtrack(tr, tr.p[tr.n - 1], tr.n, 25); CHECK(at == tr.n - 2); at = trail::backtrack(tr, tr.p[10], at, 25); CHECK(at == 9); CHECK(trail::backtrack(tr, tr.p[0], at, 25) == 0);
  static trail::Track none; CHECK(trail::backtrack(none, lon, 5, 25) == -1);
  static trail::Places pl; CHECK(pl.add("Car", lon, 1, trail::CAR) && pl.add("Car", par, 2, trail::CAR) && pl.count() == 1 && pl.p[0].at == 2);
  CHECK(pl.add("Car", lon, 3, trail::RALLY) && pl.count() == 2 && pl.p[0].kind == trail::CAR); pl.remove(1);   // someone else's "Car" leaves mine alone
  for (int i = 0; i < 40; i++) { snprintf(b, sizeof b, "W%d", i); pl.add(b, lon, 1, trail::PLACE); } CHECK(pl.count() == trail::PLACES && !pl.add("More", lon, 1, trail::PLACE)); pl.remove(0); CHECK(pl.count() == trail::PLACES - 1);
  trail::Heading h{}; h.update(geo::pos(51, 0), 5); h.update(geo::pos(51.00002, 0), 5); CHECK(!h.valid); h.update(geo::pos(51, 0.0003), 5); CHECK(h.valid && near(h.deg, 90, 1));

  // library
  library::Entry e; const char* kw;
  char row[] = "water/bleach.txt\twater\tDisinfect water with bleach\tpurify chlorine drinking sterilise\tALL\tEPA\tPublic domain\t2024\n";
  CHECK(library::parseRow(row, e, kw) && !strcmp(e.title, "Disinfect water with bleach") && !strcmp(kw, "purify chlorine drinking sterilise"));
  CHECK(library::score(e, kw, "bleach") == 10); CHECK(library::score(e, kw, "BLEA") == 8); CHECK(library::score(e, kw, "chlor") == 4); CHECK(library::score(e, kw, "water puri") == 14); CHECK(!library::score(e, kw, "fire")); CHECK(!library::score(e, kw, "water fire")); CHECK(!library::score(e, kw, "  ")); CHECK(!library::score(e, kw, "each"));
  char bad[] = "../secret\twater\tT\tk\tALL"; CHECK(!library::parseRow(bad, e, kw)); char hd[] = "path\tcategory\ttitle\tkeywords\tregion"; CHECK(!library::parseRow(hd, e, kw)); char sh[] = "a\tb"; CHECK(!library::parseRow(sh, e, kw));
  const char* art = "# Title\n\n\n1. Do this first, and then go on to the second thing\n- item\n! Never do that\n## Source\nEnd é\r\n\n";
  static library::Line ln[50];
  int n = library::layout(art, strlen(art), ln, 50, [](library::Style, const char* x, bool) { int k = strlen(x); if (k <= 20) return k; for (k = 20; k > 5; k--) if (x[k] == ' ') return k; return 20; });
  CHECK(ln[0].style == library::TITLE && ln[1].style == library::BLANK && ln[2].style == library::STEP && ln[2].first && !ln[3].first);
  std::string all; for (int i = 0; i < n; i++) { CHECK(ln[i].len <= 21); all += std::string(art + ln[i].off, ln[i].len); if (ln[i].style == library::STEP && i + 1 < n && !ln[i + 1].first) all += " "; }
  CHECK(all.find("1. Do this first, and then go on to the second thing") != std::string::npos); CHECK(ln[n - 1].style == library::TEXT && ln[n - 1].len == 6);
  CHECK(library::find(art, ln, n, 0, "NEVER") > 0); CHECK(library::find(art, ln, n, 0, "zzz") == -1); CHECK(library::find(art, ln, n, 0, "") == -1); CHECK(library::layout("", 0, ln, 50, nullptr) == 0);
  // tar: made here, fed in awkward pieces
  auto entry = [](std::string name, std::string body, char type = '0', bool spoil = false) {
    char h[512] = {}; strncpy(h, name.c_str(), 100); strcpy(h + 100, "0000644"); snprintf(h + 124, 12, "%011o", (unsigned)body.size()); memset(h + 148, ' ', 8); h[156] = type; memcpy(h + 257, "ustar", 5);
    unsigned sum = spoil; for (char c : h) sum += (uint8_t)c; snprintf(h + 148, 8, "%06o", sum);
    std::string o(h, 512); o += body; o.resize((o.size() + 511) / 512 * 512); return o; };
  struct Mem : tar::Sink { std::map<std::string, std::string> f; std::string cur; bool full = false; bool dir(const char*) override { return true; } bool open(const char* p, uint32_t) override { cur = p; f[cur] = ""; return true; } bool write(const uint8_t* d, int n) override { f[cur].append((const char*)d, n); return !full; } bool close() override { return true; } };
  auto run = [](const std::string& a, Mem& m, int step) { static tar::Reader r; r.begin(&m); for (size_t i = 0; i < a.size(); i += step) if (!r.feed((const uint8_t*)a.data() + i, std::min<size_t>(step, a.size() - i))) return tar::BAD; return r.state; };
  std::string big(5000, 'x'), exact(1024, 'y'), end(1024, 0);
  std::string good = entry("library/", "", '5') + entry("library/index.tsv", "abc") + entry("library/water/a.txt", big) + entry("library/water/b.txt", exact) + entry("library/empty.txt", "") + end;
  for (int step : { 1, 7, 511, 512, 513, 4096, 100000 }) { Mem m; CHECK(run(good, m, step) == tar::DONE); CHECK(m.f.size() == 4 && m.f["library/water/a.txt"] == big && m.f["library/water/b.txt"] == exact && m.f["library/index.tsv"] == "abc"); }
  for (const char* p : { "../x", "library/../x", "/etc/x", "library/a b", "library//x", "library/.hidden", "other/x", "library/a\\b", "library/" }) { Mem m; CHECK(run(entry(p, "x") + end, m, 512) == tar::BAD); CHECK(m.f.empty()); }
  { Mem m; CHECK(run(entry("library/x", "x", '2') + end, m, 512) == tar::BAD); CHECK(run(entry("library/x", "x", '0', true) + end, m, 512) == tar::BAD); CHECK(run(entry("library/x", std::string(70000, 'z')) + end, m, 512) == tar::BAD); }
  { Mem m; m.full = true; CHECK(run(entry("library/x", "x") + end, m, 512) == tar::BAD); Mem c; CHECK(run(good.substr(0, 3000), c, 512) != tar::DONE); }
  {   // signed update files
    using namespace manifest; Info m; char msg[160]; std::string h(64, 'a'), g(128, 'b'), ok = "version=3\nname=0.1.0-alpha.3\nsize=2250000\nsha256=" + h + "\nsig=" + g + "\n";
    CHECK(parse(FIRMWARE, ok.c_str(), m, msg, sizeof msg) && m.version == 3 && m.size == 2250000 && m.want[31] == 0xaa && m.sig[63] == 0xbb && msg == "firmware|3|0.1.0-alpha.3|2250000|" + h);
    CHECK(parse(LIBRARY, ok.c_str(), m, msg, sizeof msg) && msg == "library|3|2250000|" + h); CHECK(parse(MAPS, ok.c_str(), m, msg, sizeof msg) && !strcmp(msg, "maps|3"));
    auto bad = [&](const char* from, const char* to) { std::string s = ok; s.replace(s.find(from), strlen(from), to); return !parse(FIRMWARE, s.c_str(), m, msg, sizeof msg); };
    CHECK(bad("version=3", "version=-3")); CHECK(bad("version=3", "version=0")); CHECK(bad("version=3", "version=9999999999")); CHECK(bad("name=0", "name=../0")); CHECK(bad("name=0", "name=.0")); CHECK(bad("name=0.1.0-alpha.3", "name="));
    CHECK(bad("name=0", "name=aaaaaaaaaaaaaaaa0")); CHECK(bad("size=", "size=x")); CHECK(bad("sha256=a", "sha256=")); CHECK(bad("sha256=a", "sha256=g")); CHECK(bad("sig=b", "sig=")); CHECK(bad("sig=", "sag=")); CHECK(!parse(FIRMWARE, "", m, msg, sizeof msg)); CHECK(!parse(FIRMWARE, ok.c_str(), m, msg, 20));
    CHECK(day("2026-12-28") == 20261228); CHECK(day("2026-1-28") == 0); CHECK(day("") == 0); }
  {   // whose guides, and whose flash
    using namespace library; for (const char* a : { "ALL", "NZ", "US", "UK", "GB", "ENGLAND" }) CHECK(inRegion(a, EVERYWHERE)); for (const char* a : { "ALL", "NZ", "UK", "GB", "ENGLAND" }) CHECK(inRegion(a, BRITAIN)); for (const char* a : { "ALL", "NZ", "US" }) CHECK(inRegion(a, AMERICA)); CHECK(!inRegion("US", BRITAIN)); for (const char* a : { "UK", "GB", "ENGLAND" }) CHECK(!inRegion(a, AMERICA));
    slots::App o[] = { { 0x10000, 0x330000, 0x10 }, { 0x340000, 0x330000, 0x11 }, { 0x400000, 0x10000, 0x20 } }, back[] = { o[1], o[0] }; CHECK(slots::ours(o, 2, 0x10000) && slots::ours(back, 2, 0x340000)); CHECK(!slots::ours(o, 1, 0x10000) && !slots::ours(o, 3, 0x10000) && !slots::ours(o, 2, 0x160000) && !slots::ours(o, 0, 0));
    slots::App l[] = { { 0x10000, 0x150000, 0x20 }, { 0x170000, 0x230000, 0x10 } }; CHECK(!slots::ours(l, 2, 0x170000)); l[0] = { 0x10000, 0x330000, 0x20 }; l[1] = o[1]; CHECK(!slots::ours(l, 2, 0x340000));
    for (uint32_t t0 : { 0u, 1u, 2u, 41234u, 41235u, 4294950000u, 4294967295u }) { slots::Probation p; CHECK(!p.due(t0)); CHECK(!p.due(t0)); CHECK(!p.due(t0 + 1)); CHECK(!p.due(t0 + 29999)); CHECK(p.due(t0 + 30000)); CHECK(!p.due(t0 + 30001)); CHECK(!p.due(t0 + 39999)); CHECK(p.due(t0 + 40000)); } }
  {   // the suggested list
    using namespace stores; List l = {}; int torch = -1; for (int i = 0; i < KIT_COUNT; i++) { CHECK(strlen(KIT[i].name) < sizeof(stores::Item::name)); if (!strcmp(KIT[i].name, "Torch")) torch = i; for (int j = 0; j < i; j++) CHECK(strcasecmp(KIT[i].name, KIT[j].name)); }
    CHECK(torch > 0 && KIT[0].kind == WATER && KIT[1].kind == FOOD && kitHave(l, torch) == 0 && kitFind(l, torch, 0) == -1 && kitFind(l, 0, 0) == -1 && litres(l) == 0);
    stores::Item a = { "torch", OTHER, 2, 0, 0 }, b = { "Evian", WATER, 6, 2, 0 }, c = { "Big bottle", WATER, 1, 5, 24330 }; l.add(a); l.add(b); l.add(c);
    CHECK(kitHave(l, torch) == 2 && litres(l) == 17 && !strcmp(l.it[kitFind(l, 0, 0)].name, "Big bottle") && kitFind(l, 1, 0) == -1); l.use(kitFind(l, torch, 0), 1); CHECK(kitHave(l, torch) == 1); l.use(kitFind(l, torch, 0), 1); CHECK(kitHave(l, torch) == 0 && l.count() == 2);
    uint16_t e; CHECK(parseEach(WATER, "0.5", e) && e == (CL | 50)); CHECK(parseEach(WATER, "500 ml", e) && e == (CL | 50)); CHECK(parseEach(WATER, "500ML", e) && e == (CL | 50)); CHECK(parseEach(WATER, "2", e) && e == 2); CHECK(parseEach(WATER, "1.5", e) && e == (CL | 150)); CHECK(parseEach(WATER, "0.33", e) && e == (CL | 33)); CHECK(parseEach(WATER, "0.7", e) && e == (CL | 70)); CHECK(parseEach(WATER, "2.0", e) && e == 2);
    for (const char* b : { "", "0", "-1", "abc", "0.001", "1 ml", "nan", "inf", "99999999", "500 m", "500 cc", "1/2", "0,5", "2 x", "500 mll", "0x10", "1e3", "ml", " ", "2 litres each", "5 0" }) CHECK(!parseEach(WATER, b, e)); CHECK(parseEach(WATER, " 2 L ", e) && e == 2); CHECK(parseEach(WATER, "1 litre", e) && e == 1); CHECK(parseEach(WATER, "75cl", e) && e == (CL | 75)); CHECK(parseEach(FOOD, "415 kcal", e) && e == 415); CHECK(!parseEach(FOOD, "415 g", e)); CHECK(parseEach(FOOD, "415", e) && e == 415 && !parseEach(FOOD, "0", e) && !parseEach(FOOD, "70000", e));
    List w = {}; stores::Item s18 = { "Small", WATER, 18, 0, 0 }; parseEach(WATER, "0.5", s18.each); w.add(s18); CHECK(litres(w) == 9 && days(w, DEFAULT_PLAN, 0).water == 1); char t[12]; fmtEach(t, sizeof t, s18); CHECK(!strcmp(t, "0.50")); stores::Item back; CHECK(parseLine("Small,water,18,0.50,", back) && back.each == s18.each && back.qty == 18);
    List f = {}; stores::Item old = { "Old beans", FOOD, 5, 4200, 24320 }, fresh = { "Beans", FOOD, 3, 4200, 24400 }, pet = { "Pet food", FOOD, 9, 4200, 0 }; f.add(old); f.add(fresh); f.add(pet);
    CHECK(days(f, DEFAULT_PLAN, 24330).food == 3); int u = kitFind(f, 1, 24330); CHECK(!strcmp(f.it[u].name, "Beans")); f.use(u, 1); CHECK(days(f, DEFAULT_PLAN, 24330).food == 2); int pf = -1; for (int i = 0; i < KIT_COUNT; i++) if (!strcmp(KIT[i].name, "Pet food")) pf = i; CHECK(kitHave(f, pf) == 0); pet.kind = OTHER; pet.each = 0; f.add(pet); CHECK(kitHave(f, pf) == 9 && kitFind(f, pf, 0) >= 0); }
  {   // the catalogue
    using namespace manifest; uint8_t sig[64]; std::string g(128, 'c'), h(64, 'd');
    std::string body = "peregrine-catalog 1\nday=20261228\nmap\tlondon\tLondon and around\t56500000\t20261228\t" + h + "\ntopic\tfirst-aid\tFirst aid\t15\nnews\tx\ty\n", all = "sig=" + g + "\n" + body;
    const char* p = catalog(all.c_str(), sig); CHECK(p && body == p && sig[63] == 0xcc); manifest::Item it;
    CHECK(item(p, it) && it.map && !strcmp(it.id, "london") && !strcmp(it.name, "London and around") && it.size == 56500000 && it.made == 20261228 && it.want[0] == 0xdd);
    CHECK(item(p, it) && !it.map && !strcmp(it.id, "first-aid") && it.size == 15); CHECK(!item(p, it)); CHECK(!item(p, it));
    CHECK(!catalog("", sig) && !catalog(body.c_str(), sig) && !catalog(("sig=" + g).c_str(), sig) && !catalog(("sig=" + g + "\nlibrary").c_str(), sig)); CHECK(!catalog(NULL, sig));
    for (const std::string& l : std::vector<std::string>{ "map\t../x\tA\t5\t20261228\t" + h, "map\tA\tA\t5\t20261228\t" + h, "map\t\tA\t5\t20261228\t" + h, "map\ta\t\t5\t20261228\t" + h, "map\ta\tA\t0\t20261228\t" + h, "map\ta\tA\t-5\t20261228\t" + h, "map\ta\tA\t5\t20261228\t" + h + "0", "map\ta\tA\t5\t20261228", "topic\ta/b\tA\t5", "topic\ta\tA\t5\tx", "topic\ta\t" + std::string(44, 'n') + "\t5", "topic\t" + std::string(28, 'n') + "\tA\t5", std::string(5000, 'x') }) { std::string s = l + "\ntopic\tok\tOK\t1"; const char* q = s.c_str(); CHECK(item(q, it) && !strcmp(it.id, "ok")); }
    CHECK(topicIn("", "water") && topicIn(NULL, "water") && topicIn("water\nfood\n", "food") && topicIn("water\r\nfood", "water") && !topicIn("water\n", "wat") && !topicIn("wat\n", "water") && !topicIn("\n", "water")); }
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
