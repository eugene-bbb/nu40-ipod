#include "Notify.h"
#include "Config.h"
#include "Link.h"
#include "Clock.h"
#include <bluefruit.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>

using namespace Adafruit_LittleFS_Namespace;

static BLEAncs bleancs;

// Copy at most cap-1 bytes, never leaving half a UTF-8 character at the end.
static void copyStr(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && (((uint8_t)src[n]) & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

// ---------------------------------------------------------------- Filter config
#define MAX_APPS      64
#define MAX_SENDERS   64
#define APP_ID_MAX    48
#define NAME_MAX_LEN  40
#define CFG_FILE      "/nf.cfg"

enum { RULE_OFF = 0, RULE_ALL = 1, RULE_LIST = 2 };

struct AppRule { char id[APP_ID_MAX]; uint8_t state; };
struct Sender  { char app[APP_ID_MAX]; char name[NAME_MAX_LEN]; };

struct FilterCfg {
  int16_t dndStart, dndEnd;               // minutes of day, -1 = off
  uint8_t appCount, senderCount;
  AppRule apps[MAX_APPS];
  Sender  senders[MAX_SENDERS];
};

static FilterCfg live;       // used by the filter
static FilterCfg staging;    // being received from the app

static void cfgClear(FilterCfg& c) {
  memset(&c, 0, sizeof(c));
  c.dndStart = c.dndEnd = -1;
}

static void cfgAddApp(FilterCfg& c, const char* id, int state) {
  if (c.appCount >= MAX_APPS) return;
  copyStr(c.apps[c.appCount].id, id, APP_ID_MAX);
  c.apps[c.appCount].state = (uint8_t)state;
  c.appCount++;
}

static void cfgAddSender(FilterCfg& c, const char* app, const char* name) {
  if (c.senderCount >= MAX_SENDERS || !name[0]) return;
  copyStr(c.senders[c.senderCount].app, app, APP_ID_MAX);
  copyStr(c.senders[c.senderCount].name, name, NAME_MAX_LEN);
  c.senderCount++;
}

// One config line: "D <s> <e>", "A <appId> <state>", "W <appId> <name...>"
static void cfgParseLine(FilterCfg& c, char* line) {
  if (line[0] == 'D') {
    int s = -1, e = -1;
    if (sscanf(line + 1, "%d %d", &s, &e) == 2) { c.dndStart = s; c.dndEnd = e; }
  } else if (line[0] == 'A' || line[0] == 'W') {
    char* id = line + 1;
    while (*id == ' ') id++;
    char* sp = strchr(id, ' ');
    if (!sp) return;
    *sp = '\0';
    char* rest = sp + 1;
    if (line[0] == 'A') cfgAddApp(c, id, atoi(rest));
    else                cfgAddSender(c, id, rest);
  }
}

static void cfgSave(const FilterCfg& c) {
  InternalFS.remove(CFG_FILE);
  File f(InternalFS);
  if (!f.open(CFG_FILE, FILE_O_WRITE)) return;
  char line[128];
  int n = snprintf(line, sizeof(line), "D %d %d\n", c.dndStart, c.dndEnd);
  f.write((uint8_t*)line, n);
  for (int i = 0; i < c.appCount; i++) {
    n = snprintf(line, sizeof(line), "A %s %d\n", c.apps[i].id, c.apps[i].state);
    f.write((uint8_t*)line, n);
  }
  for (int i = 0; i < c.senderCount; i++) {
    n = snprintf(line, sizeof(line), "W %s %s\n", c.senders[i].app, c.senders[i].name);
    f.write((uint8_t*)line, n);
  }
  f.close();
}

static void cfgLoad() {
  cfgClear(live);
  File f(InternalFS);
  if (!f.open(CFG_FILE, FILE_O_READ)) return;
  char line[128];
  int len = 0;
  while (f.available()) {
    int ch = f.read();
    if (ch < 0) break;
    if (ch == '\n') {
      line[len] = '\0';
      if (len > 0) cfgParseLine(live, line);
      len = 0;
    } else if (len < (int)sizeof(line) - 1) {
      line[len++] = (char)ch;
    }
  }
  f.close();
}

// ASCII case-insensitive substring search on UTF-8 bytes.
static bool containsFold(const char* hay, const char* needle) {
  size_t n = strlen(needle);
  if (n == 0) return false;
  for (const char* h = hay; *h; h++) {
    size_t i = 0;
    while (i < n && h[i]) {
      char a = h[i], b = needle[i];
      if (a >= 'A' && a <= 'Z') a += 32;
      if (b >= 'A' && b <= 'Z') b += 32;
      if (a != b) break;
      i++;
    }
    if (i == n) return true;
  }
  return false;
}

static bool filterAllows(const char* appId, const char* title, const char* subtitle) {
  for (int i = 0; i < live.appCount; i++) {
    if (strcmp(live.apps[i].id, appId) != 0) continue;
    if (live.apps[i].state == RULE_ALL) return true;
    if (live.apps[i].state != RULE_LIST) return false;
    for (int s = 0; s < live.senderCount; s++) {
      if (strcmp(live.senders[s].app, appId) != 0) continue;
      if (containsFold(title, live.senders[s].name) || containsFold(subtitle, live.senders[s].name)) return true;
    }
    return false;
  }
  // Apps without their own rule follow the "other apps" rule (app id "*").
  for (int i = 0; i < live.appCount; i++)
    if (strcmp(live.apps[i].id, "*") == 0) return live.apps[i].state == RULE_ALL;
  return false;
}

static bool inDnd() {
  if (live.dndStart < 0 || live.dndEnd < 0 || live.dndStart == live.dndEnd || !clockValid()) return false;
  ClockTime t;
  clockNow(t);
  int m = t.hour * 60 + t.minute;
  if (live.dndStart < live.dndEnd) return m >= live.dndStart && m < live.dndEnd;
  return m >= live.dndStart || m < live.dndEnd;          // wraps past midnight
}

// "NF ..." messages from the app
static bool nfHandler(const char* tag, char* args) {
  if (strcmp(tag, "NF") != 0) return false;
  if (strncmp(args, "BEGIN", 5) == 0) {
    cfgClear(staging);
  } else if (strncmp(args, "DND ", 4) == 0) {
    char line[40];
    snprintf(line, sizeof(line), "D %s", args + 4);
    cfgParseLine(staging, line);
  } else if (strncmp(args, "APP ", 4) == 0) {
    char line[APP_ID_MAX + 16];
    snprintf(line, sizeof(line), "A %s", args + 4);
    cfgParseLine(staging, line);
  } else if (strncmp(args, "WHO ", 4) == 0) {
    char line[APP_ID_MAX + NAME_MAX_LEN + 8];
    snprintf(line, sizeof(line), "W %s", args + 4);
    cfgParseLine(staging, line);
  } else if (strncmp(args, "END", 3) == 0) {
    live = staging;
    cfgSave(live);
    linkSendf("ACK NF");
  }
  return true;
}

// ---------------------------------------------------------------- Text helpers
// Remove bidi marks, control characters and line breaks; cut at a UTF-8 boundary.
static void cleanText(char* s, size_t cap) {
  size_t w = 0;
  for (size_t r = 0; s[r] && w < cap - 1; ) {
    uint8_t c = (uint8_t)s[r];
    if (c == 0xE2 && (uint8_t)s[r + 1] == 0x80 && s[r + 2] &&
        (((uint8_t)s[r + 2] >= 0xAA && (uint8_t)s[r + 2] <= 0xAE) || (uint8_t)s[r + 2] == 0x8E || (uint8_t)s[r + 2] == 0x8F)) {
      r += 3;                                // U+202A..U+202E, U+200E/F
      continue;
    }
    if (c < 0x20) { if (w > 0 && s[w - 1] != ' ') s[w++] = ' '; r++; continue; }
    s[w++] = (char)c;
    r++;
  }
  while (w > 0 && (s[w - 1] == ' ')) w--;
  // do not leave half a UTF-8 character at the end
  size_t k = w;
  while (k > 0 && ((uint8_t)s[k - 1] & 0xC0) == 0x80) k--;
  if (k > 0 && ((uint8_t)s[k - 1] & 0x80)) {
    uint8_t lead = (uint8_t)s[k - 1];
    size_t need = (lead >= 0xF0) ? 4 : (lead >= 0xE0) ? 3 : 2;
    if (w - (k - 1) < need) w = k - 1;
  }
  s[w] = '\0';
}

struct KnownApp { const char* id; const char* name; };
static const KnownApp KNOWN[] = {
  {"com.kakao.talk", "카카오톡"},
  {"com.apple.MobileSMS", "메시지"},
  {"com.apple.mobilephone", "전화"},
  {"com.apple.facetime", "FaceTime"},
  {"com.burbn.instagram", "Instagram"},
  {"com.apple.mobilemail", "메일"},
  {"com.google.Gmail", "Gmail"},
  {"com.apple.mobilecal", "캘린더"},
  {"com.apple.reminders", "미리알림"},
};

static char nameCache[8][APP_ID_MAX + 24];     // "<appId>\t<name>" for apps not in KNOWN
static uint8_t nameCacheN = 0;

static void appDisplayName(const char* appId, char* out, size_t cap) {
  for (auto& k : KNOWN) {
    if (strcmp(k.id, appId) == 0) { copyStr(out, k.name, cap); out[cap - 1] = '\0'; return; }
  }
  for (uint8_t i = 0; i < nameCacheN; i++) {
    size_t n = strlen(appId);
    if (strncmp(nameCache[i], appId, n) == 0 && nameCache[i][n] == '\t') {
      copyStr(out, nameCache[i] + n + 1, cap); out[cap - 1] = '\0'; return;
    }
  }
  // Asking the phone for the display name (ANCS "app attributes") stalled the link,
  // so use the last part of the bundle id ("com.microsoft.Office.Outlook" -> "Outlook").
  // The iPhone app keeps friendly names and shows those.
  char name[24] = {0};
  const char* dot = strrchr(appId, '.');
  copyStr(name, dot ? dot + 1 : appId, sizeof(name));
  if (nameCacheN < 8) {
    snprintf(nameCache[nameCacheN++], sizeof(nameCache[0]), "%s\t%s", appId, name);
  }
  copyStr(out, name, cap);
  out[cap - 1] = '\0';
}

// ---------------------------------------------------------------- ANCS receive (BLE callback task)
struct Raw {
  uint32_t uid;
  uint8_t  event, category;
  bool     preExisting;
  char     appId[APP_ID_MAX];
  char     title[48], subtitle[40], message[104];
};

#define INBOX_N 6
static Raw inbox[INBOX_N];
static volatile uint8_t inHead = 0, inTail = 0;

static void ancsCallback(AncsNotification_t* n) {
  uint8_t next = (inHead + 1) % INBOX_N;
  if (next == inTail) return;                // full: drop
  Raw& r = inbox[inHead];
  memset(&r, 0, sizeof(r));
  r.uid = n->uid;
  r.event = n->eventID;
  r.category = n->categoryID;
  r.preExisting = n->eventFlags.preExisting;
  inHead = next;                             // attributes are read later, from loop()
}

// Reading the attributes blocks until the phone answers, so it must run in loop()
// and never inside the BLE callback.
static void fetchAttributes(Raw& r) {
  if (r.event != ANCS_EVT_NOTIFICATION_ADDED || r.preExisting) return;
  bleancs.getAppID(r.uid, r.appId, sizeof(r.appId));
  bleancs.getTitle(r.uid, r.title, sizeof(r.title));
  bleancs.getSubtitle(r.uid, r.subtitle, sizeof(r.subtitle));
  bleancs.getMessage(r.uid, r.message, sizeof(r.message));
  cleanText(r.appId, sizeof(r.appId));
  cleanText(r.title, sizeof(r.title));
  cleanText(r.subtitle, sizeof(r.subtitle));
  cleanText(r.message, sizeof(r.message));
}

// ---------------------------------------------------------------- History + events (loop context)
#define HIST_N 10
static NotifEntry hist[HIST_N];
static int histCount = 0;

#define EVQ_N 8
struct Ev { NotifEvent type; NotifEntry entry; };
static Ev evq[EVQ_N];
static uint8_t evHead = 0, evTail = 0;

static void pushEvent(NotifEvent t, const NotifEntry& e) {
  uint8_t next = (evHead + 1) % EVQ_N;
  if (next == evTail) return;
  evq[evHead].type = t;
  evq[evHead].entry = e;
  evHead = next;
}

NotifEvent notifyNextEvent(NotifEntry& out) {
  if (evHead == evTail) return NE_NONE;
  NotifEvent t = evq[evTail].type;
  out = evq[evTail].entry;
  evTail = (evTail + 1) % EVQ_N;
  return t;
}

int notifyCount() { return histCount; }
const NotifEntry& notifyAt(int i) { return hist[i]; }

int notifyUnread() {
  int n = 0;
  for (int i = 0; i < histCount; i++) if (hist[i].unread) n++;
  return n;
}

void notifyMarkAllRead() { for (int i = 0; i < histCount; i++) hist[i].unread = false; }

static void histPush(const NotifEntry& e) {
  int n = histCount < HIST_N ? histCount : HIST_N - 1;
  for (int i = n; i > 0; i--) hist[i] = hist[i - 1];
  hist[0] = e;
  if (histCount < HIST_N) histCount++;
}

static void reportSeen(bool allowed, const char* appName, const Raw& r) {
  // NF SEEN <allowed> US <appId> US <appName> US <title> US <subtitle> US <message>   (US = 0x1F)
  linkSendf("NF SEEN %d\x1F%s\x1F%s\x1F%s\x1F%s\x1F%s", allowed ? 1 : 0, r.appId, appName, r.title, r.subtitle, r.message);
}

static void processRaw(const Raw& r) {
  if (r.event == ANCS_EVT_NOTIFICATION_REMOVED) {
    if (r.category == ANCS_CAT_INCOMING_CALL) {
      NotifEntry e;
      memset(&e, 0, sizeof(e));
      e.uid = r.uid;
      pushEvent(NE_CALL_END, e);
    }
    return;
  }
  if (r.event != ANCS_EVT_NOTIFICATION_ADDED || r.preExisting || !r.appId[0]) return;

  NotifEntry e;
  memset(&e, 0, sizeof(e));
  e.uid = r.uid;
  e.category = r.category;
  e.unread = true;
  copyStr(e.appId, r.appId, sizeof(e.appId));
  appDisplayName(r.appId, e.appName, sizeof(e.appName));
  Serial.println("[ancs] name ok");
  copyStr(e.title, r.title, sizeof(e.title));
  copyStr(e.subtitle, r.subtitle, sizeof(e.subtitle));
  copyStr(e.message, r.message, sizeof(e.message));
  if (clockValid()) { ClockTime t; clockNow(t); e.minuteOfDay = t.hour * 60 + t.minute; } else e.minuteOfDay = -1;

  bool allowed = filterAllows(r.appId, r.title, r.subtitle);
  Serial.println(allowed ? "[ancs] allowed" : "[ancs] blocked");
  reportSeen(allowed, e.appName, r);
  Serial.println("[ancs] reported");
  if (!allowed) return;

  e.silent = inDnd();
  if (r.category == ANCS_CAT_INCOMING_CALL) {
    if (!e.silent) pushEvent(NE_CALL_START, e);
    return;                                  // calls are not kept in the list
  }
  histPush(e);
  pushEvent(NE_NEW, e);
}

// ---------------------------------------------------------------- ANCS subscription
static bool ancsOn = false;
static uint16_t ancsConn = BLE_CONN_HANDLE_INVALID;
static uint32_t nextTryMs = 0;
static uint8_t  tryCount = 0;

static bool trySubscribe(uint16_t hdl) {
  BLEConnection* conn = Bluefruit.Connection(hdl);
  if (!conn || !conn->secured()) return false;
  if (!bleancs.discovered() && !bleancs.discover(hdl)) return false;
  if (!bleancs.enableNotification()) return false;
  return true;
}

void notifyBegin() {
  InternalFS.begin();
  cfgLoad();
  bleancs.begin();
  bleancs.setNotificationCallback(ancsCallback);
  linkAddHandler(nfHandler);
}

void notifyAdvertise() {
  if (!Bluefruit.Advertising.addService(bleancs)) Serial.println("[ancs] solicitation does not fit");
}

void notifyOnSecured(uint16_t hdl) {
  ancsConn = hdl;
  tryCount = 0;
  ancsOn = trySubscribe(hdl);
  Serial.println(ancsOn ? "[ancs] subscribed" : "[ancs] not available yet");
  nextTryMs = millis() + 10000;
}

void notifyOnDisconnect() {
  ancsOn = false;
  ancsConn = BLE_CONN_HANDLE_INVALID;
}

bool notifyActive() { return ancsOn; }

void notifyDeclineCall(uint32_t uid) {
  if (ancsOn) bleancs.performAction(uid, ANCS_ACTION_NEGATIVE);
}

void notifyPoll() {
  // ANCS can be refused until the user turns on "Share System Notifications"
  // on the iPhone; keep trying with growing gaps.
  if (!ancsOn && ancsConn != BLE_CONN_HANDLE_INVALID && (int32_t)(millis() - nextTryMs) >= 0) {
    ancsOn = trySubscribe(ancsConn);
    if (ancsOn) Serial.println("[ancs] subscribed");
    static const uint32_t gaps[] = {20000, 60000, 180000, 300000};
    nextTryMs = millis() + gaps[tryCount < 3 ? tryCount : 3];
    tryCount++;
  }

  while (inTail != inHead) {
    Raw r = inbox[inTail];
    inTail = (inTail + 1) % INBOX_N;
    Serial.print("[ancs] event ");
    Serial.println((int)r.event);
    fetchAttributes(r);
    Serial.print("[ancs] app=");
    Serial.print(r.appId);
    Serial.print(" title=");
    Serial.println(r.title);
    processRaw(r);
    Serial.println("[ancs] processed");
  }
}
