
static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; if (fails < 20) printf("FAIL line %d: %s (step %d, cut %d)\n", __LINE__, #c, fail_at, cut_power); } } while (0)
static SavedWifi net(const char* s, const char* p) { SavedWifi w; memset(&w, 0, sizeof w); strcpy(w.ssid, s); strcpy(w.pass, p); return w; }
static bool plain() { for (auto& f : disk) if (f.second.find("hunter2") != std::string::npos) return true; return false; }
static void restart() { fail_at = -1; cyc = 0; boot_us = 0; fresh_count = 0; lockClosed(); lock_seq = 0; lock_until = 0; lockLoad(); }
static bool opens(const char* p) { lock_until = 0; return lockTry(p) == LOCK_OPEN; }
static void start(const char* pin, bool wifi) { disk.clear(); pin_mark = -1; nvs_dead = false; restart(); if (pin) lockSave(pin, "wipe99"); if (wifi) wifiSave(net("home", "hunter2")); }

template <class F, class G> static void everyFailure(const char* pin, bool wifi, F act, G after) {
  for (int mode = 0; mode < 3; mode++) for (int at = 0; at < 200; at++) {   // one step fails, everything from there fails, power goes
    start(pin, wifi);
    steps = 0; fail_at = at; cut_power = mode == 2; keep_failing = mode == 1;
    bool said = false, cut = false;
    try { said = act(); } catch (PowerCut&) { cut = true; }
    bool reached = steps > at;
    int was = fail_at; fail_at = -1;
    if (!cut) {
      bool ram = lockSet();
      auto end = disk;   // carries on with storage working again, memory and flash perhaps apart: an open network must not end up under a PIN
      wifiSave(net("home", "hunter2"));
      restart(); CHECK(!(lockSet() && plain()));
      disk = end;
      restart(); CHECK(!said || ram == lockSet());   // if it said done, that is what is there after a restart
    }
    else restart();
    fail_at = was; int f = fail_at; fail_at = -1;
    after(said, cut);
    if (!reached) { (void)f; break; }
  }
}

int main() {
  SavedWifi w;
  start(NULL, true); CHECK(!lockSet() && wifiLoad(w) && !strcmp(w.pass, "hunter2") && plain());
  CHECK(lockSave("1234", "wipe99")); CHECK(!wifiSaved() && !plain());   // an open copy never survives setting a PIN
  CHECK(wifiSave(net("home", "hunter2")) && wifiLoad(w) && !strcmp(w.pass, "hunter2") && !plain());
  lockClosed(); CHECK(!wifiLoad(w) && !wifiSave(net("a", "b")) && wifiSaved());
  CHECK(lockTry("9999") == LOCK_WRONG && !wifiLoad(w)); CHECK(lockTry("wipe99") == LOCK_WIPE && !wifiLoad(w)); CHECK(opens("1234") && wifiLoad(w) && !strcmp(w.ssid, "home"));
  restart(); CHECK(lockSet() && !wifiLoad(w) && opens("1234") && wifiLoad(w));
  for (int i = 0; i < 6; i++) lockTry("0000"); restart(); CHECK(lk.wrong == 6); CHECK(opens("1234")); restart(); CHECK(lk.wrong == 0);
  CHECK(lockSave("5678", NULL) && !wifiSaved()); restart(); CHECK(!opens("1234") && opens("5678"));
  CHECK(lockSave(NULL, NULL)); restart(); CHECK(!lockSet() && !lockDamaged());
  // left over from another state: never used
  start(NULL, true); std::string open_file = disk["/wifi"]; start("1234", false); disk["/wifi"] = open_file; CHECK(!wifiLoad(w));
  start("1234", true); std::string sealed = disk["/wifi"]; start(NULL, false); disk["/wifi"] = sealed; CHECK(!wifiLoad(w));
  start("1234", true); disk["/wifi"][40] ^= 1; CHECK(!wifiLoad(w));
  start(NULL, true); disk["/wifi.tmp"] = disk["/wifi"]; disk.erase("/wifi"); CHECK(wifiSaved() && wifiLoad(w)); disk["/wifi.tmp"] = "hunter2"; CHECK(wifiForget() && !plain());
  // one copy damaged, both damaged, and the file of alpha 1 and 2
  for (auto f : LOCK_FILES) { start("1234", true); disk[f][9] ^= 4; restart(); CHECK(lockSet() && opens("1234") && wifiLoad(w)); start("1234", false); disk.erase(f); restart(); CHECK(lockSet()); }
  start("1234", false); for (auto f : LOCK_FILES) disk[f][9] ^= 4; restart(); CHECK(!lockSet() && lockDamaged() && lockLost() && !wifiSave(net("a", "hunter2")) && !plain()); CHECK(lockSave("1111", NULL) && !lockDamaged() && wifiSave(net("a", "b")));
  start("1234", false); { LockFile old = lk; disk.clear(); disk["/lock"] = std::string((char*)&old, sizeof old); } restart(); CHECK(lockSet() && opens("1234")); lockTry("0"); CHECK(!disk.count("/lock")); restart(); CHECK(opens("1234"));
  // the newer copy damaged, the older one from before the PIN; and the other way round
  for (int k = 0; k < 2; k++) { start(NULL, false); lockSave(NULL, NULL); auto older = disk[LOCK_FILES[k]]; lockSave("1234", NULL); disk[LOCK_FILES[k]] = older; auto d = disk; restart(); CHECK(opens("1234")); CHECK(disk["/pin1"] == disk["/pin2"]);
    disk = d; disk[LOCK_FILES[!k]][9] ^= 4; restart(); CHECK(!lockSet() && lockDamaged() && !wifiSave(net("a", "hunter2")) && !plain()); disk = d; disk.erase(LOCK_FILES[!k]); restart(); CHECK(lockDamaged()); }
  // nothing can be read at start-up, then storage comes back
  start("1234", false); fail_at = 0; keep_failing = true; cut_power = false; steps = 0; lockClosed(); lock_seq = 0; lockLoad(); CHECK(!lockSet() && lockDamaged()); fail_at = -1; CHECK(!wifiSave(net("a", "hunter2")) && !plain()); restart(); CHECK(opens("1234"));
  start(NULL, true); fail_at = 0; keep_failing = true; steps = 0; CHECK(!wifiForget()); fail_at = -1; CHECK(wifiForget() && !plain());
  start(NULL, false); CHECK(!lockDamaged() && wifiSave(net("a", "b")));
  // a PIN was set, but its files are gone, or nothing can be read or even seen: locked. Never set: open
  start("1234", false); disk.clear(); restart(); CHECK(lockLost());
  for (int pin = 0; pin < 2; pin++) { start(pin ? "1234" : NULL, false); fail_at = 0; keep_failing = true; cut_power = false; steps = 0; lock_seq = 0; lockLoad(); CHECK(lockLost() == (pin == 1)); fail_at = -1; }
  start("1234", false); CHECK(lockSave(NULL, NULL)); disk.clear(); restart(); CHECK(!lockLost());
  auto blind = [] { fail_at = 0; keep_failing = true; cut_power = false; steps = 0; lock_seq = 0; lockLoad(); bool l = lockLost(); fail_at = -1; return l; };
  start("1234", false); pin_mark = -1; CHECK(blind()); start(NULL, false); nvs_dead = true; CHECK(blind());   // nobody can tell: locked
  start("1234", false); disk.clear(); lockWiped(); restart(); CHECK(!lockLost() && !lockSet() && pin_mark == 0);   // erased on purpose
  start("1234", false); disk.clear(); nvs_dead = true; lockWiped(); restart(); CHECK(!lockLost()); nvs_dead = false; CHECK(pin_mark == 1); restart(); CHECK(!lockLost() && pin_mark == 0 && !disk.count("/wiped"));   // the mark could not be cleared then
  start(NULL, false); nvs_dead = true; CHECK(!lockSave("1234", NULL) && !lockSet()); restart(); CHECK(!lockSet() && !lockLost());   // no mark, no promise
  start("1234", false); nvs_dead = true; CHECK(!lockSave("5678", NULL)); restart(); CHECK(opens("1234"));
  start(NULL, false); lockWiped(); CHECK(lockSave("1234", NULL) && !disk.count("/wiped"));
  // whoever never set a PIN is never locked out, whatever goes wrong while saving a network or removing no PIN
  everyFailure(NULL, false, [] { return wifiSave(net("home", "hunter2")); }, [&](bool, bool) { restart(); CHECK(!lockSet() && !lockLost()); });
  everyFailure(NULL, true, [] { return lockSave(NULL, NULL); }, [&](bool, bool) { restart(); CHECK(!lockSet() && !lockLost()); });
  // every step going wrong
  everyFailure(NULL, true, [] { return lockSave("1234", NULL); }, [&](bool said, bool cut) { CHECK(!said || (lockSet() && !lockDamaged())); if (lockSet()) { CHECK(!plain()); CHECK(opens("1234")); } });
  everyFailure("1234", true, [] { return lockSave("5678", NULL); }, [&](bool said, bool cut) { CHECK(lockSet() && !lockDamaged() && !plain()); bool o = opens("1234"), n = opens("5678"); CHECK(o != n); CHECK(!said || n); });
  everyFailure("1234", true, [] { return lockSave(NULL, NULL); }, [&](bool said, bool cut) { CHECK(!lockDamaged() && !plain()); CHECK(!said || !lockSet()); if (lockSet()) CHECK(opens("1234")); });
  everyFailure("1234", false, [] { return lockTry("0000") == LOCK_WRONG; }, [&](bool, bool) { CHECK(lockSet() && opens("1234")); });
  everyFailure("1234", false, [] { return wifiSave(net("home", "hunter2")); }, [&](bool said, bool cut) { CHECK(!plain()); CHECK(opens("1234")); if (said) CHECK(wifiLoad(w) && !strcmp(w.pass, "hunter2")); });
  everyFailure(NULL, true, [] { return wifiForget(); }, [&](bool said, bool cut) { if (said) CHECK(!plain() && !wifiSaved()); });
  start("1234", false); nonces.clear(); for (int i = 0; i < 60; i++) { restart(); opens("1234"); CHECK(wifiSave(net("home", "hunter2"))); } CHECK(nonces.size() == 60);   // a stuck generator and a restart before each
  printf("%d checks, %d failed\n", checks, fails);
  return fails != 0;
}
