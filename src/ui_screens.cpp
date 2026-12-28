#include <mbedtls/base64.h>
#include "ui_field.h"
#include "field_app.h"
#include "fetch.h"
#include "ui.h"
#include "target.h"
#include "chat_client.h"
#include "presets.h"
#include "wardrive.h"

static const Screen TABS[] = { S_INBOX, S_CONTACTS, S_REPEATERS, S_RADIO, S_TEST };   // Mesh's pages; the last only if on

static Screen screen;
static uint8_t inbox_conv[CONV_ID_LEN];   // the selected one: new messages change the order
static bool inbox_follow;
static Screen chat_back;               // where Esc goes from a chat
static Screen contact_back;            // where Esc goes from contact details
static int sel, top;                   // list cursor
static char input[MAX_TEXT_LEN + 1];   // compose line / text editor
static uint8_t cur_conv[CONV_ID_LEN];  // open chat, or selected contact (as a DM conv id)
static int chat_scroll;                // lines scrolled up from the newest
static int reply_back;                 // Fn+R: how many distinct senders back the @mention is
static bool from_settings;             // region screen opened from SET
#define REGION_ROW 2                   // SET_REGION: back from the region list to its row
static bool armed;                     // destructive key pressed once, press again to confirm
static char filter[16];                // contacts: typed name filter
static bool picking;                   // chat: quick-reply list shown instead of the history
static int quick_edit;                 // quick reply being edited (quickCount() = a new one)
static bool loc_wait;                  // chat: waiting for a GPS fix to add "my location" to the compose line
static uint32_t loc_prev;              // gps_pos.at when the fix was asked for

static bool radioSettingStored() {   // read back what the next start will see
  Prefs p = {};
  return prefsRead(p) && p.radio_off == prefs.radio_off && p.onboarded == prefs.onboarded;
}

bool radioReady() {
  if (radio_ok) return true;
  toast(prefs.radio_off ? "Radio is off: see Settings" : "No radio: check the LoRa cap");
  return false;
}

void go(Screen s) {
  fieldChange(screen, s);
  screen = s;
  sel = top = 0;
  armed = inbox_follow = false;
}

bool screenShowsConv(const uint8_t conv[]) {
  return screen == S_CHAT && memcmp(conv, cur_conv, CONV_ID_LEN) == 0;
}

static void openChat(const uint8_t conv[], Screen back) {
  memcpy(cur_conv, conv, CONV_ID_LEN);
  chat_back = back;
  chat_scroll = 0;
  reply_back = 0;
  picking = false;
  loc_wait = false;
  input[0] = 0;
  screen = S_CHAT;
}

static ContactInfo* roomByConv(const uint8_t conv[]) {   // NULL if it's a channel or a person
  ContactInfo* c = conv[0] == CONV_DM ? client.contactByConv(conv) : NULL;
  return c && c->type == ADV_TYPE_ROOM ? c : NULL;
}

// channels show their own name ("Public", "#hashtag", private name), DMs "@name"
static void convName(char* dest, int sz, const uint8_t conv[]) {
  if (conv[0] == CONV_CHANNEL) {
    ChannelDetails ch;
    int idx = client.channelByConv(conv);
    snprintf(dest, sz, "%s", idx >= 0 && the_mesh.getChannel(idx, ch) ? ch.name : "?");
  } else {
    ContactInfo* c = client.contactByConv(conv);
    if (c) snprintf(dest, sz, c->type == ADV_TYPE_ROOM ? "[R]%s" : "@%s", c->name);
    else snprintf(dest, sz, "@%02x%02x%02x", conv[1], conv[2], conv[3]);
  }
}

static void openChannel(int idx, Screen back) {
  ChannelDetails ch;
  uint8_t conv[CONV_ID_LEN];
  the_mesh.getChannel(idx, ch);
  convOfChannel(conv, ch.channel);
  openChat(conv, back);
}

// ================================================================ text editor (name, channel, frequency, clock)

enum { F_NAME, F_CH_NAME, F_CH_KEY, F_FREQ, F_CLOCK, F_QUICK, F_SCOPE, F_ROOM, F_ASK };
struct EditField { const char* title; const char* prompt; const char* help; uint8_t max_len; };
static EditField FIELDS[] = {
  { "Name",      "Your name on the mesh:",       "Everyone nearby sees it.",    31 },
  { "Add channel",   "Name (with # it is public):",  "No #: private, with a key",   30 },
  { "Add channel",   "Its key, or Enter to make one:", "Type it from the other device", 80 },
  { "Frequency",      "Frequency in MHz:",            "868.000 to 923.000",       10 },
  { "Clock",     "Local date and time:",         "YYYY-MM-DD HH:MM",         16 },
  { "Quick reply",   "Quick reply text:",            "Empty removes it.",        QUICK_LEN - 1 },
  { "Region scope",     "Region scope (as repeaters):", "Empty = no scope",         30 },
  { "Room login",    "Room password:",               "Empty if it has none",     ROOM_PASS_LEN - 1 },
  { "", "", "", 30 },   // askText()
};
static int edit_field;
static Screen edit_back;
static int edit_back_sel;
static char new_channel[32];   // name typed in F_CH_NAME, waiting for its key

static void startEdit(int field, const char* initial, Screen back) {
  StrHelper::strncpy(input, initial, sizeof(input));
  edit_field = field;
  edit_back = back;
  edit_back_sel = sel;
  go(S_EDIT);
}

static void endEdit() {
  go(edit_back);
  sel = edit_back_sel;   // back on the same row
}

static void (*ask_done)(const char*);
void askText(const char* title, const char* prompt, const char* help, int max_len, const char* initial, Screen back, void (*done)(const char*)) {
  FIELDS[F_ASK] = { title, prompt, help, (uint8_t)min(max_len, 120) };
  ask_done = done;
  startEdit(F_ASK, initial, back);
}

static int hexDecode(uint8_t* dest, const char* src, int max) {
  int n = strlen(src) / 2;
  if (n > max || (int)strlen(src) != n * 2) return 0;
  for (int i = 0; i < n; i++) {
    char b[3] = { src[i * 2], src[i * 2 + 1], 0 };
    if (!isxdigit(b[0]) || !isxdigit(b[1])) return 0;
    dest[i] = strtoul(b, NULL, 16);
  }
  return n;
}

static bool joinChannel(const char* name, const uint8_t* secret, int len) {
  int idx = client.joinChannel(name, secret, len);
  if (idx < 0) { toast("Channel list full"); go(S_INBOX); return false; }
  toast("Joined channel");
  openChannel(idx, S_INBOX);
  return true;
}

static int key_channel;
static void keyEditEnter() {
  switch (edit_field) {
    case F_NAME:
      if (!input[0]) return;
      StrHelper::strncpy(client.node().node_name, input, sizeof(client.node().node_name));
      if (!prefs.onboarded) { go(S_TZ); return; }
      client.saveNode();
      toast("Saved (restart for Bluetooth)");
      break;

    case F_CH_NAME:
      if (strlen(input) < 2) return;
      if (input[0] == '#') {   // hashtag channel: key = first 16 bytes of sha256("#name"), lowercase like the apps
        for (char* p = input; *p; p++) *p = tolower(*p);
        uint8_t secret[16];
        mesh::Utils::sha256(secret, sizeof(secret), (const uint8_t*)input, strlen(input));
        joinChannel(input, secret, sizeof(secret));
      } else {
        StrHelper::strncpy(new_channel, input, sizeof(new_channel));
        startEdit(F_CH_KEY, "", S_INBOX);
      }
      return;

    case F_CH_KEY: {
      uint8_t secret[32];
      if (!input[0]) {   // a new one, shown so that it can be typed into the others
        channelKeyMake(secret);
        if (!joinChannel(new_channel, secret, 16)) return;
        int idx = client.channelByConv(cur_conv);
        if (idx >= 0) { key_channel = idx; go(S_KEY); }
        return;
      }
      char* w = input;
      for (const char* p = input; *p; p++) if (*p != ' ') *w++ = *p;   // shown in groups of four
      *w = 0;
      int len = hexDecode(secret, input, sizeof(secret));
      size_t blen = 0;
      if (len == 0 && mbedtls_base64_decode(secret, sizeof(secret), &blen, (const uint8_t*)input, strlen(input)) == 0) len = blen;
      if (len != 16 && len != 32) { toast("Not a whole key: check it"); return; }
      joinChannel(new_channel, secret, len);
      return;
    }

    case F_FREQ: {
      float f = atof(input);
      if (f < 868.0f || f > 923.0f) { toast("Out of range 868-923"); return; }
      client.node().freq = f;
      client.saveNode();
      prefs.region = REGION_CUSTOM;
      prefsSave();
      client.applyRadio();
      toast("Radio retuned");
      break;
    }

    case F_QUICK:
      if (quick_edit >= quickCount() && !input[0]) break;   // empty new reply: nothing to add
      StrHelper::strncpy(quick[quick_edit], input, QUICK_LEN);
      quickSave();
      break;

    case F_SCOPE: {   // MeshCore's default flood scope (shared with the app): key = sha256("#name"), 16 bytes
      NodePrefs& np = client.node();
      char* name = input[0] == '#' ? input + 1 : input;
      for (char* p = name; *p; p++) *p = tolower(*p);
      memset(np.default_scope_name, 0, sizeof(np.default_scope_name));
      memset(np.default_scope_key, 0, sizeof(np.default_scope_key));
      if (name[0]) {
        char tag[32];
        snprintf(tag, sizeof(tag), "#%s", name);
        StrHelper::strncpy(np.default_scope_name, name, sizeof(np.default_scope_name));
        mesh::Utils::sha256(np.default_scope_key, sizeof(np.default_scope_key), (const uint8_t*)tag, strlen(tag));
      }
      client.saveNode();
      toast(name[0] ? "Sends use this scope" : "No region scope");
      break;
    }

    case F_ASK: {   // the answer may open another question, so leave the editor first
      static char answer[121];
      StrHelper::strncpy(answer, input, sizeof(answer));
      memset(input, 0, sizeof(input));
      endEdit();
      ask_done(answer);
      memset(answer, 0, sizeof(answer));
      return;
    }

    case F_ROOM: {
      if (!radioReady()) return;
      ContactInfo* c = roomByConv(cur_conv);
      if (!c) break;
      client.loginRoom(*c, input);
      toast("Logging in...");
      openChat(cur_conv, S_CONTACT);
      return;
    }

    case F_CLOCK: {
      int y, mo, d, h, mi;
      if (sscanf(input, "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) != 5 || y < 2025 || y > 2037 ||
          mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) {
        toast("Format: YYYY-MM-DD HH:MM");
        return;
      }
      struct tm t = {};
      t.tm_year = y - 1900;
      t.tm_mon = mo - 1;
      t.tm_mday = d;
      t.tm_hour = h;
      t.tm_min = mi;
      time_t at = mktime(&t);
      if (t.tm_mday != d || t.tm_mon != mo - 1) { toast("There is no such date"); return; }   // 31 February
      client.setClock(at - prefs.tz_hours * 3600, CLOCK_MANUAL);   // no TZ is set: mktime is UTC
      toast("Clock set");
      break;
    }
  }
  endEdit();
}

static void drawEdit() {
  const EditField& f = FIELDS[edit_field];
  drawStatus(prefs.onboarded ? f.title : "Set up, 2 of 4");
  drawRow(0, false, f.prompt);
  drawInput(2, input, 2);
  drawRow(4, false, f.help, NULL, C_DIM);
  drawHints("Enter ok   ` back");
}

static char new_pin[12];
static void secretsClear() { memset(new_pin, 0, sizeof(new_pin)); dlClear(); }   // typed for a question that was left half way
static void keyEdit(const Key& k) {
  editText(input, FIELDS[edit_field].max_len, k);
  if (k.code == K_ENTER) keyEditEnter();
  else if (k.code == K_BACK && !prefs.onboarded) go(S_REGION);
  else if (k.code == K_BACK) {
    if (edit_field == F_ASK) { memset(input, 0, sizeof(input)); secretsClear(); }
    endEdit();
  }
}

// ================================================================ onboarding / region

static void applyPreset(int i) {
  const RegionPreset& p = PRESETS[i];
  NodePrefs& np = client.node();
  prefs.region = i;
  np.freq = p.freq;
  np.bw = p.bw;
  np.sf = p.sf;
  np.cr = p.cr;
  np.path_hash_mode = p.path_hash_size - 1;
}

static void drawRegion() {
  drawStatus(from_settings ? "Region" : "Set up, 1 of 4");
  for (int r = 0; r < BODY_ROWS && top + r < NUM_PRESETS; r++) {
    char f[10];
    snprintf(f, sizeof(f), "%.3f", PRESETS[top + r].freq);
    drawRow(r, top + r == sel, PRESETS[top + r].title, f);
  }
  drawHints(from_settings ? "; . move  Enter ok  ` back" : "; . move    Enter: this one");
}

static void keyRegion(const Key& k) {
  listMove(sel, top, NUM_PRESETS, k);
  if (k.code == K_ENTER) {
    applyPreset(sel);
    if (from_settings) {
      prefsSave();
      client.saveNode();
      client.applyRadio();
      toast("Radio retuned");
      go(S_SETTINGS);
      sel = REGION_ROW;
    } else {
      startEdit(F_NAME, client.node().node_name, S_REGION);
    }
  } else if (k.code == K_BACK && from_settings) {
    go(S_SETTINGS);
    sel = REGION_ROW;
  }
}

static void drawTz() {
  char s[16];
  drawStatus("Set up, 3 of 4");
  drawRow(0, false, "Your time zone:");
  snprintf(s, sizeof(s), "< UTC%+d >", prefs.tz_hours);
  drawRow(2, false, s);
  drawRow(4, false, "UK 0, summer +1. New York -5", NULL, C_DIM);
  drawRow(5, false, "Clock sets from GPS or mesh.", NULL, C_DIM);
  drawHints(", / change  Enter ok  ` back");
}

static void keyTz(const Key& k) {
  if (k.code == K_LEFT || k.code == K_RIGHT) {
    prefs.tz_hours = constrain(prefs.tz_hours + (k.code == K_RIGHT ? 1 : -1), -12, 14);
  } else if (k.code == K_ENTER) {
    go(S_CONFIRM);
  } else if (k.code == K_BACK) {
    startEdit(F_NAME, client.node().node_name, S_REGION);
  }
}

static void drawConfirm() {
  char s[COLS + 1];
  drawStatus("Set up, 4 of 4");
  NodePrefs& np = client.node();
  drawRow(0, false, "Name", np.node_name);
  drawRow(1, false, "Region", PRESETS[prefs.region].title);
  snprintf(s, sizeof(s), "%.3f MHz  %d dBm", np.freq, np.tx_power_dbm);
  drawRow(2, false, s);
  snprintf(s, sizeof(s), "SF%d  BW%g  CR%d", np.sf, np.bw, np.cr);
  drawRow(3, false, s);
  snprintf(s, sizeof(s), "UTC%+d", prefs.tz_hours);
  drawRow(4, false, "Time zone", s);
  drawRow(5, false, "No antenna on it? Press R", NULL, C_ALERT);
  hall::drawFooter(hg, "Enter radio on", "R off    ` back");
}

static void keyConfirm(const Key& k) {
  if (k.code == K_CHAR && (k.ch == 'r' || k.ch == 'R')) {   // finish without ever transmitting
    prefs.onboarded = 1;
    prefs.radio_off = 1;
    client.saveNode();
    if (prefsSave() && radioSettingStored()) { uiBare("The radio is off", "Restarting", false); delay(900); ESP.restart(); }
    prefs.onboarded = 0;   // not stored: stay here, where nothing is sent
    toast("Couldn't save: storage problem");
    return;
  }
  if (k.code == K_ENTER) {
    prefs.onboarded = 1;
    prefsSave();
    client.saveNode();
    client.applyRadio();
    bluetoothApply();
    go(S_HOME);   // nothing is announced: G0 does that when you want to be found
    if (radio_ok) toast("Radio on. G0 (top) announces you");
  } else if (k.code == K_BACK) {
    go(S_TZ);
  }
}

// ================================================================ inbox

struct ConvItem { uint8_t conv[CONV_ID_LEN]; uint32_t last_ts; uint8_t unread, order; };
#define MAX_CONVS (MAX_GROUP_CHANNELS + MSG_LOG_SIZE)   // never one too many
static ConvItem convs[MAX_CONVS];
static int nconvs;

static ConvItem* findConv(const uint8_t conv[]) {
  for (int i = 0; i < nconvs; i++) if (memcmp(convs[i].conv, conv, CONV_ID_LEN) == 0) return &convs[i];
  return NULL;
}

// newest activity first: channels and DM threads mixed; conversations without messages last, channels in order
static void buildConvs() {
  nconvs = 0;
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS && nconvs < MAX_CONVS; i++) {
    if (!the_mesh.getChannel(i, ch) || !ch.name[0]) continue;
    memset(&convs[nconvs], 0, sizeof(ConvItem));
    convOfChannel(convs[nconvs++].conv, ch.channel);
  }
  for (int i = 0; i < msgCount(); i++) {
    Msg* m = msgAt(i);
    ConvItem* c = findConv(m->conv);
    if (!c && nconvs < MAX_CONVS) {
      c = &convs[nconvs++];
      memcpy(c->conv, m->conv, CONV_ID_LEN);
      c->unread = 0;
    }
    if (!c) continue;
    c->last_ts = m->ts;
    c->unread += m->unread;
  }
  for (int i = 0; i < nconvs; i++) convs[i].order = i;   // ties (no messages) keep channel order
  qsort(convs, nconvs, sizeof(ConvItem), [](const void* a, const void* b) {
    const ConvItem* x = (const ConvItem*)a;
    const ConvItem* y = (const ConvItem*)b;
    if (x->last_ts != y->last_ts) return x->last_ts < y->last_ts ? 1 : -1;
    return (int)x->order - (int)y->order;
  });
}

