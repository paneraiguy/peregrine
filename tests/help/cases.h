static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
static void fix(double la, double lo) { gps_pos.lat = la; gps_pos.lon = lo; gps_pos.at = 1; gps_pos_ms = now_ms; }
static void run(int secs, int fix_every = 0, double step = 0) { static double la = 51; for (int i = 0; i < secs; i++) { now_ms += 1000; if (fix_every && i % fix_every == 0) fix(la += step, 0); helpLoop(); } }
static void fresh() { sent.clear(); disk.clear(); writes = 0; air = radio_ok = priv = disk_ok = true; memset(&gps_pos, 0, sizeof gps_pos); memset(&help, 0, sizeof help); memset(&help_kept, 0, sizeof help_kept); help_failed = help_owed = help_wait_fix = false; memcpy(prefs.group, "\1family", 7); now_ms += 100000; gps_asked = 0; }
static void reboot() { memset(&help, 0, sizeof help); help_failed = help_owed = help_wait_fix = help_pos_good = false; help_at = help_retry = 0; helpBoot(); }
static int helps() { int n = 0; for (auto& s : sent) n += s.kind == checkin::HELP; return n; }

int main() {
  fresh(); CHECK(helpStart() && helps() == 1); run(3590); CHECK(helps() == 6); run(1150); CHECK(helps() == 6); run(100); CHECK(helps() == 7);   // every 10 minutes for an hour, then every 30
  fresh(); helpStart(); uint32_t t0 = now_ms; run(3590, 1); int scheduled = help.sent; CHECK(scheduled == 6 && helps() == 7);   // a fix every second at one place: one better position, not a second schedule
  fresh(); helpStart(); run(3590, 1, 0.0001); CHECK(help.sent == 6 && helps() <= 12);   // on the move: at most one extra for each
  fresh(); fix(51, 0); helpStart(); run(30); CHECK(helpNote("broken ankle") && helps() == 2 && sent[1].note == "broken ankle"); run(560); CHECK(helps() == 2); run(20); CHECK(helps() == 3);   // a note doesn't move the next one
  fresh(); fix(51, 0); helpStart(); run(30); air = false; CHECK(!helpNote("cold")); run(15); air = true; run(10); CHECK(helps() == 2 && help.sent == 1); run(530); CHECK(helps() == 2); run(30); CHECK(helps() == 3 && help.sent == 2);   // a note that fails is tried again, as a note
  fresh(); fix(51, 0); helpStart(); run(30); air = false; helpNote("cold"); run(600); air = true; run(25); CHECK(helps() == 2 && help.sent == 2); run(560); CHECK(helps() == 2); run(40); CHECK(helps() == 3);   // still failing when the next one is due: one message for both
  fresh(); helpStart(); air = false; fix(51, 0); helpLoop(); air = true; run(25); CHECK(helps() == 2 && help.sent == 1 && sent[1].age <= 60);   // a better position that failed
  fresh(); disk_ok = false; helpStart(); disk_ok = true; run(25); reboot(); CHECK(help.active);   // stored late, but stored
  fresh(); now_ms = UINT32_MAX - 300000; helpStart(); run(3000); CHECK(helps() == 6);   // after 49 days
  fresh(); air = false; CHECK(!helpStart() && helpFailed() && helpNextSecs() <= 20); int w = writes; run(600); CHECK(writes == w && helps() == 0); air = true; run(21); CHECK(helps() == 1 && help.sent == 1); run(590); CHECK(helps() == 1); run(20); CHECK(helps() == 2);   // no wear on flash while nothing goes out
  fresh(); air = false; helpStart(); run(5); air = true; fix(51, 0); helpLoop(); CHECK(helps() == 1); run(60); CHECK(helps() == 1); run(560); CHECK(helps() == 2);   // the position gets it out first: not twice
  fresh(); fix(51, 0); helpStart(); helpCancel(); run(100); air = false; helpStart(); run(5); fix(51, 0); helpLoop(); air = true; run(25); CHECK(sent.back().kind == checkin::HELP && sent.back().age <= 60);   // nothing is carried over from the call before
  fresh(); fix(51, 0); now_ms += 40 * 60000; helpStart(); CHECK(sent[0].age == 2400); run(5); fix(51, 0); helpLoop(); CHECK(helps() == 2 && sent[1].age == 0);   // they had an old one
  fresh(); priv = false; helpStart(); run(1200, 1, 0.001); CHECK(gps_asked == 0 && helps() == 3);   // public: no positions, so nothing extra
  fresh(); helpStart(); run(700); reboot(); CHECK(help.active && helpNextSecs() <= 15); int before = helps(); run(3); fix(51, 0); helpLoop(); run(60); CHECK(helps() == before + 1); run(560); CHECK(helps() == before + 2);   // carries on after a restart, once
  fresh(); helpStart(); CHECK(helpCancel() && !helpUnsaved() && sent.back().kind == checkin::OK); reboot(); CHECK(!help.active); run(2000); CHECK(helps() == 1);
  fresh(); helpStart(); disk_ok = false; CHECK(helpCancel() && helpUnsaved()); run(60); CHECK(helpUnsaved()); disk_ok = true; run(25); CHECK(!helpUnsaved()); reboot(); CHECK(!help.active);   // the end is stored as soon as it can be
  fresh(); helpStart(); helpCancel(); helpStart(); reboot(); CHECK(help.active);   // the second call too
  fresh(); helpStart(); memcpy(prefs.group, "\1others", 7); sent.clear(); run(1300); CHECK(helps() == 0 && helpFailed()); CHECK(!helpCancel() && sent.empty());   // never to a group that didn't get the call
  fresh(); struct { uint8_t active, sent; char note[32]; } old = { 1, 3, "alpha" }; disk["/help"] = std::string((char*)&old, 34); reboot(); CHECK(help.active && !strcmp(help.note, "alpha") && !memcmp(help.conv, prefs.group, 7)); run(16); CHECK(helps() == 1);
  printf("%d help checks, %d failed\n", checks, fails);
  return fails != 0;
}
