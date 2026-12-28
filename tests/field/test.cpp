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
#include "../../src/field/tools.h"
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
  r.pos_age = 59; encode(b, sizeof b, r); CHECK(!strcmp(b, "NEED HELP | geo:51.88900,-0.90400 | position 59 min old | 84% | broken   ankle")); CHECK(decode(b, q) && q.pos_age == 59 && q.batt == 84 && !strcmp(q.note, "broken   ankle"));
  { static Roster rp; rp.note("Rae", q, 10000); CHECK(rp.p[0].pos_at.t == 10000 - 59 * 60 && rp.p[0].at.t == 10000); } r.pos_age = 0;
  CHECK(decode("NEED HELP | geo:51.0,1.0 | 60% | 20%", q) && q.batt == 60 && !strcmp(q.note, "20%")); CHECK(decode("NEED HELP | hurt | geo:1,1", q) && !q.has_pos && !strcmp(q.note, "hurt")); CHECK(decode("I'M OK | position 5 min old", q) && !q.pos_age); CHECK(decode("I'M OK | geo:51.0,1.0 | position -1 min old", q) && !q.pos_age);
  { static Roster rn; rn.note("Emergency response team 1", r, 1); Report fine{}; fine.kind = OK; fine.batt = -1; rn.note("Emergency response team 2", fine, 2); CHECK(rn.count() == 2 && rn.helpCount() == 1); }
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
  int at = trail::backtrack(tr, tr.p[tr.n - 1], tr.n, 25); CHECK(at == tr.n - 2); at = trail::backtrack(tr, tr.p[10], at, 25); CHECK(at == tr.n - 2); at = trail::backtrack(tr, tr.p[10], at, 25, true); CHECK(at == 9); CHECK(trail::backtrack(tr, tr.p[0], at, 25, true) == 0);
  { static trail::Track out; out.clear();   // 5 km north and 4 km back: 1 km from the start, not 9
    for (int i = 0; i <= 5000; i += 10) out.add(geo::pos(51 + i / 111195.0, 0));
    for (int i = 5000; i >= 1000; i -= 10) out.add(geo::pos(51 + i / 111195.0, 0.00005));
    double m = trail::metresBack(out, geo::pos(51 + 1000 / 111195.0, 0.00005), 25, true); CHECK(near(m, 1000, 60)); CHECK(near(trail::metresBack(out, geo::pos(51 + 1000 / 111195.0, 0.00005), 25), 9000, 100));   // only if one says so: that could be across a river
    int k = out.n - 1, steps = 0; auto skip = [&](int a, int b) { double d = 0; for (int j = b; j < a; j++) d += geo::distM(out.p[j], out.p[j + 1]); return d > 230; }; for (int i = 1000; i <= 5000; i += 10) { int was = k; k = trail::backtrack(out, geo::pos(51 + i / 111195.0, 0.00005), k, 25); if (skip(was, k)) steps++; } for (int i = 5000; i >= 0; i -= 10) { int was = k; k = trail::backtrack(out, geo::pos(51 + i / 111195.0, 0), k, 25); if (skip(was, k)) steps++; } CHECK(k == 0 && !steps);
    static trail::Track way; way.clear(); for (int i = 0; i <= 3000; i += 10) way.add(geo::pos(51, i / 69979.0)); CHECK(near(trail::metresBack(way, way.p[way.n - 1], 25), 3000, 60)); }
  { static trail::Track z; z.clear();   // 9 legs of 60 m, 12 m apart: each has to be walked
    for (int leg = 0; leg < 9; leg++) for (int x = 0; x <= 60; x += 10) z.add(geo::pos(51 + leg * 12 / 111195.0, (leg & 1 ? 60 - x : x) / 69979.0));
    double m = trail::metresBack(z, z.p[z.n - 1], 25); CHECK(m > 400);
    static trail::Track h; h.clear(); h.n = 4; h.length_m = 335; h.p[0] = geo::pos(51, 0); h.p[1] = geo::pos(51 + 160 / 111195.0, 0); h.p[2] = geo::pos(51 + 160 / 111195.0, 15 / 69979.0); h.p[3] = geo::pos(51, 15 / 69979.0);   // a thinned hairpin round the end of a river
    CHECK(trail::metresBack(h, h.p[3], 25) > 250 && trail::metresBack(h, h.p[3], 25, true) < 30); }
  static trail::Track none; CHECK(trail::metresBack(none, geo::pos(51, 0), 25) == 0); CHECK(trail::backtrack(none, lon, 5, 25) == -1);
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
  {   // tools. Ordnance Survey's own worked example, then places checked on a map
    double e, n; tools::osGridEN(52 + 39 / 60.0 + 27.2531 / 3600, 1 + 43 / 60.0 + 4.5177 / 3600, e, n); CHECK(near(e, 651409.903, 0.01) && near(n, 313177.270, 0.01));
    char b[24]; auto grid = [&](double la, double lo) { return tools::osGrid(geo::pos(la, lo), b, sizeof b) ? std::string(b) : std::string("-"); };
    auto close = [&](double la, double lo, const char* sq, int E, int N) { std::string g = grid(la, lo); int x, y; return g.substr(0, 2) == sq && sscanf(g.c_str() + 3, "%d %d", &x, &y) == 2 && abs(x - E) <= 1 && abs(y - N) <= 1; };
    CHECK(close(52.657977, 1.716038, "TG", 5140, 1317)); printf("  Big Ben %s, Ben Nevis %s, Land's End %s, Lerwick %s\n", grid(51.500729, -0.124625).c_str(), grid(56.796849, -5.003508).c_str(), grid(50.0657, -5.7132).c_str(), grid(60.1530, -1.1493).c_str());
    CHECK(grid(51.500729, -0.124625).substr(0, 7) == "TQ 3026" || grid(51.500729, -0.124625).substr(0, 7) == "TQ 3027"); CHECK(grid(56.796849, -5.003508).substr(0, 5) == "NN 16"); CHECK(grid(50.0657, -5.7132).substr(0, 3) == "SW "); CHECK(grid(60.1530, -1.1493).substr(0, 3) == "HU ");
    CHECK(grid(53.35, -6.26) == "-" && grid(54.6, -5.93) == "-" && grid(48.85, 2.35) == "-" && grid(40.7, -74) == "-" && grid(-51, 0) == "-");
    for (auto& q : { std::pair<double, double>{ 55.4250, -5.6050 }, { 55.3111, -5.8025 }, { 51.9030, -5.3150 }, { 51.7300, -5.4790 }, { 49.9600, -5.2000 }, { 49.87, -6.45 }, { 50.2200, -3.6400 }, { 51.1290, 1.3110 }, { 54.8400, -5.1200 } }) CHECK(grid(q.first, q.second) != "-");
    for (auto& q : { std::pair<double, double>{ 50.9513, 1.8587 }, { 49.9229, 1.0775 }, { 54.4900, -5.4300 }, { 55.2950, -6.2000 }, { 52.1700, -6.3600 }, { 54.8500, -5.8100 }, { 49.76, 0.37 } }) CHECK(grid(q.first, q.second) == "-");
    auto un = [&](const char* s) { static char l[80]; strcpy(l, s); tools::unquote(l); return std::string(l); }; CHECK(un("t,p,\"a \"\"b\"\", c\"") == "t,p,a \"b\", c" && un("t,p,\"'=1+1\"") == "t,p,=1+1" && un("t,p,old, plain") == "t,p,old, plain" && un("t,p,\"cut off") == "t,p,cut off" && un("t,p") == "t,p" && un("t,p,\"") == "t,p,");
    uint32_t t; auto span = [&](const char* s, uint32_t want) { return tools::parseSpan(s, t) && t == want; }; CHECK(span("10", 600) && span("1:30", 5400) && span("45s", 45) && span("45 sec", 45) && span("2h", 7200) && span("1.5 h", 5400) && span("8 min", 480) && span(" 3m ", 180) && span("0:05", 300) && span("2 hours", 7200) && span("168h", 604800) && span("10MIN", 600) && span("10mins", 600) && span("1hr", 3600) && span("45 secs", 45) && span("2HOURS", 7200));
    for (const char* s : { "", "0", "-5", "abc", "1:60", "1:", "5x", "169h", "0:00", "1.5:10", "10 minutes later", ":30", "nan", "inf", "1e2", "0x10", "1.2.3", "10minx" }) CHECK(!tools::parseSpan(s, t)); tools::fmtSpan(b, sizeof b, 3909); CHECK(!strcmp(b, "1:05:09")); tools::fmtSpan(b, sizeof b, 243); CHECK(!strcmp(b, "4:03")); tools::fmtSpan(b, sizeof b, -12); CHECK(!strcmp(b, "-0:12"));
    tools::Return r = tools::wayBack(4000, true, 4, 7200); CHECK(r.need_s == 3600 && r.spare_s == 3600 && r.ok); r = tools::wayBack(4000, false, 4, 7200); CHECK(near(r.need_s, 5040, 1) && r.ok); r = tools::wayBack(4000, false, 4, 5400); CHECK(!r.ok && r.spare_s > 0); r = tools::wayBack(1000, true, 0, 9999); CHECK(!r.ok); r = tools::wayBack(1e9, true, 1, 0); CHECK(!r.ok && r.need_s == 10000000);
    CHECK(near(tools::lightningKm(3000), 1.03, 0.01)); float z[3] = { 0, 0, 1 }, h[3] = { 0, 0.5f, 0.8660254f }, s1[3] = { 0.05f, 0, 1 }, p1[3] = { 0, 0, 1.2f }, o[3] = { 0, 0, 0 }; CHECK(near(tools::tilt(h, z), 30, 0.01) && near(tools::tilt(z, z), 0, 0.01) && tools::tilt(o, z) == 0); CHECK(!tools::moved(s1, z) && tools::moved(p1, z) && tools::moved(h, z) && tools::moved(o, z));
    CHECK(near(tools::solarTilt(51.5, 1798243200), 74.9, 0.6)); CHECK(near(tools::solarTilt(51.5, 1782043200), 28.1, 0.6)); CHECK(near(tools::solarTilt(51.5, 1789948800), 51.5, 2)); CHECK(near(tools::solarTilt(-33.9, 1798243200), -10.5, 0.8) && tools::solarTilt(10, 1782043200) < -12 && tools::solarTilt(-12.5, 1798243200) > 10);
    tools::Power pw = tools::battery(60, 12, 50, 10); CHECK(near(pw.wh, 360, 0.01) && near(pw.hours, 36, 0.01)); CHECK(tools::battery(60, 12, 50, 0).hours == 0);
    static char o4[6][161]; tools::Report q = {}; CHECK(tools::report(q, "14:05", "TQ 3001 8034", 140, o4) == 0); strcpy(q.what, "Fall"); CHECK(tools::report(q, "14:05", "", 140, o4) == 1 && !strcmp(o4[0], "REPORT 1/1 14:05 | What: Fall"));
    for (char* f : { q.what, q.where, q.hazards, q.need }) { memset(f, 'w', 40); f[40] = 0; } memset(q.hurt, 'h', 20); for (int lim : { 90, 100, 125, 140, 160, 500 }) { int k = tools::report(q, "14:05", "TQ 3001 8034, 51.50000 -0.12000", lim, o4); CHECK(k >= 2 && k <= 6); size_t sum = 0; for (int i = 0; i < k; i++) { CHECK((int)strlen(o4[i]) <= std::min(lim, 160)); sum += strlen(o4[i]); CHECK(o4[i][9] == '0' + k); } CHECK(sum > 250); } }
  {   // your own list
    using namespace stores; Need n; auto ok = [&](const std::string& l, const char* name, stores::Kind k, int want, const char* hint) { return parseNeed(l.c_str(), n) == GOOD && !strcmp(n.name, name) && n.kind == k && n.want == want && !strcmp(n.hint, hint); };
    CHECK(ok("Gas canister,other,4,Fits the stove", "Gas canister", OTHER, 4, "Fits the stove")); CHECK(ok("Water,water,40", "Water", WATER, 40, "")); CHECK(ok("Food;food;14;Two weeks, or more\r\n", "Food", FOOD, 14, "Two weeks, or more")); CHECK(ok("Rope", "Rope", OTHER, 1, "")); CHECK(ok("Name,,2", "Name", OTHER, 2, ""));
    CHECK(ok("\xEF\xBB\xBF\"Matches, long\" , Other , 2 , \"Dry, in a \"\"tin\"\"\"", "Matches, long", OTHER, 2, "Dry, in a \"tin\"")); CHECK(ok("6\" nails,other,20", "6\" nails", OTHER, 20, "")); CHECK(ok("X,other,9999", "X", OTHER, 9999, "")); CHECK(ok(std::string(21, 'x'), std::string(21, 'x').c_str(), OTHER, 1, ""));
    for (const char* b : { "", "\n", " \r\n", "# note, with, a, lot, of, commas", "name,kind,how many,note", "Name;Kind;x;y", ",,,", ";;;" }) CHECK(parseNeed(b, n) == NOTHING);
    for (const char* b : { ",other,1", "X,weapon,1", "X,other,0", "X,other,-2", "X,other,10000", "X,other,lots", "X,other,1.9", "X,other,2x", "X,other,1e3", "X,other,4294967297", "X,other,1,note,more", "\"never closed,other,1", "X\rY,other,1", "Pet food,food,3", "water for pets,water,5" }) CHECK(parseNeed(b, n) == BROKEN);
    std::string big(500, 'x'); CHECK(parseNeed(big.c_str(), n) == BROKEN); CHECK(parseNeed(("X,other,1," + big).c_str(), n) == BROKEN); CHECK(parseNeed(std::string(22, 'x').c_str(), n) == BROKEN); CHECK(ok("X,,," + std::string(47, 'y'), "X", OTHER, 1, std::string(35, 'y').c_str()));
    srand(5); for (int i = 0; i < 20000; i++) { char l[80]; int m = rand() % 79; for (int k = 0; k < m; k++) l[k] = "ab,;\"\n \r#0-9.\xC3\xA9"[rand() % 16]; l[m] = 0; if (parseNeed(l, n) == GOOD) { if (!n.name[0] || n.want < 1 || strlen(n.name) > 21) CHECK(false); } } CHECK(true);
    Need a[3]; parseNeed("Water,water,40", a[0]); parseNeed("Rope", a[1]); parseNeed("rain,water,9", n); CHECK(!needFits(a, 2, n)); parseNeed("ROPE,other,3", n); CHECK(!needFits(a, 2, n)); parseNeed("Food,food,9", n); CHECK(needFits(a, 2, n)); parseNeed("Tape", n); CHECK(needFits(a, 2, n)); parseNeed("rope,food,4", n); CHECK(!needFits(a, 2, n)); parseNeed("Water", n); CHECK(!needFits(a, 1, n)); CHECK(ok("Pet food,other,3", "Pet food", OTHER, 3, "")); }
  {   // whose guides, and whose flash
    using namespace library; for (const char* a : { "ALL", "NZ", "US", "UK", "GB", "ENGLAND" }) CHECK(inRegion(a, EVERYWHERE)); for (const char* a : { "ALL", "NZ", "UK", "GB", "ENGLAND" }) CHECK(inRegion(a, BRITAIN)); for (const char* a : { "ALL", "NZ", "US" }) CHECK(inRegion(a, AMERICA)); CHECK(!inRegion("US", BRITAIN)); for (const char* a : { "UK", "GB", "ENGLAND" }) CHECK(!inRegion(a, AMERICA));
    slots::App o[] = { { 0x10000, 0x330000, 0x10 }, { 0x340000, 0x330000, 0x11 }, { 0x400000, 0x10000, 0x20 } }, back[] = { o[1], o[0] }; CHECK(slots::ours(o, 2, 0x10000) && slots::ours(back, 2, 0x340000)); CHECK(!slots::ours(o, 1, 0x10000) && !slots::ours(o, 3, 0x10000) && !slots::ours(o, 2, 0x160000) && !slots::ours(o, 0, 0));
    slots::App l[] = { { 0x10000, 0x150000, 0x20 }, { 0x170000, 0x230000, 0x10 } }; CHECK(!slots::ours(l, 2, 0x170000)); l[0] = { 0x10000, 0x330000, 0x20 }; l[1] = o[1]; CHECK(!slots::ours(l, 2, 0x340000));
    for (uint32_t t0 : { 0u, 1u, 2u, 41234u, 41235u, 4294950000u, 4294967295u }) { slots::Probation p; CHECK(!p.due(t0)); CHECK(!p.due(t0)); CHECK(!p.due(t0 + 1)); CHECK(!p.due(t0 + 29999)); CHECK(p.due(t0 + 30000)); CHECK(!p.due(t0 + 30001)); CHECK(!p.due(t0 + 39999)); CHECK(p.due(t0 + 40000)); } }
  {   // the suggested list
    using namespace stores; List l = {}; int torch = -1; for (int i = 0; i < KIT_COUNT; i++) { CHECK(strlen(KIT[i].name) < sizeof(stores::Item::name)); if (!strcmp(KIT[i].name, "Torch")) torch = i; for (int j = 0; j < i; j++) CHECK(strcasecmp(KIT[i].name, KIT[j].name)); }
    CHECK(torch > 0 && KIT[0].kind == WATER && KIT[1].kind == FOOD && kitHave(l, KIT[torch]) == 0 && kitFind(l, KIT[torch], 0) == -1 && kitFind(l, KIT[0], 0) == -1 && litres(l) == 0);
    stores::Item a = { "torch", OTHER, 2, 0, 0 }, b = { "Evian", WATER, 6, 2, 0 }, c = { "Big bottle", WATER, 1, 5, 24330 }; l.add(a); l.add(b); l.add(c);
    CHECK(kitHave(l, KIT[torch]) == 2 && litres(l) == 17 && !strcmp(l.it[kitFind(l, KIT[0], 0)].name, "Big bottle") && kitFind(l, KIT[1], 0) == -1); l.use(kitFind(l, KIT[torch], 0), 1); CHECK(kitHave(l, KIT[torch]) == 1); l.use(kitFind(l, KIT[torch], 0), 1); CHECK(kitHave(l, KIT[torch]) == 0 && l.count() == 2);
    uint16_t e; CHECK(parseEach(WATER, "0.5", e) && e == (CL | 50)); CHECK(parseEach(WATER, "500 ml", e) && e == (CL | 50)); CHECK(parseEach(WATER, "500ML", e) && e == (CL | 50)); CHECK(parseEach(WATER, "2", e) && e == 2); CHECK(parseEach(WATER, "1.5", e) && e == (CL | 150)); CHECK(parseEach(WATER, "0.33", e) && e == (CL | 33)); CHECK(parseEach(WATER, "0.7", e) && e == (CL | 70)); CHECK(parseEach(WATER, "2.0", e) && e == 2);
    for (const char* b : { "", "0", "-1", "abc", "0.001", "1 ml", "nan", "inf", "99999999", "500 m", "500 cc", "1/2", "0,5", "2 x", "500 mll", "0x10", "1e3", "ml", " ", "2 litres each", "5 0" }) CHECK(!parseEach(WATER, b, e)); CHECK(parseEach(WATER, " 2 L ", e) && e == 2); CHECK(parseEach(WATER, "1 litre", e) && e == 1); CHECK(parseEach(WATER, "75cl", e) && e == (CL | 75)); CHECK(parseEach(FOOD, "415 kcal", e) && e == 415); CHECK(!parseEach(FOOD, "415 g", e)); CHECK(parseEach(FOOD, "415", e) && e == 415 && !parseEach(FOOD, "0", e) && !parseEach(FOOD, "70000", e));
    List w = {}; stores::Item s18 = { "Small", WATER, 18, 0, 0 }; parseEach(WATER, "0.5", s18.each); w.add(s18); CHECK(litres(w) == 9 && days(w, DEFAULT_PLAN, 0).water == 1); char t[12]; fmtEach(t, sizeof t, s18); CHECK(!strcmp(t, "0.50")); stores::Item back; CHECK(parseLine("Small,water,18,0.50,", back) && back.each == s18.each && back.qty == 18);
    List f = {}; stores::Item old = { "Old beans", FOOD, 5, 4200, 24320 }, fresh = { "Beans", FOOD, 3, 4200, 24400 }, pet = { "Pet food", FOOD, 9, 4200, 0 }; f.add(old); f.add(fresh); f.add(pet);
    CHECK(days(f, DEFAULT_PLAN, 24330).food == 3); int u = kitFind(f, KIT[1], 24330); CHECK(!strcmp(f.it[u].name, "Beans")); f.use(u, 1); CHECK(days(f, DEFAULT_PLAN, 24330).food == 2); int pf = -1; for (int i = 0; i < KIT_COUNT; i++) if (!strcmp(KIT[i].name, "Pet food")) pf = i; CHECK(kitHave(f, KIT[pf]) == 0); pet.kind = OTHER; pet.each = 0; f.add(pet); CHECK(kitHave(f, KIT[pf]) == 9 && kitFind(f, KIT[pf], 0) >= 0); }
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