static char inbox_name[hall::LIST_ROWS][34], inbox_age[hall::LIST_ROWS][8];
static hall::Row inbox_rows[hall::LIST_ROWS];
static int inbox_n;

static void inboxNow() {
  buildConvs();
  if (inbox_follow) {
    const ConvItem* c = findConv(inbox_conv);
    if (c) sel = c - convs; else armed = false;
  }
}
static void inboxKeep() { inbox_follow = sel < nconvs; if (inbox_follow) memcpy(inbox_conv, convs[sel].conv, CONV_ID_LEN); }
static void prepareInbox() {
  inboxNow();
  listMove(sel, top, nconvs, Key{K_NONE}, hall::LIST_ROWS);
  inboxKeep();
  for (inbox_n = 0; inbox_n < hall::LIST_ROWS && top + inbox_n < nconvs; inbox_n++) {
    const ConvItem& c = convs[top + inbox_n];
    bool confirm = armed && top + inbox_n == sel;
    if (confirm) strcpy(inbox_name[inbox_n], "Press X again to remove");
    else convName(inbox_name[inbox_n], sizeof(inbox_name[0]), c.conv);
    inbox_age[inbox_n][0] = 0;
    if (c.last_ts && !confirm) fmtAge(inbox_age[inbox_n], c.last_ts);
    inbox_rows[inbox_n] = { inbox_name[inbox_n], inbox_age[inbox_n], NULL, confirm ? (uint8_t)0 : c.unread, confirm };
  }
}

static void drawInbox() {
  drawStatus("Mesh");
  hall::drawList(hg, hall::MESH, inbox_rows, inbox_n, sel - top);
  hall::drawFooter(hg, "Enter open  Tab next", "A add  K key  X");
}

static void keyInbox(const Key& k) {
  inboxNow();
  listMove(sel, top, nconvs, k, hall::LIST_ROWS);
  inboxKeep();
  bool x = k.code == K_CHAR && (k.ch == 'x' || k.ch == 'X');
  if (!x) armed = false;
  if (k.code == K_CHAR && (k.ch == 'k' || k.ch == 'K') && sel < nconvs) {
    ChannelDetails ch;
    int idx = convs[sel].conv[0] == CONV_CHANNEL ? client.channelByConv(convs[sel].conv) : -1;
    if (idx < 1 || !the_mesh.getChannel(idx, ch) || ch.name[0] == '#') toast("Only private channels have a key to share");
    else { key_channel = idx; go(S_KEY); }
    return;
  }

  if (k.code == K_ENTER && nconvs) {
    openChat(convs[sel].conv, S_INBOX);
    if (ContactInfo* c = roomByConv(cur_conv)) client.refreshRoom(*c);
  } else if (k.code == K_CHAR && (k.ch == 'a' || k.ch == 'A')) {
    startEdit(F_CH_NAME, "#", S_INBOX);
  } else if (x && nconvs) {
    const uint8_t* conv = convs[sel].conv;
    int idx = conv[0] == CONV_CHANNEL ? client.channelByConv(conv) : -1;
    if (idx == 0) {
      toast("Public can't be removed");
    } else if (helpActive() && !memcmp(conv, prefs.group, CONV_ID_LEN)) {
      toast("Cancel the call for help first");
    } else if (!armed) {
      armed = true;
    } else {
      armed = false;
      if (idx > 0) client.leaveChannel(idx); else msgsDeleteConv(conv);
      toast(idx > 0 ? "Left channel" : "Thread deleted");
    }
  }
}

// ================================================================ chat

// Who wrote an incoming message, and where its text starts: channel texts are "name: text", room posts carry the
// author's key prefix, a DM is from the contact.
static const char* msgSender(const Msg* m, char* name, int sz) {
  if (m->conv[0] == CONV_CHANNEL) {
    const char* p = strstr(m->text, ": ");
    snprintf(name, sz, "%.*s", p ? (int)(p - m->text) : 0, m->text);
    return p ? p + 2 : m->text;
  }
  ContactInfo* c = client.contactByConv(m->conv);
  if (c && c->type == ADV_TYPE_ROOM && m->ack) {
    const uint8_t* key = (const uint8_t*)&m->ack;
    c = the_mesh.lookupContactByPubKey(key, 4);
    if (!c) mesh::Utils::toHex(name, key, 4);
  } else if (!c) {
    strcpy(name, "?");
  }
  if (c) snprintf(name, sz, "%s", c->name);
  return m->text;
}

// The open conversation, newest first, as far back as the screen can scroll.
struct ChatText { char sender[32], time[8], state[16]; };
static ChatText chat_text[hall::CHAT_LINES / 2];   // a message takes at least two lines
static hall::ChatMsg chat_msgs[hall::CHAT_LINES / 2];
static hall::ChatLine chat_lines[hall::CHAT_LINES];
static int chat_nlines;

static void buildChat() {
  int n = 0;
  bool is_channel = cur_conv[0] == CONV_CHANNEL;
  for (int i = msgCount() - 1; i >= 0 && n < hall::CHAT_LINES / 2; i--) {
    Msg* m = msgAt(i);
    if (memcmp(m->conv, cur_conv, CONV_ID_LEN) != 0) continue;
    ChatText& t = chat_text[n];
    const char* body = m->text;
    if (m->out) {
      strcpy(t.sender, "You");
      if (is_channel) { const char* p = strstr(m->text, ": "); if (p) body = p + 2; }
    } else {
      body = msgSender(m, t.sender, sizeof(t.sender));
    }
    if (client.clockSynced()) fmtTime(t.time, m->ts); else strcpy(t.time, "--:--");
    static const char* STATUS[] = { "", "sending", "", "delivered", "not delivered" };
    if (is_channel && m->out && m->status == ST_SENT) {   // no ACKs on channels: show repeaters heard re-sending it
      if (m->attempt) snprintf(t.state, sizeof(t.state), "heard by %d", m->attempt); else strcpy(t.state, "sent");
    } else {
      strcpy(t.state, STATUS[m->status]);
    }
    chat_msgs[n++] = { t.sender, body, t.time, t.state, m->out != 0, m->status == ST_FAILED };
  }
  chat_nlines = hall::chatLayout(chat_msgs, n, chat_lines, hall::CHAT_LINES);
}

static void markConvRead() {
  bool marked = false;
  for (int i = 0; i < msgCount(); i++) {
    Msg* m = msgAt(i);
    if (m->unread && memcmp(m->conv, cur_conv, CONV_ID_LEN) == 0) { m->unread = 0; marked = true; }
  }
  if (marked) msgsChanged();
}

// Quick replies: Enter on an empty compose line lists them in place of the history; one goes into the compose
// line (still editable), Enter again sends it.
// The last row, "0 My location" (0 after 9, as on a phone keypad), adds a fresh GPS position.
static void drawQuickPick() {
  int n = quickCount();
  listMove(sel, top, n + 1, Key{K_NONE});
  for (int r = 0; r < BODY_ROWS && top + r <= n; r++) {
    int i = top + r;
    char s[COLS + 1];
    if (i == n) strcpy(s, "0 My location (GPS)");
    else snprintf(s, sizeof(s), "%d %s", i + 1, quick[i]);
    drawRow(r, i == sel, s);
  }
  drawHints("Enter use   0-8 pick   ` back");
}

static int chatMaxLen() {   // channel texts go out as "name: text"
  if (roomByConv(cur_conv)) return ROOM_MAX_POST;
  return cur_conv[0] == CONV_CHANNEL ? MAX_TEXT_LEN - strlen(client.node().node_name) - 2 : MAX_TEXT_LEN;
}

// "geo:" URI (RFC 5870): phones open it in a map app; ~ = rough accuracy
static void addLocation() {
  char s[48];
  snprintf(s, sizeof(s), "%sgeo:%.5f,%.5f ~%um", input[0] && input[strlen(input) - 1] != ' ' ? " " : "",
           gps_pos.lat, gps_pos.lon, gps_pos.acc_m);
  int room = chatMaxLen() - strlen(input);
  if (room > 0) strncat(input, s, room);
}

static void pickLocation() {
  gpsRequest();
  if (!gps_req) { addLocation(); return; }   // the last fix is under a minute old
  loc_wait = true;
  loc_prev = gps_pos.at;
}

static void prepareChat() {
  markConvRead();
  buildChat();
  int over = chat_nlines - hall::chatVisible(hall::composeLines(input));
  if (chat_scroll > over) chat_scroll = max(0, over);
}

static void drawChat() {
  char title[34];
  convName(title, sizeof(title), cur_conv);
  char clock[8], right[28];
  if (client.clockSynced()) fmtTime(clock, client.now()); else strcpy(clock, "--:--");
  hall::chatHint(right, sizeof(right), clock, picking ? 0 : chat_scroll, picking ? 0 : strlen(input), chatMaxLen());
  hall::drawHeader(hg, hall::MESH, title, right);
  if (picking) { drawQuickPick(); return; }
  if (chat_nlines == 0 && !loc_wait) hall::drawEmpty(hg, hall::MESH, "No messages yet", "");   // under the compose box
  if (loc_wait) {
    char s[40];
    snprintf(s, sizeof(s), "Finding your position, %d satellites", gpsSats());
    hall::drawEmpty(hg, hall::MESH, s, "Press ` to cancel");
  }
  hall::drawChat(hg, chat_msgs, chat_lines, loc_wait ? 0 : chat_nlines, chat_scroll, input, caret_on);
}

