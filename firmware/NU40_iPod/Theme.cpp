#include "Theme.h"
#include "Config.h"
#include "Gfx.h"
#include "Link.h"
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;

#define TH_FILE "/theme.cfg"

struct Theme { const char* name; uint16_t top, bottom; };
static const Theme THEMES[] = {
  {"밤하늘",     RGB565(16, 22, 50),  RGB565(74, 44, 108)},
  {"바다",       RGB565(14, 44, 78),  RGB565(6, 14, 34)},
  {"숲",         RGB565(16, 56, 46),  RGB565(6, 20, 18)},
  {"노을",       RGB565(96, 48, 64),  RGB565(40, 22, 64)},
  {"벚꽃",       RGB565(100, 60, 84), RGB565(52, 30, 56)},
  {"그라파이트", RGB565(44, 46, 54),  RGB565(10, 10, 14)},
  {"블랙",       RGB565(0, 0, 0),     RGB565(0, 0, 0)},
};
#define N_THEMES ((int)(sizeof(THEMES) / sizeof(THEMES[0])))

static int  cur = 0;
static bool configured = false;
static bool changed = false;

int         themeCount()          { return N_THEMES; }
const char* themeName(int i)      { return THEMES[constrain(i, 0, N_THEMES - 1)].name; }
uint16_t    themeTop(int i)       { return THEMES[constrain(i, 0, N_THEMES - 1)].top; }
uint16_t    themeBottom(int i)    { return THEMES[constrain(i, 0, N_THEMES - 1)].bottom; }
int         themeIndex()          { return cur; }
bool        themeTakeChanged()    { bool c = changed; changed = false; return c; }

void themeSet(int i) {
  cur = constrain(i, 0, N_THEMES - 1);
  bgSetGradient(THEMES[cur].top, THEMES[cur].bottom);
}

static void save() {
  InternalFS.remove(TH_FILE);
  File f(InternalFS);
  uint8_t b = (uint8_t)cur;
  if (f.open(TH_FILE, FILE_O_WRITE)) { f.write(&b, 1); f.close(); }
  configured = true;
}

void themeCommit() {
  save();
  linkSendf("TH %d", cur);
}

// "TH ?" -> we answer "TH <index>" (or "TH U" if never chosen); "TH <index>" -> the app picked one
static bool handler(const char* tag, char* args) {
  if (strcmp(tag, "TH") != 0) return false;
  if (args[0] == '?') {
    if (configured) linkSendf("TH %d", cur); else linkSendf("TH U");
  } else if (args[0] >= '0' && args[0] <= '9') {
    int i = atoi(args);
    if (i != cur) { themeSet(i); save(); changed = true; }
    else if (!configured) save();
  }
  return true;
}

void themeBegin() {
  InternalFS.begin();
  File f(InternalFS);
  if (f.open(TH_FILE, FILE_O_READ)) {
    uint8_t b = 0;
    if (f.read(&b, 1) == 1) { cur = b < N_THEMES ? b : 0; configured = true; }
    f.close();
  }
  themeSet(cur);
  linkAddHandler(handler);
}
