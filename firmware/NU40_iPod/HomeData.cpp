#include "HomeData.h"
#include "Link.h"
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;

#define HW_FILE "/hw.cfg"
static bool    changed = false;
static bool    maskConfigured = false;
static uint32_t lastAskMs = 0;
static uint8_t widgetMask = HW_PHONE;          // default: only the iPhone battery

uint8_t homeWidgets() { return widgetMask; }

static void saveMask() {
  InternalFS.remove(HW_FILE);
  File f(InternalFS);
  if (f.open(HW_FILE, FILE_O_WRITE)) { f.write(&widgetMask, 1); f.close(); }
  maskConfigured = true;
}

static void loadMask() {
  File f(InternalFS);
  if (f.open(HW_FILE, FILE_O_READ)) {
    uint8_t m = 0;
    if (f.read(&m, 1) == 1) { widgetMask = m & 7; maskConfigured = true; }
    f.close();
  }
}

void homeSetWidgets(uint8_t mask) {
  mask &= 7;
  if (mask == widgetMask) return;
  widgetMask = mask;
  saveMask();
  changed = true;
  lastAskMs = 0;
  linkSendf("HW %u", (unsigned)widgetMask);
}

static HomeWeather wx = {};
static HomeEvent   ev = {};
static HomePhone   ph = {};

const HomeWeather& homeWeather() { return wx; }
const HomeEvent&   homeEvent()   { return ev; }
const HomePhone&   homePhone()   { return ph; }
bool homeDataTakeChanged() { bool c = changed; changed = false; return c; }

static void copyUtf8(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && (((uint8_t)src[n]) & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

// WX <temp> <hi> <lo> <icon> US <desc> US <place>
// EV none | EV <when> US <title>
// PB <percent> <charging 0/1>
static bool handler(const char* tag, char* args) {
  if (strcmp(tag, "WX") == 0) {
    int t = 0, hi = 0, lo = 0, ic = 0, used = 0;
    if (sscanf(args, "%d %d %d %d%n", &t, &hi, &lo, &ic, &used) >= 4) {
      char* rest = args + used;
      char* d = strchr(rest, '\x1F');
      char* p = nullptr;
      if (d) { *d++ = '\0'; p = strchr(d, '\x1F'); if (p) *p++ = '\0'; }
      wx.temp = (int8_t)constrain(t, -99, 99);
      wx.hi = (int8_t)constrain(hi, -99, 99);
      wx.lo = (int8_t)constrain(lo, -99, 99);
      wx.icon = (uint8_t)constrain(ic, 0, 7);
      copyUtf8(wx.desc, d ? d : "", sizeof(wx.desc));
      copyUtf8(wx.place, p ? p : "", sizeof(wx.place));
      wx.valid = true;
      wx.err[0] = '\0';
      changed = true;
    }
    return true;
  }
  if (strcmp(tag, "EV") == 0) {
    ev.known = true;
    ev.err[0] = '\0';
    char* sep = strchr(args, '\x1F');
    if (!sep) {
      ev.any = false;
    } else {
      *sep++ = '\0';
      copyUtf8(ev.when, args, sizeof(ev.when));
      copyUtf8(ev.title, sep, sizeof(ev.title));
      ev.any = true;
    }
    changed = true;
    return true;
  }
  if (strcmp(tag, "WE") == 0) { copyUtf8(wx.err, args, sizeof(wx.err)); changed = true; return true; }   // weather problem
  if (strcmp(tag, "EE") == 0) { copyUtf8(ev.err, args, sizeof(ev.err)); changed = true; return true; }   // calendar problem
  if (strcmp(tag, "HW") == 0) {
    if (args[0] == '?') {
      if (maskConfigured) linkSendf("HW %u", (unsigned)widgetMask); else linkSendf("HW U");
    } else {
      uint8_t m = (uint8_t)(atoi(args) & 7);
      if (m != widgetMask || !maskConfigured) { widgetMask = m; saveMask(); changed = true; lastAskMs = 0; }
    }
    return true;
  }
  if (strcmp(tag, "PB") == 0) {
    int pct = 0, chg = 0;
    if (sscanf(args, "%d %d", &pct, &chg) >= 1) {
      ph.percent = (uint8_t)constrain(pct, 0, 100);
      ph.charging = chg != 0;
      ph.valid = true;
      changed = true;
    }
    return true;
  }
  return false;
}

void homeDataBegin() {
  InternalFS.begin();
  loadMask();
  linkAddHandler(handler);
}

// A widget that is switched on but has no data yet: ask the app (again) every 15 s.
void homePoll() {
  if (!linkReady()) return;
  const uint32_t now = millis();
  if (lastAskMs != 0 && now - lastAskMs < 15000) return;
  bool asked = false;
  if ((widgetMask & HW_WEATHER) && !wx.valid) { linkSendf("WX ?"); asked = true; }
  if ((widgetMask & HW_EVENT) && !ev.known)   { linkSendf("EV ?"); asked = true; }
  if (asked) lastAskMs = now ? now : 1;
}