// Puts "@[sender] " (the MeshCore apps' mention format) in front of the compose line. Each press goes one
// distinct sender further back, newest first, and wraps around.
static void mentionSender(int max_len) {
  char names[8][32];
  int n = 0;
  for (int i = msgCount() - 1; i >= 0 && n < 8; i--) {
    Msg* m = msgAt(i);
    if (m->out || memcmp(m->conv, cur_conv, CONV_ID_LEN) != 0) continue;
    msgSender(m, names[n], sizeof(names[n]));
    if (!names[n][0]) continue;
    bool seen = false;
    for (int j = 0; j < n; j++) seen |= strcmp(names[j], names[n]) == 0;
    if (!seen) n++;
  }
  if (n == 0) { toast("No one to reply to yet"); return; }

  const char* body = input;   // drop a previous mention
  if (strncmp(input, "@[", 2) == 0 && strstr(input, "] ")) body = strstr(input, "] ") + 2;
  char s[MAX_TEXT_LEN + 1];
  snprintf(s, sizeof(s), "@[%s] %s", names[reply_back % n], body);
  s[max_len] = 0;
  strcpy(input, s);
  reply_back++;
}

static void keyQuickPick(const Key& k, int max_len) {
  int n = quickCount();
  Key m = k;   // ; and . move without Fn: nothing is being typed here
  if (k.code == K_CHAR && !k.fn && k.ch == ';') m.code = K_UP;
  if (k.code == K_CHAR && !k.fn && k.ch == '.') m.code = K_DOWN;
  listMove(sel, top, n + 1, m);
  int pick = -1;
  if (m.code == K_ENTER) pick = sel;
  else if (m.code == K_CHAR && !k.fn && k.ch >= '1' && k.ch < '1' + n) pick = k.ch - '1';
  else if (m.code == K_CHAR && !k.fn && k.ch == '0') pick = n;
  else if (m.code == K_BACK) picking = false;
  else if (m.code == K_CHAR || m.code == K_DEL) {   // typing instead: close the list, keep the key
    picking = false;
    editText(input, max_len, k);
  }
  if (pick < 0) return;
  picking = false;
  if (pick == n) pickLocation();
  else StrHelper::strncpy(input, quick[pick], max_len + 1);
}

static void keyChat(const Key& k) {
  bool is_channel = cur_conv[0] == CONV_CHANNEL;
  int max_len = chatMaxLen();
  if (picking) { keyQuickPick(k, max_len); return; }
  if (loc_wait && k.code == K_BACK) { loc_wait = false; toast("Location cancelled"); return; }
  if ((is_channel || roomByConv(cur_conv)) && k.code == K_CHAR && k.fn && (k.ch == 'r' || k.ch == 'R')) {
    mentionSender(max_len);
    return;
  }
  if (editText(input, max_len, k)) return;

  if (k.code == K_UP) chat_scroll++;
  else if (k.code == K_DOWN && chat_scroll > 0) chat_scroll--;
  else if (k.code == K_BACK) go(chat_back);
  else if (k.code == K_ENTER && !input[0] && !loc_wait) {
    picking = true;   // always has at least "My location"
    sel = top = 0;
  } else if (k.code == K_ENTER && input[0]) {
    if (!radioReady()) return;   // the text stays
    if (is_channel) {
      int idx = client.channelByConv(cur_conv);
      if (idx < 0 || !client.sendChannel(idx, input)) toast("Send failed");
    } else {
      ContactInfo* c = client.contactByConv(cur_conv);
      if (c) client.sendDM(*c, input);
      else toast("Contact no longer exists");
    }
    input[0] = 0;
    chat_scroll = 0;
    reply_back = 0;
    loc_wait = false;   // sent without it
  }
}

// ================================================================ contacts / repeaters

// A list item is a stored contact, an advert heard but not added ("+"), or a discovery reply.
#define IT_HEARD  0x8000
#define IT_DISC   0x4000
struct ContactItem { uint16_t idx; uint32_t key; };   // sorted by key, highest first
static ContactItem citems[MAX_CONTACTS + MAX_DISCOVERED + MAX_HEARD];
static int ncitems;

static bool matchesFilter(const char* name) {
  int fl = strlen(filter);
  if (fl == 0) return true;
  for (const char* p = name; *p; p++) if (strncasecmp(p, filter, fl) == 0) return true;
  return false;
}

static void sortItems() {
  qsort(citems, ncitems, sizeof(ContactItem), [](const void* a, const void* b) {
    uint32_t ka = ((const ContactItem*)a)->key, kb = ((const ContactItem*)b)->key;
    return ka == kb ? 0 : (ka < kb ? 1 : -1);
  });
}

static void addHeardItems(bool repeaters) {
  for (int i = 0; i < client.num_heard; i++) {
    const ContactInfo& h = client.heard[i];
    if ((h.type == ADV_TYPE_REPEATER) != repeaters || !matchesFilter(h.name)) continue;
    citems[ncitems++] = { (uint16_t)(IT_HEARD | i), h.lastmod >> 1 };
  }
}

static uint32_t lastMsgTs(const uint8_t conv[]) {   // newest message in a conversation, 0 if none
  for (int i = msgCount() - 1; i >= 0; i--) if (memcmp(msgAt(i)->conv, conv, CONV_ID_LEN) == 0) return msgAt(i)->ts;
  return 0;
}

// contacts: favourites first, then by latest activity (message to/from them, or their advert)
static void buildContacts() {
  ncitems = 0;
  ContactInfo c;
  for (int i = 0; i < the_mesh.getTotalContactSlots(); i++) {
    if (!the_mesh.getContactByIdx(i, c) || c.type == ADV_TYPE_NONE || c.type == ADV_TYPE_REPEATER) continue;
    if (!matchesFilter(c.name)) continue;
    uint8_t conv[CONV_ID_LEN];
    convOfContact(conv, c);
    uint32_t active = max(c.lastmod, lastMsgTs(conv));
    citems[ncitems++] = { (uint16_t)i, (c.isFav() ? 0x80000000 : 0) | (active >> 1) };
  }
  addHeardItems(false);
  sortItems();
}

// repeaters: while discovering, the replies first (strongest first); otherwise by when we last heard each one
// (its advert, a packet it relayed to us, or its discovery reply)
static void buildRepeaters() {
  ncitems = 0;
  bool live = client.discovering();
  for (int i = 0; i < client.num_discovered; i++) {
    const Discovered& d = client.discovered[i];
    if (live) citems[ncitems++] = { (uint16_t)(IT_DISC | i), 0x80000000 | (uint32_t)(d.snr_in4 + 128) };
    else if (!the_mesh.lookupContactByPubKey(d.pub_key, PUB_KEY_SIZE)) citems[ncitems++] = { (uint16_t)(IT_DISC | i), d.at >> 1 };
  }
  ContactInfo c;
  for (int i = 0; i < the_mesh.getTotalContactSlots(); i++) {
    if (!the_mesh.getContactByIdx(i, c) || c.type != ADV_TYPE_REPEATER) continue;
    bool replied = false;
    for (int d = 0; live && d < client.num_discovered; d++) {
      replied |= memcmp(client.discovered[d].pub_key, c.id.pub_key, PUB_KEY_SIZE) == 0;
    }
    if (replied) continue;
    int8_t snr4;
    uint32_t heard = c.lastmod, relayed;
    if (client.repeaterSnr(c.id.pub_key, snr4, relayed)) heard = max(heard, relayed);
    citems[ncitems++] = { (uint16_t)i, heard >> 1 };
  }
  addHeardItems(true);
  sortItems();
}

static void fmtHops(char* dest, const ContactInfo& c) {
  if (c.out_path_len == OUT_PATH_UNKNOWN) strcpy(dest, "?");
  else if ((c.out_path_len & 63) == 0) strcpy(dest, "D");
  else sprintf(dest, "%d", c.out_path_len & 63);
}

static void drawContactRow(int r, const ContactItem& it) {
  char left[36], right[16], hops[4], age[8];
  uint16_t color = C_FG;
  if (it.idx & IT_DISC) {
    const Discovered& d = client.discovered[it.idx & 0xFF];
    ContactInfo* c = the_mesh.lookupContactByPubKey(d.pub_key, PUB_KEY_SIZE);
    if (c) {
      snprintf(left, sizeof(left), "%s", c->name);
    } else {
      left[0] = '+';
      mesh::Utils::toHex(&left[1], d.pub_key, 4);
      color = C_DIM;
    }
    snprintf(right, sizeof(right), "%+d/%+d", d.snr_in4 / 4, d.snr_out4 / 4);   // SNR dB heard by us / by them
  } else {
    ContactInfo c;
    if (it.idx & IT_HEARD) {
      c = client.heard[it.idx & 0xFF];
      color = C_DIM;
    } else {
      the_mesh.getContactByIdx(it.idx, c);
    }
    const char* tag = it.idx & IT_HEARD ? "+" : c.isFav() ? "*" : "";
    const char* type = c.type == ADV_TYPE_ROOM ? "[R]" : c.type == ADV_TYPE_SENSOR ? "[S]" : "";
    snprintf(left, sizeof(left), "%s%s%s", tag, type, c.name);
    int8_t snr4;
    uint32_t at;
    if (c.type == ADV_TYPE_REPEATER && client.repeaterSnr(c.id.pub_key, snr4, at)) {   // signal of its last relay to us
      fmtAge(age, at);
      snprintf(right, sizeof(right), "%+ddB %4s", snr4 / 4, age);
    } else {
      fmtHops(hops, c);
      fmtAge(age, c.lastmod);
      snprintf(right, sizeof(right), "%s %4s", hops, age);
    }
  }
  drawRow(r, top + r == sel, left, right, color);
}

static void drawContacts(bool repeaters) {
  if (hg.y0 == 0) { if (repeaters) buildRepeaters(); else buildContacts(); }   // once a frame
  listMove(sel, top, ncitems, Key{K_NONE});
  char title[24];
  if (repeaters || !filter[0]) strcpy(title, repeaters ? "Repeaters" : "Contacts");
  else snprintf(title, sizeof(title), "Contacts: %.12s", filter);
  drawStatus(title);
  for (int r = 0; r < BODY_ROWS && top + r < ncitems; r++) drawContactRow(r, citems[top + r]);

  if (ncitems == 0 && filter[0] && !repeaters) {
    drawRow(1, false, "No match.  ` clears filter", NULL, C_DIM);
  } else if (ncitems == 0 && repeaters) {
    drawRow(1, false, "No repeaters heard yet.", NULL, C_DIM);
    drawRow(2, false, "D: ask nearby repeaters", NULL, C_DIM);
    drawRow(3, false, "to reply (60 s).", NULL, C_DIM);
  } else if (ncitems == 0) {
    drawRow(1, false, "No contacts yet.", NULL, C_DIM);
    drawRow(2, false, "They appear when their", NULL, C_DIM);
    drawRow(3, false, "adverts are received.", NULL, C_DIM);
  }
  char hint[COLS + 1];
  int replies = client.num_discovered;
  if (repeaters && client.discovering())
    snprintf(hint, sizeof(hint), "Listening %2ds: %d repl%s", client.discoverSecsLeft(), replies, replies == 1 ? "y" : "ies");
  else if (repeaters && client.discoveryRan())
    snprintf(hint, sizeof(hint), "D again  last: %d repl%s", replies, replies == 1 ? "y" : "ies");
  else if (repeaters) strcpy(hint, "Enter info D disc M map +=new");
  else strcpy(hint, filter[0] ? "Enter info  ` clear filter" : "Enter info  type to filter");
  drawHints(hint);
}

static void keyContacts(const Key& k, bool repeaters) {
  if (repeaters) buildRepeaters(); else buildContacts();
  listMove(sel, top, ncitems, k);

  if (!repeaters) {   // type-to-filter
    int fl = strlen(filter);
    if (k.code == K_CHAR && isalpha(k.ch) && fl < (int)sizeof(filter) - 1) {
      filter[fl] = k.ch;
      filter[fl + 1] = 0;
      sel = top = 0;
    } else if (k.code == K_DEL && fl) {
      filter[fl - 1] = 0;
    } else if (k.code == K_BACK) {
      filter[0] = 0;
    }
  } else if (k.code == K_CHAR && (k.ch == 'd' || k.ch == 'D')) {
    if (!radioReady()) return;
    client.startDiscovery();
    toast("Asking nearby repeaters");
  } else if (k.code == K_CHAR && (k.ch == 'm' || k.ch == 'M')) {
    go(S_RADAR);
    return;
  }
  if (k.code != K_ENTER || !ncitems) return;

  // Enter: open details; "+" items are added to contacts first
  uint16_t idx = citems[sel].idx;
  uint8_t key[PUB_KEY_SIZE];
  bool added = true;
  if (idx & IT_HEARD) {
    memcpy(key, client.heard[idx & 0xFF].id.pub_key, PUB_KEY_SIZE);
    added = client.addHeard(idx & 0xFF);
  } else if (idx & IT_DISC) {
    memcpy(key, client.discovered[idx & 0xFF].pub_key, PUB_KEY_SIZE);
    if (!the_mesh.lookupContactByPubKey(key, PUB_KEY_SIZE)) added = client.addDiscovered(idx & 0xFF);
  } else {
    ContactInfo c;
    the_mesh.getContactByIdx(idx, c);
    memcpy(key, c.id.pub_key, PUB_KEY_SIZE);
  }
  if (!added) { toast("Contacts full"); return; }
  ContactInfo* c = the_mesh.lookupContactByPubKey(key, PUB_KEY_SIZE);
  if (!c) return;
  convOfContact(cur_conv, *c);
  contact_back = screen;
  go(S_CONTACT);
}

// distance (km) and bearing (degrees from north) from (lat1, lon1) to (lat2, lon2)
static double distBrg(double lat1, double lon1, double lat2, double lon2, double& brg) {
  double p1 = radians(lat1), p2 = radians(lat2), dl = radians(lon2 - lon1);
  double a = sq(sin((p2 - p1) / 2)) + cos(p1) * cos(p2) * sq(sin(dl / 2));
  brg = degrees(atan2(sin(dl) * cos(p2), cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl)));
  if (brg < 0) brg += 360;
  return 6371.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

static void fmtDist(char* dest, int sz, double km, double brg) {   // "850m NE", "12.3km SW", "140km N"
  static const char* DIRS[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
  const char* dir = DIRS[(int)((brg + 22.5) / 45) % 8];
  if (km < 1) snprintf(dest, sz, "%dm %s", (int)(km * 1000), dir);
  else snprintf(dest, sz, km < 100 ? "%.1fkm %s" : "%.0fkm %s", km, dir);
}

static void drawContact() {
  ContactInfo* c = client.contactByConv(cur_conv);
  if (!c) return;   // screenPrepare() leaves the page
  static const char* TYPES[] = { "?", "Chat", "Repeater", "Room", "Sensor" };
  char s[COLS + 1], hex[17];
  drawStatus(c->name);
  drawRow(0, false, "Name", c->name);
  snprintf(s, sizeof(s), "%s%s", TYPES[c->type <= ADV_TYPE_SENSOR ? c->type : 0], c->isFav() ? " *fav" : "");
  drawRow(1, false, "Type", s);
  mesh::Utils::toHex(hex, c->id.pub_key, 8);
  drawRow(2, false, "ID", hex);
  if (c->out_path_len == OUT_PATH_UNKNOWN) strcpy(s, "flood (unknown)");
  else if ((c->out_path_len & 63) == 0) strcpy(s, "direct");
  else snprintf(s, sizeof(s), "%d hops", c->out_path_len & 63);
  drawRow(3, false, "Path", s);
  fmtAge(s, c->lastmod);
  int8_t snr4;
  uint32_t at;
  if (c->type == ADV_TYPE_REPEATER && client.repeaterSnr(c->id.pub_key, snr4, at)) {
    char age[8];
    fmtAge(age, at);
    snprintf(s, sizeof(s), "SNR %.1fdB %s", snr4 / 4.0f, age);
    drawRow(4, false, "Signal", s);
  } else {
    drawRow(4, false, "Heard", s);
  }
  if (armed) {
    drawRow(5, true, "X again to delete", NULL, C_ALERT);
  } else if (c->gps_lat || c->gps_lon) {
    double lat = c->gps_lat / 1e6, lon = c->gps_lon / 1e6, my_lat, my_lon;
    if (myPosition(my_lat, my_lon)) {   // distance and compass direction from us
      double brg, km = distBrg(my_lat, my_lon, lat, lon, brg);
      char d[16];
      fmtDist(d, sizeof(d), km, brg);
      snprintf(s, sizeof(s), "%s %.3f,%.3f", d, lat, lon);
    } else {
      snprintf(s, sizeof(s), "%.4f,%.4f", lat, lon);
    }
    drawRow(5, false, "GPS", s);
  }
  if (c->type == ADV_TYPE_ROOM) drawHints("Enter  P pass F fav R S  X del");
  else drawHints(c->type == ADV_TYPE_CHAT ? "Enter  F fav R reset S  X del" : "F fav  R reset  S share  X del");
}

static void keyContact(const Key& k) {
  ContactInfo* c = client.contactByConv(cur_conv);
  if (k.code == K_BACK || !c) { go(contact_back); return; }
  char ch = k.code == K_CHAR ? toupper(k.ch) : 0;
  if (ch != 'X') armed = false;

  if (k.code == K_ENTER && c->type == ADV_TYPE_CHAT) {
    openChat(cur_conv, S_CONTACT);
  } else if (c->type == ADV_TYPE_ROOM && (k.code == K_ENTER || ch == 'P')) {   // first time, or P: ask the password
    if (ch == 'P' || !roomPass(c->id.pub_key)) { if (radioReady()) startEdit(F_ROOM, "", S_CONTACT); return; }
    openChat(cur_conv, S_CONTACT);
    client.refreshRoom(*c);
  } else if (ch == 'F') {
    c->flags ^= 1;
    if (client.node().telemetry_mode_base == TELEM_MODE_ALLOW_FLAGS) client.telemetryFavsSync();
    client.saveContacts();
    toast(c->isFav() ? "Favourite" : "Not a favourite");
  } else if (ch == 'R') {
    the_mesh.resetPathTo(*c);
    client.saveContacts();
    toast("Path reset: next msg floods");
  } else if (ch == 'S') {
    if (radioReady()) toast(the_mesh.shareContactZeroHop(*c) ? "Shared (zero-hop advert)" : "No advert stored yet");
  } else if (ch == 'X') {
    if (!armed) { armed = true; return; }
    client.deleteContact(*c);
    toast("Contact deleted");
    go(contact_back);
  }
}

// ================================================================ radar: contacts with a location around us

// North up (no compass on this board), us in the middle. Repeaters are filled squares, others rings; bright if
// heard in the last day. Off-scale nodes sit on the edge in their direction.
#define RADAR_TOP   (BODY_Y + ROW_H)          // row 0 is the selected node's name and distance
#define RADAR_BOT   (HINT_Y - 2)
#define RADAR_CY    ((RADAR_TOP + RADAR_BOT) / 2)
#define RADAR_R     ((RADAR_BOT - RADAR_TOP) / 2 - 2)   // pixels for the zoom distance
#define RADAR_CX    (SCR_W / 2)
static const float RADAR_ZOOMS[] = { 0.5f, 1, 2, 5, 10, 20, 50, 100, 200 };   // km at the ring
#define NUM_ZOOMS   (int)(sizeof(RADAR_ZOOMS) / sizeof(RADAR_ZOOMS[0]))
struct RadarItem { uint16_t idx; float dx, dy, km, brg; };   // dx/dy: km east/north of us
static RadarItem ritems[MAX_CONTACTS];
static int nritems, radar_zoom = -1;          // -1: pick one when the screen opens
static uint8_t radar_key[4];                  // the selected node (kept across contact details)

static bool buildRadar() {   // false: we have no position
  nritems = 0;
  double my_lat, my_lon;
  if (!myPosition(my_lat, my_lon)) return false;
  ContactInfo c;
  for (int i = 0; i < the_mesh.getTotalContactSlots() && nritems < MAX_CONTACTS; i++) {
    if (!the_mesh.getContactByIdx(i, c) || c.type == ADV_TYPE_NONE || (!c.gps_lat && !c.gps_lon)) continue;
    double lat = c.gps_lat / 1e6, lon = c.gps_lon / 1e6, brg;
    RadarItem& r = ritems[nritems++];
    r.idx = i;
    r.km = distBrg(my_lat, my_lon, lat, lon, brg);
    r.brg = brg;
    r.dx = r.km * sin(radians(brg));
    r.dy = r.km * cos(radians(brg));
  }
  for (int a = 1; a < nritems; a++)   // nearest first: ; . step outwards
    for (int b = a; b > 0 && ritems[b].km < ritems[b - 1].km; b--) { RadarItem t = ritems[b]; ritems[b] = ritems[b - 1]; ritems[b - 1] = t; }
  // keep the selection on the same node
  sel = 0;
  for (int i = 0; i < nritems; i++) {
    the_mesh.getContactByIdx(ritems[i].idx, c);
    if (memcmp(c.id.pub_key, radar_key, 4) == 0) { sel = i; break; }
  }
  if (radar_zoom < 0) {   // fit the nearest three
    float want = nritems ? ritems[min(nritems, 3) - 1].km : 5;
    radar_zoom = NUM_ZOOMS - 1;
    for (int z = 0; z < NUM_ZOOMS; z++) if (RADAR_ZOOMS[z] >= want) { radar_zoom = z; break; }
  }
  return true;
}

static void radarSelect(int i) {
  ContactInfo c;
  if (i < 0 || i >= nritems || !the_mesh.getContactByIdx(ritems[i].idx, c)) return;
  memcpy(radar_key, c.id.pub_key, 4);
  sel = i;
}

static void drawRadar() {
  drawStatus("Nearby nodes");
  static bool placed;
  if (hg.y0 == 0) placed = buildRadar();   // once a frame
  if (!placed) {
    drawRow(1, false, "Where am I? No position:", NULL, C_DIM);
    drawRow(2, false, "Set My location, or turn on", NULL, C_DIM);
    drawRow(3, false, "it from the phone app.", NULL, C_DIM);
    drawHints("` back");
    return;
  }
  float range = RADAR_ZOOMS[radar_zoom];
  float px_km = RADAR_R / range;
  canvas.drawCircle(RADAR_CX, RADAR_CY, RADAR_R, C_DIM);
  canvas.drawCircle(RADAR_CX, RADAR_CY, RADAR_R / 2, C_DIM);
  canvas.drawFastHLine(RADAR_CX - 3, RADAR_CY, 7, C_FG);   // us
  canvas.drawFastVLine(RADAR_CX, RADAR_CY - 3, 7, C_FG);
  canvas.setTextColor(C_DIM);
  canvas.drawString("N", 2, RADAR_TOP);   // north is up: "N" and an arrow in the corner
  canvas.drawFastVLine(13, RADAR_TOP + 2, 11, C_DIM);
  canvas.drawLine(13, RADAR_TOP + 2, 10, RADAR_TOP + 5, C_DIM);
  canvas.drawLine(13, RADAR_TOP + 2, 16, RADAR_TOP + 5, C_DIM);
  char s[COLS + 1];
  snprintf(s, sizeof(s), range < 1 ? "%.0fm" : "%.0fkm", range < 1 ? range * 1000 : range);
  canvas.drawString(s, SCR_W - 8 * strlen(s) - 2, RADAR_BOT - ROW_H + 2);
  uint32_t now = client.now();
  int sx = 0, sy = 0;
  for (int i = nritems - 1; i >= 0; i--) {   // farthest first, so near ones stay on top
    const RadarItem& r = ritems[i];
    ContactInfo c;
    the_mesh.getContactByIdx(r.idx, c);
    int x = RADAR_CX + (int)lroundf(r.dx * px_km), y = RADAR_CY - (int)lroundf(r.dy * px_km);
    bool off = x < 2 || x > SCR_W - 3 || y < RADAR_TOP + 2 || y > RADAR_BOT - 2;
    x = constrain(x, 2, SCR_W - 3);
    y = constrain(y, RADAR_TOP + 2, RADAR_BOT - 2);
    uint16_t col = !off && now - c.lastmod < 86400 ? C_FG : C_DIM;
    if (off) canvas.drawPixel(x, y, col);
    else if (c.type == ADV_TYPE_REPEATER) canvas.fillRect(x - 1, y - 1, 3, 3, col);
    else canvas.drawCircle(x, y, 2, col);
    if (i == sel) { sx = x; sy = y; }
  }
  if (nritems) {
    canvas.drawRect(sx - 4, sy - 4, 9, 9, C_FG);   // selection
    ContactInfo c;
    the_mesh.getContactByIdx(ritems[sel].idx, c);
    char d[16];
    fmtDist(d, sizeof(d), ritems[sel].km, ritems[sel].brg);
    char name[24];
    snprintf(name, 18, "%s", c.name);
    drawRow(0, false, name, d);
  } else {
    drawRow(0, false, "No contact has a location.", NULL, C_DIM);
  }
  drawHints("Enter info ;. pick ,/ zoom");
}

static void keyRadar(const Key& k) {
  if (k.code == K_BACK) { radar_zoom = -1; go(S_REPEATERS); return; }
  if (!buildRadar()) return;
  if (k.code == K_LEFT && radar_zoom < NUM_ZOOMS - 1) radar_zoom++;   // , zooms out
  else if (k.code == K_RIGHT && radar_zoom > 0) radar_zoom--;
  else if (k.code == K_UP && nritems) radarSelect((sel + nritems - 1) % nritems);   // ; nearer
  else if (k.code == K_DOWN && nritems) radarSelect((sel + 1) % nritems);           // . farther
  else if (k.code == K_ENTER && nritems) {
    ContactInfo c;
    the_mesh.getContactByIdx(ritems[sel].idx, c);
    radarSelect(sel);
    convOfContact(cur_conv, c);
    contact_back = S_RADAR;
    go(S_CONTACT);
  }
}

// ================================================================ radio

static void fmtCount(char* dest, uint32_t n) {   // at most 4 chars: 9999, 12k, 999k, 12M
  if (n < 10000) sprintf(dest, "%u", (unsigned)n);
  else if (n < 1000000) sprintf(dest, "%uk", (unsigned)(n / 1000));
  else sprintf(dest, "%uM", (unsigned)(n / 1000000));
}

static void drawRadio() {
  char s[COLS + 1];
  drawStatus("Radio");
  if (!radio_ok) {
    if (prefs.radio_off) hall::drawEmpty(hg, hall::MESH, "Radio is off", "Turn it on in Settings, once the antenna is fitted");
    else hall::drawEmpty(hg, hall::MESH, "No radio", "Fit the LoRa cap with its antenna on, then restart");
    drawHints("");
    return;
  }
  // ham-rig style frequency readout
  NodePrefs& np = client.node();
  snprintf(s, sizeof(s), "%.3f", np.freq);
  int fw = hg.text(hall::FIGURE, hall::M, BODY_Y - 4, s, hall::INK);
  hg.text(hall::TITLE, hall::M + fw + 6, BODY_Y + 12, "MHz", hall::DIM);

  snprintf(s, sizeof(s), "SF%d BW%g CR%d %ddBm", np.sf, np.bw, np.cr, np.tx_power_dbm);
  drawRow(3, false, s);
  snprintf(s, sizeof(s), "RSSI%4.0f SNR%5.1f NF%4d",
           radio_driver.getLastRSSI(), radio_driver.getLastSNR(), radio_driver.getNoiseFloor());
  drawRow(4, false, s);
  float air = the_mesh.getTotalAirTime() * 100.0f / max(1UL, millis());   // our TX share of time since boot
  char rx[8], tx[8];
  fmtCount(rx, radio_driver.getPacketsRecv());
  fmtCount(tx, radio_driver.getPacketsSent());
  snprintf(s, sizeof(s), "RX%-4s TX%-4s AIR%.1f%% %.2fV", rx, tx, air, board.getBattMilliVolts() / 1000.0f);
  drawRow(5, false, s);
  drawHints("Enter advert  Z zero-hop adv");
}

static void keyRadio(const Key& k) {
  if (!radio_ok) { if (k.code == K_ENTER) radioReady(); return; }
  if (k.code == K_ENTER) toast(client.sendAdvert(true) ? "Advert sent (flood)" : "Advert failed");
  else if (k.code == K_CHAR && (k.ch == 'z' || k.ch == 'Z'))
    toast(client.sendAdvert(false) ? "Advert sent (zero-hop)" : "Advert failed");
}

// ================================================================ 6 TST: packets, stats, RSSI (hidden unless on in SET)

enum { TP_PACKETS, TP_STATS, TP_RSSI, TP_RUN, TP_COUNT };
static const char* TP_TITLES[TP_COUNT] = { "Tests: packets", "Tests: counters", "Tests: signal", "Tests: run" };
static uint32_t log_drawn;   // LOG page: redraw once a second
static int test_page;
static uint32_t pkt_seen;              // pktTotal() at the last draw: new packets push the cursor down with its packet
static uint32_t pkt_open;              // seq of the packet shown in S_PACKET
static int8_t rssi_hist[SCR_W];        // live RSSI, one column per sample, oldest at rssi_head
static uint8_t rssi_pkt[SCR_W / 8];    // bit set: a packet arrived in that sample (its RSSI is shown)
static int rssi_head, rssi_count;
static uint32_t rssi_at, rssi_rx;
#define RSSI_TOP   (BODY_Y + ROW_H + 2)
#define RSSI_BOT   (HINT_Y - 4)
#define RSSI_MIN   -130                // dBm at the bottom of the graph, 1 px per dB above it

static void fmtHms(char* dest, uint32_t ts) {   // local HH:MM:SS
  uint32_t t = (ts + prefs.tz_hours * 3600 + 86400) % 86400;
  sprintf(dest, "%02u:%02u:%02u", (unsigned)(t / 3600), (unsigned)(t / 60 % 60), (unsigned)(t % 60));
}

static int lastHop(const PktLog& e) {   // first byte of the last path hash (the repeater we heard), or -1
  int i = (e.hops - 1) * e.hash_size;
  return e.flood && e.hops > 0 && i < PKT_LOG_PATH ? e.path[i] : -1;
}

static void drawPackets() {
  uint32_t total = client.pktTotal();
  if (sel > 0) { sel += total - pkt_seen; top += total - pkt_seen; }   // on the newest row it stays live
  pkt_seen = total;
  int n = min(total, (uint32_t)PKT_LOG_SIZE);
  listMove(sel, top, n, Key{K_NONE});
  if (n == 0) drawRow(1, false, "No packets yet.", NULL, C_DIM);
  for (int r = 0; r < BODY_ROWS && top + r < n; r++) {
    const PktLog& e = *client.pktBySeq(total - 1 - (top + r));
    char left[COLS + 1], right[12], t[10];
    fmtHms(t, e.at);
    snprintf(left, sizeof(left), "%s %-8s %c%d", t, PKT_TYPES[e.type & 0x0F], e.flood ? 'F' : 'D', e.hops);
    int hop = lastHop(e);
    if (e.tx) strcpy(right, "TX");
    else if (hop >= 0) snprintf(right, sizeof(right), "%.1f %02x", e.snr4 / 4.0f, hop);
    else snprintf(right, sizeof(right), "%.1f", e.snr4 / 4.0f);
    drawRow(r, top + r == sel, left, right, e.tx ? C_DIM : C_FG);
  }
  drawHints("Enter details     , / page");
}

static void drawPacket() {
  drawStatus("Packet");
  const PktLog* e = client.pktBySeq(pkt_open);
  if (!e) {
    drawRow(1, false, "No longer in the log.", NULL, C_DIM);
    drawHints("` back");
    return;
  }
  char s[COLS + 1], t[10];
  fmtHms(t, e->at);
  snprintf(s, sizeof(s), "%s %s %s", PKT_TYPES[e->type & 0x0F], e->flood ? "flood" : "direct", e->tx ? "sent" : "");
  drawRow(0, false, s, t);
  if (e->tx) snprintf(s, sizeof(s), "%d bytes", e->len);
  else snprintf(s, sizeof(s), "SNR %.1f RSSI %d %dB", e->snr4 / 4.0f, e->rssi, e->len);
  drawRow(1, false, s);

  int n = snprintf(s, sizeof(s), "Path(%d)", e->hops);   // hashes as stored, ".." if longer than kept
  for (int h = 0; h < e->hops && n < COLS - 3; h++) {
    if ((h + 1) * e->hash_size > PKT_LOG_PATH) { n += snprintf(s + n, sizeof(s) - n, " .."); break; }
    n += snprintf(s + n, sizeof(s) - n, " ");
    for (int b = 0; b < e->hash_size; b++) n += snprintf(s + n, sizeof(s) - n, "%02x", e->path[h * e->hash_size + b]);
  }
  drawRow(2, false, s);

  // who: the advert's sender, the channel, or the dest/src hashes at the start of the payload
  ContactInfo* c = NULL;
  uint8_t type = e->type & 0x0F;
  if (type == PAYLOAD_TYPE_ADVERT) {
    c = the_mesh.lookupContactByPubKey(e->key, 4);
    if (c) snprintf(s, sizeof(s), "From %s", c->name);
    else snprintf(s, sizeof(s), "From %02x%02x%02x%02x", e->key[0], e->key[1], e->key[2], e->key[3]);
  } else if (type == PAYLOAD_TYPE_GRP_TXT || type == PAYLOAD_TYPE_GRP_DATA) {
    snprintf(s, sizeof(s), "Channel %02x", e->key[0]);
    ChannelDetails ch;
    for (int i = 0; i < MAX_GROUP_CHANNELS; i++)
      if (the_mesh.getChannel(i, ch) && ch.name[0] && ch.channel.hash[0] == e->key[0]) {
        snprintf(s, sizeof(s), "Channel %s", ch.name);
        break;
      }
  } else if (type == PAYLOAD_TYPE_REQ || type == PAYLOAD_TYPE_RESPONSE || type == PAYLOAD_TYPE_TXT_MSG ||
             type == PAYLOAD_TYPE_PATH) {
    bool me = e->key[0] == client.selfPubKey()[0];
    if (me) snprintf(s, sizeof(s), "To me, from %02x", e->key[1]);
    else snprintf(s, sizeof(s), "To %02x, from %02x", e->key[0], e->key[1]);
  } else {
    snprintf(s, sizeof(s), "Data %02x %02x %02x %02x", e->key[0], e->key[1], e->key[2], e->key[3]);
  }
  drawRow(3, false, s);

  int hop = lastHop(*e);
  if (hop >= 0) {
    c = the_mesh.lookupContactByPubKey(&e->path[(e->hops - 1) * e->hash_size], min((int)e->hash_size, 4));
    if (c) snprintf(s, sizeof(s), "Via %s", c->name); else snprintf(s, sizeof(s), "Via %02x", hop);
    drawRow(4, false, s);
  }
  snprintf(s, sizeof(s), "Hash %02x%02x%02x%02x", e->hash[0], e->hash[1], e->hash[2], e->hash[3]);
  drawRow(5, false, s, NULL, C_DIM);
  drawHints("` back");
}

static void drawStats() {
  RadioStats st = client.stats();
  char s[COLS + 1];
  uint32_t all = st.rx + st.rx_err;
  snprintf(s, sizeof(s), "RX %u  CRC err %u (%.1f%%)", (unsigned)st.rx, (unsigned)st.rx_err,
           all ? st.rx_err * 100.0f / all : 0.0f);
  drawRow(0, false, s);
  snprintf(s, sizeof(s), "Flood  in %-6u out %u", (unsigned)st.rx_flood, (unsigned)st.tx_flood);
  drawRow(1, false, s);
  snprintf(s, sizeof(s), "Direct in %-6u out %u", (unsigned)st.rx_direct, (unsigned)st.tx_direct);
  drawRow(2, false, s);
  uint32_t window, air_1h = client.txAirLastHour(window);
  float ms = max(1UL, (unsigned long)st.at);
  snprintf(s, sizeof(s), "Air TX %.1f%% 1h %.1f%% RX %.0f%%", st.tx_air * 100.0f / ms,
           air_1h * 100.0f / max(1UL, (unsigned long)window), st.rx_air * 100.0f / ms);
  drawRow(3, false, s);
  snprintf(s, sizeof(s), "Rptrs %d  NF %d  heap %uK", client.repeatersHeard(), radio_driver.getNoiseFloor(),
           (unsigned)(ESP.getFreeHeap() / 1024));
  drawRow(4, false, s);
  uint32_t up = st.at / 60000;
  snprintf(s, sizeof(s), "Loop max %ums  for %uh%02um", (unsigned)loop_max_ms, (unsigned)(up / 60),
           (unsigned)(up % 60));
  drawRow(5, false, s);
  drawHints("R reset         , / page");
}

static int rssiY(int dbm) { return constrain(RSSI_BOT - (dbm - RSSI_MIN), RSSI_TOP, RSSI_BOT); }

static void drawRssi() {
  char s[COLS + 1];
  int nf = radio_driver.getNoiseFloor();
  int now = rssi_count ? rssi_hist[(rssi_head + SCR_W - 1) % SCR_W] : 0;
  snprintf(s, sizeof(s), "RSSI %4d  NF %4d dBm", now, nf);
  drawRow(0, false, s);
  for (int x = SCR_W - rssi_count; x < SCR_W; x++) {   // newest on the right
    int i = (rssi_head + x) % SCR_W;
    bool pkt = rssi_pkt[i / 8] & (1 << (i % 8));
    int y = rssiY(rssi_hist[i]);
    canvas.drawFastVLine(x, y, RSSI_BOT - y + 1, pkt ? C_FG : C_DIM);
  }
  if (nf) for (int x = 0; x < SCR_W; x += 4) canvas.drawPixel(x, rssiY(nf), C_FG);
  drawHints("bright = packet  , / page");
}

static bool trace_view;   // trace screen: false = picking a repeater, true = the trace and its result

// ---- RUN page: tests that transmit (few rounds, spaced out; see ChatClient::startTest)

static const char* const RUN_LABELS[TEST_COUNT] = { "Hear me", "Echo #test", "Trace", "SDR burst" };
static const char* const RUN_HELP[TEST_COUNT][2] = {
  { "Discovery x3, 30s apart:", "do repeaters hear me here?" },
  { "Msg on #test x3, 30s apart,", "count repeats ([heard N])" },
  { "Ping a repeater and back,", "SNR at every hop" },
  { "Zero-hop advert x10, 5s", "apart, for sdr_burst.py" },
};

static int findTestChannel() {   // "#test" if joined, else -1 (never Public)
  ChannelDetails ch;
  for (int i = 0; i < MAX_GROUP_CHANNELS; i++)
    if (the_mesh.getChannel(i, ch) && strcmp(ch.name, "#test") == 0) return i;
  return -1;
}

static void fmtResult(char* v, int sz, int kind) {
  const TestResult& r = client.tests[kind];
  if (r.state == TS_RUNNING && kind == TEST_TRACE) snprintf(v, sz, "waiting");
  else if (r.state == TS_RUNNING) snprintf(v, sz, "%d/%d %2ds", r.round, r.rounds, client.testSecsToNext());
  else if (r.state == TS_STOPPED) snprintf(v, sz, kind == TEST_TRACE ? "no reply" : "stopped");
  else if (r.state != TS_DONE) v[0] = 0;
  else if (kind == TEST_HEAR && r.ok) snprintf(v, sz, "%d/%d %drpt %+d", r.ok, r.rounds, r.count, r.best_out4 / 4);
  else if (kind == TEST_HEAR) snprintf(v, sz, "0/%d none", r.rounds);
  else if (kind == TEST_ECHO) snprintf(v, sz, "%d/%d avg %.1f", r.ok, r.rounds, r.ok ? (float)r.count / r.ok : 0.0f);
  else if (kind == TEST_TRACE) snprintf(v, sz, "back ok");
  else snprintf(v, sz, "%d sent", r.round);
}

static void drawRun() {
  listMove(sel, top, TEST_COUNT, Key{K_NONE});
  for (int i = 0; i < TEST_COUNT; i++) {
    char v[16];
    fmtResult(v, sizeof(v), i);
    drawRow(i, i == sel, RUN_LABELS[i], v);
  }
  drawRow(4, false, RUN_HELP[sel][0], NULL, C_DIM);
  drawRow(5, false, RUN_HELP[sel][1], NULL, C_DIM);
  drawHints(client.testRunning() >= 0 ? "` stop          , / page" : "Enter run         , / page");
}

static void keyRun(const Key& k) {
  listMove(sel, top, TEST_COUNT, k);
  if (k.code == K_BACK && client.testRunning() >= 0) { client.stopTest(); toast("Test stopped"); return; }
  if (k.code != K_ENTER) return;
  if (client.testRunning() >= 0) { toast("A test is running: ` stops"); return; }
  if (sel == TEST_TRACE) { trace_view = false; go(S_TRACE); return; }
  int chan = 0;
  if (sel == TEST_ECHO && (chan = findTestChannel()) < 0) { toast("Join #test in Mesh first (A)"); return; }
  client.startTest(sel, chan);
}

// ---- trace: pick a repeater with a known path, then see each hop's SNR

static uint16_t trace_items[MAX_CONTACTS];
static int trace_count;

static void buildTraceItems() {
  trace_count = 0;
  ContactInfo c;
  for (int i = 0; i < the_mesh.getTotalContactSlots() && trace_count < MAX_CONTACTS; i++)
    if (the_mesh.getContactByIdx(i, c) && c.type == ADV_TYPE_REPEATER && c.out_path_len != OUT_PATH_UNKNOWN &&
        2 * (c.out_path_len & 63) + 1 <= TRACE_MAX_HOPS)
      trace_items[trace_count++] = i;
}

static void hashName(char* dest, int sz, uint8_t hash) {   // a repeater's name from its 1-byte hash, else hex
  ContactInfo c;
  for (int i = 0; i < the_mesh.getTotalContactSlots(); i++)
    if (the_mesh.getContactByIdx(i, c) && c.id.pub_key[0] == hash && c.type == ADV_TYPE_REPEATER) {
      snprintf(dest, sz, "%s", c.name);
      return;
    }
  snprintf(dest, sz, "[%02x]", hash);
}

static void fmtSnr(char* v, int sz, int8_t snr4, bool waiting) {
  if (snr4 != -128) snprintf(v, sz, "%+.1fdB", snr4 / 4.0f);
  else snprintf(v, sz, waiting ? "..." : "-");
}

static void drawTrace() {
  drawStatus("Trace");
  if (!trace_view) {
    buildTraceItems();
    listMove(sel, top, trace_count, Key{K_NONE});
    for (int r = 0; r < BODY_ROWS && top + r < trace_count; r++) {
      ContactInfo c;
      the_mesh.getContactByIdx(trace_items[top + r], c);
      char v[10];
      int hops = c.out_path_len & 63;
      if (hops) snprintf(v, sizeof(v), "%d hop%s", hops, hops == 1 ? "" : "s"); else strcpy(v, "direct");
      drawRow(r, top + r == sel, c.name, v);
    }
    if (trace_count == 0) {
      drawRow(1, false, "No repeater with a path.", NULL, C_DIM);
      drawRow(2, false, "Repeaters: D finds neighbours.", NULL, C_DIM);
    }
    drawHints("Enter trace        ` back");
    return;
  }
  // each row: a node on the path and how it heard the previous one; the last row is us
  bool waiting = client.testRunning() == TEST_TRACE;
  int n = min(client.trace_nhops, BODY_ROWS - 1);
  for (int i = 0; i < n; i++) {
    char name[24], v[12];
    hashName(name, sizeof(name), client.trace_hops[i].hash);
    fmtSnr(v, sizeof(v), client.trace_hops[i].snr4, waiting);
    drawRow(i, false, name, v);
  }
  char v[12];
  fmtSnr(v, sizeof(v), client.trace_final4, waiting);
  drawRow(n, false, "me", v);
  if (client.tests[TEST_TRACE].state == TS_STOPPED) drawRow(n + 1, false, "No reply.", NULL, C_ALERT);
  drawHints(waiting ? "Waiting...       ` stop" : "Enter again        ` back");
}

static void keyTrace(const Key& k) {
  if (k.code == K_BACK) {
    if (client.testRunning() == TEST_TRACE) { client.stopTest(); return; }
    if (trace_view) { trace_view = false; return; }
    go(S_TEST);
    test_page = TP_RUN;
    sel = TEST_TRACE;
    return;
  }
  if (!trace_view) {
    buildTraceItems();
    listMove(sel, top, trace_count, k);
    if (k.code != K_ENTER || trace_count == 0) return;
    ContactInfo c;
    the_mesh.getContactByIdx(trace_items[sel], c);
    if (!client.startTrace(c)) { toast("Trace failed"); return; }
    trace_view = true;
  } else if (k.code == K_ENTER && client.testRunning() < 0) {
    trace_view = false;   // pick again
  }
}

// ---- LOG page: wardrive logger (wardrive.cpp)

static void idName(char* dest, int sz, const uint8_t* hash, int len) {   // a repeater's name from its id, else hex
  ContactInfo* c = the_mesh.lookupContactByPubKey(hash, len);
  if (c) { snprintf(dest, sz, "%s", c->name); return; }
  int n = snprintf(dest, sz, "[");
  for (int i = 0; i < len; i++) n += snprintf(dest + n, sz - n, "%02x", hash[i]);
  snprintf(dest + n, sz - n, "]");
}

static hall::Scout scout;
static char scout_note[48], scout_right[24];

void scoutSample() {   // the signal history: the best repeater of the last minute, every 4 s while logging
  static uint32_t at;
  if (!wd.on || millis() - at < 4000) return;
  at = millis();
  int best = -128;
  for (const WdHeard& h : wd.recent) if (h.len && millis() - h.ms < 60000 && h.snr4 > best) best = h.snr4;
  memmove(scout.trace, scout.trace + 1, sizeof(scout.trace) - 1);
  scout.trace[sizeof(scout.trace) - 1] = best == -128 ? 0 : constrain((best / 4 + 20) * 36 / 32, 1, 36);   // -20..12 dB
}

static void prepareScout() {
  scout.on = wd.on;
  scout.records = wd.records;
  scout.sats = gpsSats();
  scout.fix = wdFixOk();
  scout.repeaters = 0;
  int best = -128;
  if (wd.on) for (const WdHeard& h : wd.recent) if (h.len && millis() - h.ms < 60000) {
    scout.repeaters++;
    if (h.snr4 > best) best = h.snr4;
  }
  scout.best_snr = best == -128 ? -128 : best / 4;
  uint32_t up = (millis() - wd.started_ms) / 1000;
  if (wd.on) snprintf(scout_right, sizeof(scout_right), up < 3600 ? "Logging %02u:%02u" : "Logging %u h %02u", (unsigned)(up < 3600 ? up / 60 : up / 3600), (unsigned)(up < 3600 ? up % 60 : up / 60 % 60));
  else strcpy(scout_right, "Not logging");
  scout_note[0] = 0;
  if (wd.on && !scout.fix) strcpy(scout_note, "Waiting for GPS: go outside");
  else if (!wd.on) snprintf(scout_note, sizeof(scout_note), "%s", wd.err[0] ? wd.err : wd.records ? "Saved to the SD card" : "Logs repeaters and GPS to SD");
  scout.note = scout_note;
}

static void drawScoutScreen() {
  hall::drawHeader(hg, hall::TOOLS, "Coverage", scout_right);
  hall::drawScout(hg, scout);
  hall::drawFooter(hg, wd.on ? "Enter to stop" : "Enter to start", wd.ping ? "D ping is on" : "D listen only");
}

static void keyLog(const Key& k) {
  if (k.code == K_CHAR && (k.ch == 'd' || k.ch == 'D')) {
    wd.ping = !wd.ping;
    toast(wd.ping ? "Ping on: transmits once a minute" : "Listen only");
  } else if (k.code == K_ENTER && !wd.on) {
    if (radioReady()) toast(wdStart() ? "Logging to SD card" : wd.err);
  } else if (k.code == K_ENTER) {
    wdStop();
    toast(wd.err[0] ? wd.err : "Log saved");
  }
}

static void drawTest() {
  drawStatus(TP_TITLES[test_page]);
  if (!radio_ok) {
    drawRow(1, false, prefs.radio_off ? "Radio is off" : "No radio", NULL, C_ALERT);
    drawHints("");
    return;
  }
  if (test_page == TP_PACKETS) drawPackets();
  else if (test_page == TP_STATS) drawStats();
  else if (test_page == TP_RSSI) drawRssi();
  else drawRun();
}

static void keyTest(const Key& k) {
  if (!radio_ok) return;
  if (k.code == K_LEFT || k.code == K_RIGHT) {
    test_page = (test_page + TP_COUNT + (k.code == K_RIGHT ? 1 : -1)) % TP_COUNT;
    sel = top = 0;
    rssi_count = 0;
    return;
  }
  if (test_page == TP_PACKETS) {
    int n = min(client.pktTotal(), (uint32_t)PKT_LOG_SIZE);
    listMove(sel, top, n, k);
    if (k.code == K_ENTER && n > 0) {
      pkt_open = client.pktTotal() - 1 - sel;
      screen = S_PACKET;   // not go(): the list keeps its cursor
    }
  } else if (test_page == TP_RUN) {
    keyRun(k);
  } else if (test_page == TP_STATS && k.code == K_CHAR && (k.ch == 'r' || k.ch == 'R')) {
    client.resetStats();
    loop_max_ms = 0;
    toast("Counters reset");
  }
}

static void keyPacket(const Key& k) {
  if (k.code == K_BACK) screen = S_TEST;
}

static bool homeAnimating();

bool screenTick() {
  if (screen == S_CHAT && loc_wait) {   // "my location": add it once the fix arrives
    if (gps_pos.at != loc_prev) { loc_wait = false; addLocation(); return true; }
    if (!gps_req) { loc_wait = false; toast("No GPS fix: try outdoors"); return true; }
    return false;
  }
  if (homeAnimating()) return true;
  if (screen == S_SCOUT && millis() - log_drawn >= 1000) { log_drawn = millis(); return true; }
  if (fieldFast(screen)) return true;
  // RSSI page: sample 10x a second while it's on screen
  if (screen != S_TEST || test_page != TP_RSSI || !radio_ok) return false;
  uint32_t t = millis();
  if (t - rssi_at < 100) return false;
  rssi_at = t;
  bool pkt = radio_driver.getPacketsRecv() != rssi_rx;
  rssi_rx = radio_driver.getPacketsRecv();
  int prev = rssi_count ? rssi_hist[(rssi_head + SCR_W - 1) % SCR_W] : RSSI_MIN;
  int v = pkt ? (int)radio_driver.getLastRSSI()
              : radio_driver.isInRecvMode() ? (int)radio_driver.getCurrentRSSI() : prev;   // no reading while TX
  rssi_hist[rssi_head] = constrain(v, -128, 0);
  if (pkt) rssi_pkt[rssi_head / 8] |= 1 << (rssi_head % 8);
  else rssi_pkt[rssi_head / 8] &= ~(1 << (rssi_head % 8));
  rssi_head = (rssi_head + 1) % SCR_W;
  if (rssi_count < SCR_W) rssi_count++;
  return true;
}

// settings rows (the quick-reply list returns to its row)
enum { SET_NAME, SET_RADIO, SET_REGION, SET_BT, SET_PIN, SET_LOCK, SET_BRIGHT, SET_SCREEN, SET_NIGHT, SET_BATT, SET_BEEP, SET_TZ, SET_CLOCK, SET_GPS,
       SET_MYLOC, SET_SHARE, SET_WIFI, SET_UPDATE, SET_QUICK, SET_SAVER, SET_VERSION, SET_ID,   // everyday things first; from here on for those who know why
       SET_FREQ, SET_BW, SET_SF, SET_CR, SET_TX, SET_HASH, SET_SCOPE, SET_AUTOADD, SET_OVERWRITE, SET_ADVLOC, SET_TELEM, SET_TEST, SET_RESET, SET_ABOUT, SET_COUNT };
static_assert(SET_REGION == REGION_ROW, "REGION_ROW");

// ================================================================ quick replies (from SET)

static uint8_t about_page;
static void drawKey() {
  ChannelDetails ch;
  if (!the_mesh.getChannel(key_channel, ch)) return;
  bool wide = false;
  for (int i = 16; i < 32; i++) wide |= ch.channel.secret[i] != 0;
  drawStatus(ch.name);
  drawRow(0, false, "Its key. Whoever has it can read", NULL, C_DIM);
  for (int r = 0; r < (wide ? 4 : 2); r++) {
    char s[24];
    const uint8_t* b = ch.channel.secret + r * 8;
    snprintf(s, sizeof(s), "%02x%02x %02x%02x %02x%02x %02x%02x", b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
    drawRow(1 + r, false, s);
  }
  if (!wide) drawRow(4, false, "On the others: Mesh, A, the same", NULL, C_DIM);
  if (!wide) drawRow(5, false, "name, then this key", NULL, C_DIM);
  drawHints("Enter done");
}
static void drawQuick() {
  int n = quickCount(), rows = n < QUICK_COUNT ? n + 1 : n;   // + "Add" row while there's room
  listMove(sel, top, rows, Key{K_NONE});
  drawStatus("Quick replies");
  for (int r = 0; r < BODY_ROWS && top + r < rows; r++) {
    int i = top + r;
    char s[COLS + 1];
    if (i == n) { drawRow(r, i == sel, "+ Add reply", NULL, i == sel ? C_FG : C_DIM); continue; }
    if (i == sel && armed) { drawRow(r, true, "Del again to remove", NULL, C_ALERT); continue; }
    snprintf(s, sizeof(s), "%d %s", i + 1, quick[i]);
    drawRow(r, i == sel, s);
  }
  drawHints(sel < n ? "Enter edit  Del x2  ` back" : "Enter add   ` back");
}

static void keyQuick(const Key& k) {
  int n = quickCount(), rows = n < QUICK_COUNT ? n + 1 : n;
  listMove(sel, top, rows, k);
  if (k.code != K_DEL) armed = false;
  if (k.code == K_BACK) {
    go(S_SETTINGS);
    sel = SET_QUICK;
    listMove(sel, top, SET_COUNT, Key{K_NONE});
  } else if (k.code == K_ENTER) {
    quick_edit = sel;
    startEdit(F_QUICK, sel < n ? quick[sel] : "", S_QUICK);
  } else if (k.code == K_DEL && sel < n) {
    if (!armed) { armed = true; return; }
    quick[sel][0] = 0;
    quickSave();
    armed = false;
    toast("Reply removed");
  }
}

// ================================================================ settings

static const float BWS[] = { 7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250, 500 };
#define NUM_BWS (int)(sizeof(BWS) / sizeof(BWS[0]))
static const char* ADD_LABELS[NUM_ADD_MODES] = { "chat+rpt", "all", "chat", "off" };   // ADD_* order

static void fmtClock(char* dest, int sz) {   // local "YYYY-MM-DD HH:MM", the clock editor's format
  time_t t = client.now() + prefs.tz_hours * 3600;
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(dest, sz, "%Y-%m-%d %H:%M", &tm);
}

static void drawSettings() {
  NodePrefs& np = client.node();
  listMove(sel, top, SET_COUNT, Key{K_NONE});
  drawStatus("Settings");
  for (int r = 0; r < BODY_ROWS && top + r < SET_COUNT; r++) {
    int i = top + r;
    char v[24] = "";
    const char* label = "";
    switch (i) {
      case SET_NAME:    label = "Name"; snprintf(v, sizeof(v), "%.16s", np.node_name); break;
      case SET_RADIO:
        if (i == sel && armed) label = prefs.radio_off ? "Antenna on? Enter again" : "Enter again to turn it off";
        else { label = "Mesh radio"; strcpy(v, prefs.radio_off ? "off" : "on"); }
        break;
      case SET_REGION:  label = "Region";
        snprintf(v, sizeof(v), "%.18s", prefs.region < NUM_PRESETS ? PRESETS[prefs.region].title : "Custom"); break;
      case SET_FREQ:    label = "Frequency"; snprintf(v, sizeof(v), "%.3f", np.freq); break;
      case SET_BW:      label = "Bandwidth"; snprintf(v, sizeof(v), "< %g >", np.bw); break;
      case SET_SF:      label = "Spreading"; snprintf(v, sizeof(v), "< SF%d >", np.sf); break;
      case SET_CR:      label = "Coding rate"; snprintf(v, sizeof(v), "< 4/%d >", np.cr); break;
      case SET_TX:      label = "TX power"; snprintf(v, sizeof(v), "< %d dBm >", np.tx_power_dbm); break;
      case SET_HASH:    label = "Path hash"; snprintf(v, sizeof(v), "< %d byte >", np.path_hash_mode + 1); break;
      case SET_SCOPE:   label = "Region scope";
        snprintf(v, sizeof(v), "%.16s", np.default_scope_name[0] ? np.default_scope_name : "none"); break;
      case SET_AUTOADD: label = "Auto-add"; snprintf(v, sizeof(v), "< %s >", ADD_LABELS[client.addMode()]); break;
      case SET_OVERWRITE: label = "Overwrite old"; strcpy(v, client.overwrite() ? "< on >" : "< off >"); break;
      case SET_BT:      label = "Bluetooth"; strcpy(v, prefs.ble_off ? "< off >" : prefs.radio_off ? "< needs mesh radio >" : "< on >"); break;
      case SET_SAVER:   label = "Power saver"; strcpy(v, !prefs.saver ? "< off >" : !prefs.ble_off ? "< needs BT off >" : prefs.radio_off || !radio_ok ? "< needs mesh radio >" : bluetoothBegun() ? "< after restart >" : "< on >"); break;
      case SET_LOCK:    label = "PIN lock"; strcpy(v, lockSet() ? "on" : lockDamaged() ? "check: set again" : "off"); break;
      case SET_SHARE:   label = "Position in check-ins"; strcpy(v, prefs.share_pos ? "< on >" : "< off >"); break;
      case SET_BATT:    label = "Battery percent"; strcpy(v, prefs.batt_pct ? "< on >" : "< off >"); break;
      case SET_NIGHT:   label = "Red night screen"; strcpy(v, prefs.night ? "< on >" : "< off >"); break;
      case SET_PIN:     label = "Phone app PIN";
        if (prefs.ble_off || prefs.radio_off) strcpy(v, prefs.radio_off ? "mesh radio is off" : "Bluetooth is off");
        else if (interface_manager.isConnected()) strcpy(v, "connected");
        else snprintf(v, sizeof(v), "%06u", (unsigned)the_mesh.getBLEPin());
        break;
      case SET_BRIGHT:  label = "Brightness"; snprintf(v, sizeof(v), "< %d/4 >", prefs.brightness + 1); break;
      case SET_SCREEN:  label = "Screen off";
        if (SCREEN_OFF_SECS[prefs.screen_off] == 0) strcpy(v, "< never >");
        else snprintf(v, sizeof(v), "< %ds >", SCREEN_OFF_SECS[prefs.screen_off]);
        break;
      case SET_BEEP:    label = "Beep";
        if (prefs.beep % 4) snprintf(v, sizeof(v), "< beep %d >", prefs.beep % 4); else strcpy(v, "< off >");
        break;
      case SET_QUICK:   label = "Quick replies"; snprintf(v, sizeof(v), "%d", quickCount()); break;
      case SET_TEST:    label = "Test tab"; strcpy(v, prefs.test_tab ? "< on >" : "< off >"); break;
      case SET_TZ:      label = "Time zone"; snprintf(v, sizeof(v), "< UTC%+d >", prefs.tz_hours); break;
      case SET_CLOCK: {
        static const char* SRC[] = { "Clock", "Clock (mesh)", "Clock (set)", "Clock (GPS)", "Clock (app)" };
        label = SRC[client.clockSource()];
        if (client.clockSynced()) fmtClock(v, sizeof(v)); else strcpy(v, "not set");
        break;
      }
      case SET_GPS: {
        static const char* MODES[] = { "< off >", "< clock >", "< location >" };
        label = "GPS";
        strcpy(v, MODES[prefs.gps % 3]);
        break;
      }
      case SET_MYLOC: {
        double lat, lon;
        label = "My location";
        if (gps_state == GPS_SEARCH && (gps_req || prefs.gps == GPS_MODE_LOC))
          snprintf(v, sizeof(v), "fix... %us %dsat", (unsigned)gpsSearchSecs(), gpsSats());
        else if (myPosition(lat, lon)) snprintf(v, sizeof(v), "%.4f,%.4f", lat, lon);
        else strcpy(v, "none");
        break;
      }
      case SET_ADVLOC:  label = "Position in adverts";
        strcpy(v, np.advert_loc_policy == ADVERT_LOC_SHARE ? "< on >" : "< off >");
        break;
      case SET_TELEM: {   // battery (and MCU temperature) to whoever requests it; no location sensor reports here
        static const char* MODES[] = { "< off >", "< favourites >", "< everyone >" };
        label = "Share battery level";
        strcpy(v, MODES[np.telemetry_mode_base % 3]);
        break;
      }
      case SET_ID:      label = "My ID"; mesh::Utils::toHex(v, client.selfPubKey(), 4); break;
      case SET_VERSION: label = "Firmware"; snprintf(v, sizeof(v), "v%s", FW_VERSION); break;
      case SET_UPDATE:  label = "Check for updates"; strcpy(v, "Enter"); break;
      case SET_WIFI:    label = armed && i == sel ? "Enter again to forget it" : "Saved Wi-Fi"; if (!(armed && i == sel)) strcpy(v, wifiSaved() ? "yes" : "none, Enter adds"); break;
      case SET_RESET:   label = armed && i == sel ? "Enter again to WIPE ALL" : "Factory reset"; break;
      case SET_ABOUT:   label = "About and credits"; strcpy(v, "open source"); break;
    }
    drawRow(r, i == sel, label, v, (i == SET_RESET || i == SET_RADIO) && armed && i == sel ? C_ALERT : C_FG);
  }
  drawHints("Enter edit   , / change");
}

// ================================================================ PIN lock settings

static void askLock() {
  askText("PIN lock", lockSet() ? "New PIN (empty: no lock):" : "PIN, 4 to 10 letters or digits:", "Keeps people out, not experts", 10, "", S_SETTINGS, [](const char* s) {
    int n = strlen(s);
    for (const char* p = s; *p; p++) if (!isalnum((uint8_t)*p)) n = 1;
    if (n == 0) { toast(lockSave(NULL, NULL) ? "No lock" : "Storage problem: set the PIN again"); return; }
    if (n < 4) { toast("4 to 10 letters or digits"); return; }
    strlcpy(new_pin, s, sizeof(new_pin));
    askText("PIN lock", "Wipe code (empty: none):", "Typed instead, it erases all", 10, "", S_SETTINGS, [](const char* w) {
      bool ok = true;
      for (const char* p = w; *p; p++) ok &= isalnum((uint8_t)*p) != 0;
      if (w[0] && (!ok || strlen(w) < 4 || !strcmp(w, new_pin))) { secretsClear(); toast("Letters or digits, 4+, not the PIN"); return; }
      bool saved = lockSave(new_pin, w);
      secretsClear();
      toast(!saved ? "Storage problem: set the PIN again" : w[0] ? "Lock and wipe code set" : "Lock set");
    });
  });
}

static void keySettings(const Key& k) {
  NodePrefs& np = client.node();
  listMove(sel, top, SET_COUNT, k);
  if (k.code != K_ENTER) armed = false;   // moving to another row must not carry the confirmation along
  int d = k.code == K_RIGHT || k.code == K_ENTER ? 1 : k.code == K_LEFT ? -1 : 0;

  if (k.code == K_ENTER) {
    char s[24];
    switch (sel) {
      case SET_NAME: startEdit(F_NAME, np.node_name, S_SETTINGS); return;
      case SET_FREQ:
        snprintf(s, sizeof(s), "%.3f", np.freq);
        startEdit(F_FREQ, s, S_SETTINGS);
        return;
      case SET_SCOPE: startEdit(F_SCOPE, np.default_scope_name, S_SETTINGS); return;
      case SET_CLOCK:
        if (client.clockSynced()) fmtClock(s, sizeof(s)); else strcpy(s, "20");
        startEdit(F_CLOCK, s, S_SETTINGS);
        return;
      case SET_REGION:
        from_settings = true;
        go(S_REGION);
        sel = prefs.region < NUM_PRESETS ? prefs.region : 0;
        listMove(sel, top, NUM_PRESETS, Key{K_NONE});
        return;
      case SET_QUICK:
        go(S_QUICK);
        return;
      case SET_ABOUT:
        go(S_ABOUT);
        return;
      case SET_UPDATE:
        askDownload(FETCH_UPDATES);
        return;
      case SET_WIFI:
        if (!wifiSaved()) { askWifi(); return; }
        if (!armed) { armed = true; return; }
        armed = false;
        toast(wifiForget() ? "Wi-Fi forgotten" : "Couldn't remove it: storage problem");
        return;
      case SET_LOCK:
        askLock();
        return;
      case SET_MYLOC:
        gpsRequest();
        toast(gps_req ? "Getting a GPS fix" : "Location is up to date");
        return;
      case SET_RADIO:
        if (armed) {   // read at boot: a restart also drops anything still waiting to be sent
          prefs.radio_off = !prefs.radio_off;
          if (prefsSave() && radioSettingStored()) { storeFlush(); fieldFlush(); ESP.restart(); }
          prefs.radio_off = !prefs.radio_off;   // a restart now would come up with the old setting
          armed = false;
          toast("Couldn't save: storage problem");
          return;
        }
        armed = true;
        return;
      case SET_RESET:
        if (armed) storeWipe();
        armed = true;
        return;
    }
  }
  if (d == 0) return;
  switch (sel) {   // node settings (shared with the phone app)
    case SET_BW: {
      int i = 0;
      while (i < NUM_BWS - 1 && BWS[i] < np.bw - 0.01f) i++;
      np.bw = BWS[constrain(i + d, 0, NUM_BWS - 1)];
      break;
    }
    case SET_SF:     np.sf = constrain(np.sf + d, 5, 12); break;
    case SET_CR:     np.cr = constrain(np.cr + d, 5, 8); break;
    case SET_TX:     np.tx_power_dbm = constrain(np.tx_power_dbm + d, 2, MAX_LORA_TX_POWER); break;
    case SET_HASH:   np.path_hash_mode = constrain(np.path_hash_mode + d, 0, 2); break;
    case SET_AUTOADD: client.setAddMode((client.addMode() + NUM_ADD_MODES + d) % NUM_ADD_MODES, client.overwrite()); return;
    case SET_OVERWRITE: client.setAddMode(client.addMode(), !client.overwrite()); return;
    case SET_ADVLOC: np.advert_loc_policy = np.advert_loc_policy == ADVERT_LOC_SHARE ? ADVERT_LOC_NONE : ADVERT_LOC_SHARE; break;
    case SET_TELEM:   // off / favourites (per-contact permission, kept equal to the favourite mark) / everyone
      np.telemetry_mode_base = (np.telemetry_mode_base % 3 + 3 + d) % 3;
      if (np.telemetry_mode_base == TELEM_MODE_ALLOW_FLAGS) client.telemetryFavsSync();
      break;
    default: goto ui_prefs;
  }
  if (sel == SET_BW || sel == SET_SF || sel == SET_CR) { prefs.region = REGION_CUSTOM; prefsSave(); }
  if (sel >= SET_BW && sel <= SET_TX) client.applyRadio();
  client.saveNode();
  return;

ui_prefs:   // the device's own settings
  switch (sel) {
    case SET_SAVER:  prefs.saver = !prefs.saver; break;
    case SET_SHARE:  prefs.share_pos = !prefs.share_pos; break;
    case SET_NIGHT:  prefs.night = !prefs.night; break;
    case SET_BATT:   prefs.batt_pct = !prefs.batt_pct; break;
    case SET_BT:     prefs.ble_off = !prefs.ble_off;
      if (!prefs.ble_off && !prefs.radio_off && !bluetoothBegun()) {   // it was off at start-up, so nothing of it was loaded
        if (!prefsSave()) { prefs.ble_off = 1; toast("Couldn't save: storage problem"); return; }
        uiBare("Bluetooth on", "Restarting", false);
        storeFlush();
        fieldFlush();
        delay(700);
        ESP.restart();
      }
      bluetoothApply();
      break;
    case SET_BRIGHT: prefs.brightness = (prefs.brightness + 4 + d) % 4; applyBrightness(); break;
    case SET_SCREEN: prefs.screen_off = (prefs.screen_off + 6 + d) % 6; break;
    case SET_BEEP:   prefs.beep = (prefs.beep % 4 + 4 + d) % 4; beepPlay(prefs.beep); break;
    case SET_TEST:   prefs.test_tab = !prefs.test_tab; break;
    case SET_GPS:    prefs.gps = (prefs.gps + 3 + d) % 3; gpsApply(); break;
    case SET_TZ:     prefs.tz_hours = constrain(prefs.tz_hours + d, -12, 14); break;
    default: return;
  }
  prefsSave();
}

// ================================================================ dispatch

// ================================================================ the Hall: home, and the apps that start here

#define SLIDE_MS 150
#define WALK_MS  190    // into an app
#define ARRIVE_MS 700   // start-up: walking up to the first door
static hall::Home home;
static hall::Status home_status;
static hall::App home_app = hall::MESH;
static bool locked;
static int home_dir;                  // sliding in from: -1 left, 1 right, 0 no
static uint32_t home_at;              // when the slide or walk began
static bool home_started;             // the start-up walk has begun
static enum { H_STILL, H_SLIDE, H_WALK, H_ARRIVE } home_anim = H_ARRIVE;

static bool homeAnimating() { return screen == S_HOME && home_anim != H_STILL; }

static void openApp(hall::App a) {
  static const Screen FIRST[hall::APPS] = { S_INBOX, S_CHECKIN, S_TRAIL, S_LIBRARY, S_STORES, S_TOOLS, S_SETTINGS };
  go(FIRST[a]);
}

int unreadCount() {
  int n = 0;
  for (int i = 0; i < msgCount(); i++) n += msgAt(i)->unread;
  return n;
}

static void prepareHome() {
  home.app = home_app;
  home.alert = false;
  home.badges = fieldBadges();
  int unread = unreadCount();
  if (unread) home.badges |= 1 << hall::MESH;
  char *h = home.headline, *d = home.detail;
  const int hs = sizeof(home.headline), ds = sizeof(home.detail);
  memset(h, 0, hs);
  memset(d, 0, ds);
  switch (home_app) {
    case hall::MESH:
      if (prefs.radio_off) { strcpy(h, "Radio is off"); strcpy(d, "Settings turns it on"); break; }
      if (!radio_ok) { strcpy(h, "No radio"); strcpy(d, "Check the LoRa cap"); home.alert = true; break; }
      if (unread) snprintf(h, hs, unread == 1 ? "1 new message" : "%d new messages", unread); else strcpy(h, "No new messages");
      snprintf(d, ds, "%u packets heard", (unsigned)radio_driver.getPacketsRecv());
      break;
    case hall::SETTINGS:
      snprintf(h, hs, "%.24s", prefs.region < NUM_PRESETS ? PRESETS[prefs.region].title : "Custom radio");
      snprintf(d, ds, "%.3f MHz", client.node().freq);
      break;
    default: fieldHome(home_app, h, hs, d, ds, home.alert);
  }

  memset(&home_status, 0, sizeof(home_status));
  char t[8];
  if (client.clockSynced()) fmtTime(t, client.now()); else strcpy(t, "--:--");
  StrHelper::strncpy(home_status.clock, t, sizeof(home_status.clock));
  home_status.bars = signalBars();
  home_status.batt = min(battPercent(), 100);
  home_status.pct = prefs.batt_pct;
  home_status.link = prefs.ble_off || prefs.radio_off ? "" : "BT";

  home.slide = home.walk = 0;
  if (!home_started) { home_started = true; home_at = millis(); }   // the first frame after start-up
  uint32_t dt = millis() - home_at;
  if (home_anim == H_SLIDE) {
    float p = 1 - (float)dt / SLIDE_MS;
    if (p <= 0) home_anim = H_STILL; else home.slide = home_dir * p * p;
  } else if (home_anim == H_ARRIVE) {
    float p = 1 - (float)dt / ARRIVE_MS;
    if (p <= 0) home_anim = H_STILL; else home.walk = p * p;
  } else if (home_anim == H_WALK) {
    float p = (float)dt / WALK_MS;
    if (p < 1) home.walk = p * p;
    else { home_anim = H_STILL; openApp(home_app); }
  }
}

static void homeGo(hall::App a, int dir) {
  home_app = a;
  home_dir = dir;
  home_anim = H_SLIDE;
  home_at = millis();
}

static void keyHome(const Key& k) {
  if (home_anim == H_WALK) return;
  if (k.code == K_RIGHT || k.code == K_TAB || k.code == K_DOWN) homeGo((hall::App)((home_app + 1) % hall::APPS), 1);
  else if (k.code == K_LEFT || k.code == K_UP) homeGo((hall::App)((home_app + hall::APPS - 1) % hall::APPS), -1);
  else if (k.code == K_ENTER || (k.code == K_CHAR && k.ch >= '1' && k.ch < '1' + hall::APPS)) {
    if (k.code == K_CHAR) home_app = (hall::App)(k.ch - '1');
    home_anim = H_WALK;
    home_at = millis();
  }
}

static hall::App appOf(Screen s) {
  if (fieldScreen(s)) return fieldApp(s);
  switch (s) {
    case S_HOME: return home_app;
    case S_SCOUT: return hall::TOOLS;
    case S_REGION: case S_TZ: case S_CONFIRM: case S_SETTINGS: case S_QUICK: case S_ABOUT: case S_NOTICE: return hall::SETTINGS;
    default: return hall::MESH;
  }
}
hall::App screenApp() {
  if (screen != S_EDIT) return appOf(screen);
  return edit_back == S_REGION ? hall::SETTINGS : appOf(edit_back);
}

void uiLockAtStart() { locked = lockSet() || lockLost(); }   // also when the settings were lost and the set-up starts again
void uiLock() {
  if (!lockSet() || locked || !prefs.onboarded) return;
  locked = true;
  lockClosed();
  secretsClear();
  memset(input, 0, sizeof(input));
  toastClear();
  go(S_LOCK);
  bluetoothApply();   // off: a paired phone could read everything
}
static bool noticeOk() { static bool ok; return ok = ok || SPIFFS.exists("/notice"); }   // its own file: an older version still reads the settings
Screen uiFirst() { return !noticeOk() ? S_NOTICE : prefs.onboarded ? S_HOME : S_REGION; }
void uiUnlocked() { locked = false; bluetoothApply(); home_anim = H_ARRIVE; home_started = false; go(uiFirst()); timerMissed(); }
bool uiLocked() { return locked; }

bool screenNeedsFill() { return screen != S_HOME && screen != S_LOCK; }

void screenPrepare() {
  if (screen == S_CONTACT && !client.contactByConv(cur_conv)) go(contact_back);   // removed meanwhile
  if (screen == S_HOME) prepareHome();   // may open an app at the end of its walk
  if (fieldScreen(screen)) { fieldPrepare(screen); return; }
  switch (screen) {
    case S_INBOX: prepareInbox(); break;
    case S_CHAT:  prepareChat(); break;
    case S_SCOUT: prepareScout(); break;
    default: break;
  }
}

bool screenStale() {
  scoutSample();
  if (fieldScreen(screen)) return fieldStale(screen);
  if (screen != S_HOME) return true;   // clocks, cursors and ages
  hall::Home was = home;               // the hall's glow is the slowest thing to draw: only when something changed
  hall::Status st = home_status;
  prepareHome();
  return screen != S_HOME || strcmp(was.headline, home.headline) || strcmp(was.detail, home.detail) || was.badges != home.badges ||
         was.alert != home.alert || strcmp(st.clock, home_status.clock) || st.bars != home_status.bars || st.batt != home_status.batt;
}

// What Back means on an app's first page: home to the hall.
static bool backToHome(const Key& k) {
  if (k.code != K_BACK || !prefs.onboarded) return false;
  if (screen == S_LOCK) return true;
  if (screen == S_LIBRARY && fieldTyping()) return false;   // first it clears the search
  if (screen == S_SCOUT) { go(S_TOOLS); return true; }
  if (fieldScreen(screen) && fieldBack(screen) != S_HOME) { go(fieldBack(screen)); return true; }
  if (!fieldScreen(screen)) switch (screen) {
    case S_INBOX: case S_REPEATERS: case S_RADIO: case S_SETTINGS: break;
    case S_CONTACTS: if (filter[0]) return false; break;
    case S_TEST: if (test_page == TP_RUN && client.testRunning() >= 0) return false; break;   // there Back stops the test
    default: return false;
  }
  home_app = screenApp();
  home_anim = H_STILL;
  go(S_HOME);
  return true;
}

void screenDraw() {
  switch (screen) {
    case S_REGION:    drawRegion(); break;
    case S_EDIT:      drawEdit(); break;
    case S_TZ:        drawTz(); break;
    case S_CONFIRM:   drawConfirm(); break;
    case S_INBOX:     drawInbox(); break;
    case S_CHAT:      drawChat(); break;
    case S_CONTACTS:  drawContacts(false); break;
    case S_REPEATERS: drawContacts(true); break;
    case S_CONTACT:   drawContact(); break;
    case S_RADIO:     drawRadio(); break;
    case S_SETTINGS:  drawSettings(); break;
    case S_TEST:      drawTest(); break;
    case S_PACKET:    drawPacket(); break;
    case S_QUICK:     drawQuick(); break;
    case S_KEY:       drawKey(); break;
    case S_NOTICE:    hall::drawNotice(hg, true); break;
    case S_ABOUT:     if (about_page == 2) hall::drawNotice(hg, false); else hall::drawAbout(hg, "v" FW_VERSION, about_page == 1); break;
    case S_TRACE:     drawTrace(); break;
    case S_RADAR:     drawRadar(); break;
    case S_HOME:      hall::drawHome(hg, home_status, home); break;
    case S_SCOUT:     drawScoutScreen(); break;
    default:          fieldDraw(screen); break;
  }
}

void screenKey(const Key& k) {
  if (backToHome(k)) return;
  bool typing = screen == S_CHAT || screen == S_EDIT;
  if (screen == S_LOCK) { fieldKey(screen, k); return; }

  // tab switching: Tab cycles, digits jump (Fn+digit in a chat). Not while onboarding or editing a field.
  if (prefs.onboarded && screen != S_EDIT && screen != S_HOME && screenApp() == hall::MESH) {
    int tabs = prefs.test_tab ? 5 : 4, cur = -1;
    for (int i = 0; i < tabs; i++) if (TABS[i] == screen) cur = i;
    if (k.code == K_TAB) {
      go(TABS[(cur + 1) % tabs]);
      return;
    }
    if (k.code == K_CHAR && k.ch >= '1' && k.ch < '1' + tabs && (k.fn || !typing)) {
      go(TABS[k.ch - '1']);
      return;
    }
  }
  if (!typing && k.code == K_CHAR && !k.fn) {   // arrow keys work without Fn when not typing
    const char* arrows = ";.,/";
    const char* p = strchr(arrows, k.ch);
    if (p) { screenKey(Key{(uint8_t)(K_UP + (p - arrows)), 0, true}); return; }
  }

  switch (screen) {
    case S_REGION:    keyRegion(k); break;
    case S_EDIT:      keyEdit(k); break;
    case S_TZ:        keyTz(k); break;
    case S_CONFIRM:   keyConfirm(k); break;
    case S_INBOX:     keyInbox(k); break;
    case S_CHAT:      keyChat(k); break;
    case S_CONTACTS:  keyContacts(k, false); break;
    case S_REPEATERS: keyContacts(k, true); break;
    case S_CONTACT:   keyContact(k); break;
    case S_RADIO:     keyRadio(k); break;
    case S_SETTINGS:  keySettings(k); break;
    case S_TEST:      keyTest(k); break;
    case S_PACKET:    keyPacket(k); break;
    case S_QUICK:     keyQuick(k); break;
    case S_KEY:       if (k.code == K_ENTER || k.code == K_BACK) go(S_INBOX); break;
    case S_NOTICE:
      if (k.code == K_ENTER) { cardNoted(); uint8_t b = 1; fileSave("/notice", &b, 1); go(noticeOk() ? uiFirst() : prefs.onboarded ? S_HOME : S_REGION); }
      break;
    case S_ABOUT:
      if (k.code == K_ENTER) about_page = (about_page + 1) % 3;
      if (k.code == K_BACK) { about_page = 0; go(S_SETTINGS); sel = SET_ABOUT; listMove(sel, top, SET_COUNT, Key{K_NONE}); }
      break;
    case S_TRACE:     keyTrace(k); break;
    case S_RADAR:     keyRadar(k); break;
    case S_HOME:      keyHome(k); break;
    case S_SCOUT:     keyLog(k); break;
    default:          fieldKey(screen, k); break;
  }
  if (screen != S_REGION) from_settings = false;
}
