#include "NavUi.h"
#include "Link.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include <math.h>

#define NV_MAXP 20
#define NV_MAXR 5
#define NV_MAXS 14

struct NvPlace { char name[40]; char sub[34]; };
struct NvSeg   { uint8_t type; int16_t min; uint32_t rgb; char label[10]; char arr[8]; };
struct NvRoute { int16_t min; int32_t fare; uint8_t transfers; NvSeg seg[8]; uint8_t segN; char arr[24]; };
struct NvStep  { uint8_t type; char main[44]; char sub[48]; int16_t min; uint32_t rgb; char label[10]; char arr[24]; };

static NvPlace places[NV_MAXP];
static NvRoute routes[NV_MAXR];
static NvStep  steps[NV_MAXS];
static int  placeN = 0, routeN = 0, stepN = 0;
static int  status = -1;                       // 0 no key, 1 no location, 2 ready
static char destName[32];
static int  totalMin = 0;
static char live[44];
static int  liveStep = 0;
static char errText[84];
static uint32_t errAt = 0;
static bool placesLoading = false, routesLoading = false;
static uint32_t busyAt = 0;

// change counters (the handler may run between two redraws)
static uint32_t revPlaces = 0, revRoutes = 0, revSteps = 0, revLive = 0, revErr = 0, revStatus = 0, revArr = 0, revNote = 0;

static int split(char* s, char** f, int max) {
  int n = 0;
  f[n++] = s;
  for (; *s && n < max; s++) if (*s == 0x1F) { *s = 0; f[n++] = s + 1; }
  return n;
}

static void copyStr(char* dst, size_t cap, const char* s) {
  size_t n = strlen(s);
  if (n >= cap) { n = cap - 1; while (n > 0 && (((uint8_t)s[n]) & 0xC0) == 0x80) n--; }
  memcpy(dst, s, n);
  dst[n] = 0;
}

static bool handler(const char* tag, char* args) {
  if (tag[0] != 'N') return false;
  if (strcmp(tag, "NPS") == 0) { status = atoi(args); revStatus++; return true; }
  if (strcmp(tag, "NE") == 0) { copyStr(errText, sizeof(errText), args); errAt = millis(); revErr++; return true; }
  if (strcmp(tag, "NN") == 0) { copyStr(errText, sizeof(errText), args); errAt = millis(); revNote++; return true; }   // a note: no state change
  if (strcmp(tag, "NFB") == 0) { placeN = 0; placesLoading = true; return true; }
  if (strcmp(tag, "NFI") == 0) {
    char* f[3];
    const int n = split(args, f, 3);
    const int i = atoi(f[0]);
    if (n >= 2 && i >= 0 && i < NV_MAXP) {
      copyStr(places[i].name, sizeof(places[i].name), f[1]);
      copyStr(places[i].sub, sizeof(places[i].sub), n >= 3 ? f[2] : "");
      if (i + 1 > placeN) placeN = i + 1;
    }
    return true;
  }
  if (strcmp(tag, "NFE") == 0) { placesLoading = false; revPlaces++; return true; }
  if (strcmp(tag, "NRB") == 0) { routeN = 0; return true; }
  if (strcmp(tag, "NRI") == 0) {                    // idx min fare transfers (unused) segments arrival
    char* f[7];
    const int n = split(args, f, 7);
    const int i = atoi(f[0]);
    if (n >= 6 && i >= 0 && i < NV_MAXR) {
      routes[i].min = atoi(f[1]);
      routes[i].fare = atol(f[2]);
      routes[i].transfers = (uint8_t)atoi(f[3]);
      routes[i].segN = 0;
      char* p = f[5];                               // "type,min,RRGGBB,label;..."
      while (*p && routes[i].segN < 8) {
        char* end = strchr(p, ';');
        if (end) *end = 0;
        char* c1 = strchr(p, ',');
        char* c2 = c1 ? strchr(c1 + 1, ',') : nullptr;
        char* c3 = c2 ? strchr(c2 + 1, ',') : nullptr;
        char* c4 = c3 ? strchr(c3 + 1, ',') : nullptr;
        if (c3) {
          *c1 = *c2 = *c3 = 0;
          if (c4) *c4 = 0;
          NvSeg& sg = routes[i].seg[routes[i].segN++];
          sg.type = (uint8_t)atoi(p);
          sg.min = (int16_t)max(atoi(c1 + 1), 1);
          sg.rgb = strtoul(c2 + 1, nullptr, 16);
          copyStr(sg.label, sizeof(sg.label), c3 + 1);
          copyStr(sg.arr, sizeof(sg.arr), c4 ? c4 + 1 : "");
        }
        if (!end) break;
        p = end + 1;
      }
      copyStr(routes[i].arr, sizeof(routes[i].arr), n >= 7 ? f[6] : "");
      if (i + 1 > routeN) routeN = i + 1;
    }
    return true;
  }
  if (strcmp(tag, "NRE") == 0) { routesLoading = false; revRoutes++; return true; }
  if (strcmp(tag, "NTB") == 0) {
    char* f[3];
    const int n = split(args, f, 3);
    stepN = 0;
    liveStep = 0;
    live[0] = 0;
    copyStr(destName, sizeof(destName), n >= 2 ? f[1] : "");
    totalMin = n >= 3 ? atoi(f[2]) : 0;
    return true;
  }
  if (strcmp(tag, "NTI") == 0) {
    char* f[7];
    const int n = split(args, f, 7);
    const int i = atoi(f[0]);
    if (n >= 5 && i >= 0 && i < NV_MAXS) {
      steps[i].type = (uint8_t)atoi(f[1]);
      copyStr(steps[i].main, sizeof(steps[i].main), f[2]);
      copyStr(steps[i].sub, sizeof(steps[i].sub), f[3]);
      steps[i].min = atoi(f[4]);
      steps[i].rgb = n >= 6 ? strtoul(f[5], nullptr, 16) : 0x8E8E93;
      copyStr(steps[i].label, sizeof(steps[i].label), n >= 7 ? f[6] : "");
      steps[i].arr[0] = 0;
      if (i + 1 > stepN) stepN = i + 1;
    }
    return true;
  }
  if (strcmp(tag, "NA") == 0) {                      // NA <step> <text>: real-time arrival of the vehicle for that step
    char* f[2];
    const int n = split(args, f, 2);
    const int i = atoi(f[0]);
    if (i < 0) { for (int k = 0; k < stepN; k++) steps[k].arr[0] = 0; }
    else if (i < stepN) copyStr(steps[i].arr, sizeof(steps[i].arr), n >= 2 ? f[1] : "");
    revArr++;
    return true;
  }
  if (strcmp(tag, "NTE") == 0) { revSteps++; return true; }
  if (strcmp(tag, "NC") == 0) {
    char* f[2];
    const int n = split(args, f, 2);
    liveStep = constrain(atoi(f[0]), 0, max(stepN - 1, 0));
    copyStr(live, sizeof(live), n >= 2 ? f[1] : "");
    revLive++;
    return true;
  }
  return false;
}

void navBegin() { linkAddHandler(handler); }

// ------------------------------------------------------------------ UI
enum NState : uint8_t { N_LIST, N_BUSY, N_ROUTES, N_STEPS };
static NState st = N_LIST;
static int placeSel = 0, placeTop = 0;
static int routeSel = 0;
static int stepSel = 0, stepTop = 0;
static uint32_t seenPlaces = 0, seenRoutes = 0, seenSteps = 0, seenLive = 0, seenErr = 0, seenStatus = 0, seenArr = 0, seenNote = 0;
static uint32_t askAt = 0;
static int lastLiveStep = -1;
static uint32_t manualUntil = 0;

#define LY 54
#define LH 28
#define LROWS 6
#define SY 54            // step rows
#define SH 42
#define SROWS 4

static void rowBg(int y, int h, bool sel) {
  bgFill(6, y, SCREEN_W - 12, h - 1);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, h - 2, 8, C_SEL);
}

// ---- shared pieces
static uint16_t c565(uint32_t rgb) { return RGB565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
static uint16_t onColor(uint32_t rgb) {                       // readable text color on a badge
  const int lum = (((rgb >> 16) & 0xFF) * 299 + ((rgb >> 8) & 0xFF) * 587 + (rgb & 0xFF) * 114) / 1000;
  return lum > 150 ? C_BLACK : C_WHITE;
}
#define C_CARD RGB565(30, 30, 38)

// rounded badge; returns its width
static int pill(int x, int y, const char* text, uint32_t rgb, int h = 20) {
  const int w = textWidth(text, FONT_KO) + 12;
  tft.fillRoundRect(x, y, w, h, h / 2, c565(rgb));
  textDraw(x + 6, y + h - 4, text, onColor(rgb), FONT_KO);
  return w;
}

// Transport icons. Big: 22 x 22 badge (timeline). Mini: about 12 x 12 glyph (inside the route bar).
static void iconBus(int x, int y, uint16_t fg, uint16_t bg) {       // x,y = top-left of a 20 x 20 area
  tft.fillRoundRect(x + 3, y + 3, 14, 12, 3, fg);
  tft.fillRect(x + 5, y + 5, 10, 4, bg);
  tft.fillRect(x + 9, y + 5, 2, 4, fg);
  tft.fillCircle(x + 6, y + 17, 2, fg);
  tft.fillCircle(x + 14, y + 17, 2, fg);
  tft.fillRect(x + 5, y + 11, 2, 2, bg);
  tft.fillRect(x + 13, y + 11, 2, 2, bg);
}
static void iconTrain(int x, int y, uint16_t fg, uint16_t bg) {
  tft.fillRoundRect(x + 4, y + 2, 12, 13, 4, fg);
  tft.fillRect(x + 6, y + 5, 8, 4, bg);
  tft.fillCircle(x + 7, y + 12, 1, bg);
  tft.fillCircle(x + 13, y + 12, 1, bg);
  tft.drawLine(x + 6, y + 15, x + 4, y + 19, fg);
  tft.drawLine(x + 7, y + 15, x + 5, y + 19, fg);
  tft.drawLine(x + 14, y + 15, x + 16, y + 19, fg);
  tft.drawLine(x + 13, y + 15, x + 15, y + 19, fg);
}
static void iconWalk(int x, int y, uint16_t fg) {
  tft.fillCircle(x + 11, y + 3, 2, fg);
  for (int d = 0; d < 2; d++) {
    tft.drawLine(x + 10 + d, y + 6, x + 9 + d, y + 12, fg);       // body
    tft.drawLine(x + 9 + d, y + 12, x + 6 + d, y + 18, fg);       // legs
    tft.drawLine(x + 9 + d, y + 12, x + 13 + d, y + 18, fg);
    tft.drawLine(x + 10 + d, y + 8, x + 6 + d, y + 11, fg);       // arms
    tft.drawLine(x + 10 + d, y + 8, x + 14 + d, y + 10, fg);
  }
}
static void iconFlag(int x, int y, uint16_t fg) {
  tft.fillRect(x + 5, y + 2, 2, 16, fg);
  tft.fillTriangle(x + 7, y + 3, x + 16, y + 6, x + 7, y + 10, fg);
}
// mini versions: x,y = top-left of a 12 x 12 area
static void miniBus(int x, int y, uint16_t fg, uint16_t bg) {
  tft.fillRoundRect(x + 1, y + 1, 10, 8, 2, fg);
  tft.fillRect(x + 2, y + 3, 8, 3, bg);
  tft.fillCircle(x + 3, y + 10, 1, fg);
  tft.fillCircle(x + 8, y + 10, 1, fg);
}
static void miniTrain(int x, int y, uint16_t fg, uint16_t bg) {
  tft.fillRoundRect(x + 2, y, 8, 9, 2, fg);
  tft.fillRect(x + 3, y + 2, 6, 3, bg);
  tft.drawLine(x + 3, y + 9, x + 1, y + 11, fg);
  tft.drawLine(x + 8, y + 9, x + 10, y + 11, fg);
}
static void miniWalk(int x, int y, uint16_t fg) {
  tft.fillCircle(x + 6, y + 1, 1, fg);
  tft.drawLine(x + 6, y + 3, x + 5, y + 7, fg);
  tft.drawLine(x + 5, y + 7, x + 3, y + 11, fg);
  tft.drawLine(x + 5, y + 7, x + 8, y + 11, fg);
  tft.drawLine(x + 3, y + 5, x + 8, y + 4, fg);
}

static void drawStar(int cx, int cy, uint16_t col) {          // five-point star: ten triangles around the center
  float px[10], py[10];
  for (int i = 0; i < 10; i++) {
    const float a = -1.5708f + i * 0.62832f;                     // -90 deg, then every 36 deg
    const float r = (i % 2 == 0) ? 7.5f : 3.2f;
    px[i] = cx + r * cosf(a);
    py[i] = cy + r * sinf(a) + 0.5f;
  }
  for (int i = 0; i < 10; i++) {
    const int j = (i + 1) % 10;
    tft.fillTriangle(cx, cy, (int)(px[i] + 0.5f), (int)(py[i] + 0.5f), (int)(px[j] + 0.5f), (int)(py[j] + 0.5f), col);
  }
}

static void drawPin(int x, int y, uint16_t col) {             // map pin, 12 px wide
  tft.fillCircle(x + 6, y + 5, 5, col);
  tft.fillTriangle(x + 1, y + 7, x + 11, y + 7, x + 6, y + 15, col);
  tft.fillCircle(x + 6, y + 5, 2, C_BLACK);
}

static void drawHeader(const char* text) {                    // "pin + title" under the status bar
  bgFill(0, 30, SCREEN_W, 22);
  drawPin(12, 33, C_GREEN);
  char fit[56];
  textFit(text, SCREEN_W - 40, FONT_KO, fit, sizeof(fit));
  textDraw(30, 47, fit, C_TEXT, FONT_KO);
}

static void drawFooter(const char* msg, uint16_t col) {
  bgFill(0, 222, SCREEN_W, 18);
  textCenter(SCREEN_W / 2, 236, msg, col, FONT_KO);
}

static void drawLiveBar(const char* msg) {                    // green capsule with the live line
  bgFill(0, 220, SCREEN_W, 20);
  tft.fillRoundRect(10, 221, SCREEN_W - 20, 19, 9, C_GREEN);
  textCenter(SCREEN_W / 2, 236, msg, C_BLACK, FONT_KO);
}

static void drawBaseFooter();
static void drawNoteFooter() {                                // two short lines above the bottom edge, for a few seconds
  if (st == N_BUSY || st == N_LIST) { drawBaseFooter(); return; }
  char w[2][64];
  const int n = textWrap(errText, SCREEN_W - 24, FONT_KO, &w[0][0], 64, 2);
  bgFill(0, 202, SCREEN_W, 38);
  tft.fillRoundRect(8, 203, SCREEN_W - 16, 36, 10, C_CARD);
  for (int i = 0; i < n; i++) textCenter(SCREEN_W / 2, 219 + i * 17, w[i], C_YELLOW, FONT_KO);
}

static void drawBaseFooter() {
  if (errAt && errAt != 1 && millis() - errAt < 6000) { drawFooter(errText, C_YELLOW); return; }
  switch (st) {
    case N_LIST:
      if (status == 0) drawFooter("폰 앱 > 길찾기에서 ODsay 키를 넣어 주세요", C_YELLOW);
      else if (status == 1) drawFooter("폰의 위치 권한을 허용해 주세요", C_YELLOW);
      else if (status < 0) drawFooter("폰과 연결 중...", C_YELLOW);
      else drawFooter("OK 길찾기   왼쪽 메뉴", C_FAINT);
      break;
    case N_BUSY: drawFooter("왼쪽 취소", C_FAINT); break;
    case N_ROUTES: drawFooter("OK 안내 시작   왼쪽 뒤로", C_FAINT); break;
    case N_STEPS:
      if (live[0]) drawLiveBar(live);
      else drawFooter("위아래로 넘겨 보기   왼쪽 종료", C_FAINT);
      break;
  }
}

// ---- destinations
static void drawPlaceRow(int r) {
  const int pos = placeTop + r;
  const int y = LY + r * LH;
  if (pos >= placeN) { bgFill(6, y, SCREEN_W - 12, LH - 1); return; }
  rowBg(y, LH, pos == placeSel);
  const bool fav = places[pos].sub[0] == (char)0xE2;       // starts with the star glyph (UTF-8 E2 98 85)
  if (fav) { tft.fillCircle(24, y + 13, 10, C_YELLOW); drawStar(24, y + 13, C_BLACK); }
  else {
    tft.fillCircle(24, y + 13, 10, C_TRACK);
    tft.drawCircle(24, y + 13, 5, C_TEXT);
    tft.drawLine(24, y + 13, 24, y + 10, C_TEXT);
    tft.drawLine(24, y + 13, 27, y + 13, C_TEXT);
  }
  char fit[48];
  textFit(places[pos].name, SCREEN_W - 44 - 100, FONT_KO, fit, sizeof(fit));
  textDraw(42, y + 19, fit, C_TEXT, FONT_KO);
  char sf[40];
  textFit(fav ? places[pos].sub + 4 : places[pos].sub, 92, FONT_KO, sf, sizeof(sf));
  textRight(SCREEN_W - 16, y + 19, sf, C_FAINT, FONT_KO);
}

static void drawList() {
  st = N_LIST;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  drawHeader("어디로 갈까요?");
  if (placesLoading && placeN == 0) textCenter(SCREEN_W / 2, 130, "불러오는 중...", C_SUBTEXT, FONT_KO);
  else if (placeN == 0) {
    textCenter(SCREEN_W / 2, 118, "즐겨찾기가 없어요", C_SUBTEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 146, "폰 앱 > 길찾기에서 장소를", C_FAINT, FONT_KO);
    textCenter(SCREEN_W / 2, 166, "검색해서 별을 눌러 추가해 주세요", C_FAINT, FONT_KO);
  } else for (int r = 0; r < LROWS; r++) drawPlaceRow(r);
  drawBaseFooter();
}

static void moveList(int d) {
  if (placeN == 0) return;
  const int old = placeSel, oldTop = placeTop;
  placeSel = (placeSel + d + placeN) % placeN;
  if (placeSel < placeTop) placeTop = placeSel;
  if (placeSel >= placeTop + LROWS) placeTop = placeSel - LROWS + 1;
  if (placeSel == 0) placeTop = 0;
  if (placeTop != oldTop) { for (int r = 0; r < LROWS; r++) drawPlaceRow(r); }
  else { drawPlaceRow(old - placeTop); drawPlaceRow(placeSel - placeTop); }
}

// ---- busy
static void drawBusy() {
  st = N_BUSY;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  textCenter(SCREEN_W / 2, 112, places[placeSel].name, C_TEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 146, "경로를 찾는 중...", C_SUBTEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 170, "현재 위치에서 출발해요", C_FAINT, FONT_KO);
  drawBaseFooter();
}

// ---- routes: one card per route with the colored trip bar (two cards per screen)
#define RH 76
#define RY 56
#define RVIS 2
static int routeTop = 0;

static void drawBar(int x, int y, int w, int h, const NvRoute& r, int arrBase) {
  int total = 0;
  for (int k = 0; k < r.segN; k++) total += r.seg[k].min;
  if (total <= 0) return;
  const int gap = 3;
  int widths[8];
  int minW[8];
  int free = w - gap * (r.segN - 1), used = 0;
  for (int k = 0; k < r.segN; k++) {
    minW[k] = r.seg[k].type == 0 ? 24 : 38;
    widths[k] = max(minW[k], free * r.seg[k].min / total);
    used += widths[k];
  }
  for (int guard = 0; used > free && guard < 8; guard++) {         // shrink the roomy ones until everything fits
    int room = 0;
    for (int k = 0; k < r.segN; k++) room += widths[k] - minW[k];
    if (room <= 0) break;
    const int over = min(used - free, room);
    for (int k = 0; k < r.segN; k++) { const int cut = over * (widths[k] - minW[k]) / room; widths[k] -= cut; used -= cut; }
  }
  int cx = x, lastEnd = x - 100;
  for (int k = 0; k < r.segN; k++) {
    const NvSeg& sg = r.seg[k];
    const int sw = widths[k];
    const int cy = y + (h - 12) / 2;                             // top of a 12 px icon
    if (sg.type == 0) {                                         // walking: gray capsule with a walker
      tft.fillRoundRect(cx, y, sw, h, h / 2, C_TRACK);
      miniWalk(cx + sw / 2 - 6, cy, C_TEXT);
    } else {
      const uint32_t rgb = sg.rgb;
      const uint16_t fg = onColor(rgb), bg = c565(rgb);
      tft.fillRoundRect(cx, y, sw, h, h / 2, bg);
      const char* lab = sg.label;
      char shortLab[10];
      int lw = textWidth(lab, FONT_KO);
      if (lw + 12 + 3 + 10 > sw) {                              // "2호선" -> "2"
        const char* hs = strstr(lab, "\xED\x98\xB8");        // 호
        if (hs) { size_t n = min((size_t)(hs - lab), sizeof(shortLab) - 1); memcpy(shortLab, lab, n); shortLab[n] = 0; lab = shortLab; lw = textWidth(lab, FONT_KO); }
      }
      const bool both = lw + 12 + 3 + 10 <= sw;
      const int contentW = both ? 12 + 3 + lw : 12;
      const int ix = cx + (sw - contentW) / 2;
      if (sg.type == 1) miniTrain(ix, cy, fg, bg); else miniBus(ix, cy, fg, bg);
      if (both) textDraw(ix + 15, y + h / 2 + 5, lab, fg, FONT_KO);
    }
    if (sg.type != 0 && sg.arr[0]) {                            // real-time arrival under this part, never closer than 8 px to the previous one
      const int aw = textWidth(sg.arr, FONT_KO);
      int ax = cx + (sw - aw) / 2;
      ax = max(ax, lastEnd + 8);
      ax = min(ax, x + w - aw);
      textDraw(ax, arrBase, sg.arr, sg.arr[0] == (char)0xEA ? C_YELLOW : C_GREEN, FONT_KO);   // "곧" in yellow
      lastEnd = ax + aw;
    }
    cx += sw + gap;
  }
}

static void drawRouteRow(int i) {
  if (i < routeTop || i >= routeTop + RVIS) return;
  const int y = RY + (i - routeTop) * RH;
  if (i >= routeN) { bgFill(6, y, SCREEN_W - 12, RH - 1); return; }
  const NvRoute& r = routes[i];
  const bool sel = i == routeSel;
  bgFill(6, y, SCREEN_W - 12, RH - 1);
  tft.fillRoundRect(8, y, SCREEN_W - 16, RH - 4, 12, sel ? C_SEL : C_CARD);
  if (sel) { tft.drawRoundRect(8, y, SCREEN_W - 16, RH - 4, 12, C_GREEN); tft.drawRoundRect(9, y + 1, SCREEN_W - 18, RH - 6, 11, C_GREEN); }
  char num[8];
  snprintf(num, sizeof(num), "%d", r.min);
  int x = 20 + textDraw(20, y + 27, num, C_TEXT, FONT_BOLD_BIG);
  textDraw(x + 3, y + 27, "분", C_SUBTEXT, FONT_KO);
  char mid[40];
  if (r.fare > 0) snprintf(mid, sizeof(mid), "환승 %d · %ld원", r.transfers, (long)r.fare);
  else snprintf(mid, sizeof(mid), "환승 %d", r.transfers);
  textRight(SCREEN_W - 22, y + 25, mid, C_SUBTEXT, FONT_KO);
  drawBar(20, y + 35, SCREEN_W - 40, 20, r, y + 69);
}

static void drawRouteMore() {                                   // small arrows when more cards are above / below
  bgFill(SCREEN_W - 18, 36, 14, 14);
  bgFill(SCREEN_W - 18, 207, 14, 12);
  if (routeTop > 0) tft.fillTriangle(SCREEN_W - 11, 38, SCREEN_W - 16, 46, SCREEN_W - 6, 46, C_SUBTEXT);
  if (routeTop + RVIS < routeN) tft.fillTriangle(SCREEN_W - 11, 217, SCREEN_W - 16, 209, SCREEN_W - 6, 209, C_SUBTEXT);
}

static void drawRoutes() {
  st = N_ROUTES;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  char t[48];
  snprintf(t, sizeof(t), "%s", places[placeSel].name);
  drawHeader(t);
  routeTop = constrain(routeSel - RVIS + 1, 0, max(routeN - RVIS, 0)) <= routeTop ? routeTop : constrain(routeSel - RVIS + 1, 0, max(routeN - RVIS, 0));
  if (routeSel < routeTop) routeTop = routeSel;
  if (routeN == 0) textCenter(SCREEN_W / 2, 130, "경로가 없어요", C_SUBTEXT, FONT_KO);
  else { for (int i = routeTop; i < min(routeN, routeTop + RVIS); i++) drawRouteRow(i); drawRouteMore(); }
  drawBaseFooter();
}

static void moveRoute(int d) {
  if (routeN == 0) return;
  const int o = routeSel;
  routeSel = constrain(routeSel + d, 0, routeN - 1);
  if (o == routeSel) return;
  const int oldTop = routeTop;
  if (routeSel < routeTop) routeTop = routeSel;
  if (routeSel >= routeTop + RVIS) routeTop = routeSel - RVIS + 1;
  if (routeTop != oldTop) { for (int i = routeTop; i < routeTop + RVIS; i++) drawRouteRow(i); drawRouteMore(); }
  else { drawRouteRow(o); drawRouteRow(routeSel); }
}

// ---- steps: a timeline with line badges
static void drawStepIcon(const NvStep& s, int y, bool cur, bool past) {
  const int ix = 12, iy = y + 1;                                 // 22 x 22 badge, rail runs through its middle (x = 23)
  const uint16_t col = past ? C_FAINT : c565(s.rgb);
  if (s.type == 0) {                                             // walking: round gray badge with a walker
    tft.fillRoundRect(ix, iy, 22, 22, 11, past ? C_TRACK : RGB565(88, 88, 94));
    iconWalk(ix + 1, iy + 1, past ? C_FAINT : C_TEXT);
  } else if (s.type == 3) {
    tft.fillRoundRect(ix, iy, 22, 22, 11, C_GREEN);
    iconFlag(ix + 1, iy + 1, C_BLACK);
  } else {
    tft.fillRoundRect(ix, iy, 22, 22, 7, col);
    const uint16_t fg = past ? C_BLACK : onColor(s.rgb);
    if (s.type == 1) iconTrain(ix + 1, iy + 1, fg, col); else iconBus(ix + 1, iy + 1, fg, col);
  }
  if (cur) { tft.drawRoundRect(ix - 2, iy - 2, 26, 26, s.type == 1 || s.type == 2 ? 9 : 13, C_WHITE); }
}

static void drawStepRow(int r) {
  const int pos = stepTop + r;
  const int y = SY + r * SH;
  if (pos >= stepN) { bgFill(6, y, SCREEN_W - 12, SH - 1); return; }
  const NvStep& s = steps[pos];
  const bool cur = pos == liveStep, sel = pos == stepSel, past = pos < liveStep;
  bgFill(6, y, SCREEN_W - 12, SH - 1);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, SH - 2, 10, C_SEL);
  // rail behind the icons (dotted for walking, solid colored for a ride)
  if (pos < stepN - 1) {
    if (s.type == 0) { for (int d = y + 22; d < y + SH; d += 6) tft.fillRect(22, d, 3, 3, past ? C_FAINT : C_SUBTEXT); }
    else tft.fillRect(21, y + 22, 5, SH - 22, past ? C_FAINT : c565(s.rgb));
  }
  if (pos > 0) {
    const NvStep& pv = steps[pos - 1];
    const bool pp = pos - 1 < liveStep;
    if (pv.type == 0) { for (int d = y; d < y + 2; d += 6) tft.fillRect(22, d, 3, 3, pp ? C_FAINT : C_SUBTEXT); }
    else tft.fillRect(21, y, 5, 3, pp ? C_FAINT : c565(pv.rgb));
  }
  drawStepIcon(s, y, cur, past);
  // line badge + station, vehicle arrival on the right
  int x = 42;
  if (s.type != 3 && s.label[0]) x += pill(x, y + 1, s.label, past ? 0x636366 : s.rgb) + 6;
  char fit[56];
  const int arrW = s.arr[0] ? textWidth(s.arr, FONT_KO) + 12 + 8 : 0;
  textFit(s.main, SCREEN_W - 14 - x - arrW, FONT_KO, fit, sizeof(fit));
  textDraw(x, y + 17, fit, past ? C_FAINT : C_TEXT, FONT_KO);
  if (s.arr[0]) pill(SCREEN_W - 14 - (arrW - 8), y + 1, s.arr, past ? 0x636366 : (s.arr[0] == (char)0xEA ? 0xFFD60A : 0x30D158));
  textFit(s.sub, SCREEN_W - 56, FONT_KO, fit, sizeof(fit));
  textDraw(42, y + 37, fit, past ? C_FAINT : C_SUBTEXT, FONT_KO);
}

static void drawStepHeader() {
  char t[56];
  snprintf(t, sizeof(t), "%s · %d분", destName, totalMin);
  drawHeader(t);
}

static void scrollToLive() {
  if (liveStep < stepTop) stepTop = liveStep;
  if (liveStep >= stepTop + SROWS) stepTop = liveStep - SROWS + 1;
  stepSel = liveStep;
}

static void drawSteps() {
  st = N_STEPS;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  drawStepHeader();
  scrollToLive();
  for (int r = 0; r < SROWS; r++) drawStepRow(r);
  drawBaseFooter();
}

static void moveSteps(int d) {
  if (stepN == 0) return;
  manualUntil = millis() + 20000;                           // reading ahead: do not jump back right away
  const int old = stepSel, oldTop = stepTop;
  stepSel = constrain(stepSel + d, 0, stepN - 1);
  if (stepSel < stepTop) stepTop = stepSel;
  if (stepSel >= stepTop + SROWS) stepTop = stepSel - SROWS + 1;
  if (stepTop != oldTop) { for (int r = 0; r < SROWS; r++) drawStepRow(r); }
  else if (old != stepSel) { drawStepRow(old - stepTop); drawStepRow(stepSel - stepTop); }
}

// ------------------------------------------------------------------ entry points
void navUiEnter() {
  placeSel = placeTop = 0;
  errAt = 0;
  seenPlaces = revPlaces; seenRoutes = revRoutes; seenSteps = revSteps; seenLive = revLive; seenErr = revErr; seenStatus = revStatus; seenArr = revArr; seenNote = revNote;
  placeN = placeN;                               // keep what we know; the phone refreshes it below
  if (linkReady()) { placesLoading = true; linkSendf("NH"); }
  askAt = millis();
  drawList();
}

void navUiRedraw() {
  switch (st) {
    case N_LIST: drawList(); break;
    case N_BUSY: drawBusy(); break;
    case N_ROUTES: drawRoutes(); break;
    case N_STEPS: drawSteps(); break;
  }
}

void navUiLeave() {
  if (st == N_STEPS || st == N_BUSY || st == N_ROUTES) linkSendf("NX");
  st = N_LIST;
}

bool navUiEvent(InputEvent e) {
  switch (st) {
    case N_LIST:
      if (e == EV_LEFT) return true;
      if (e == EV_DOWN) moveList(+1);
      else if (e == EV_UP) moveList(-1);
      else if ((e == EV_OK || e == EV_RIGHT) && placeN > 0) {
        if (status != 2) { drawBaseFooter(); if (linkReady()) linkSendf("NH"); return false; }
        routeN = 0;
        routesLoading = true;
        busyAt = millis();
        errAt = 0;
        linkSendf("NG %d", placeSel);
        drawBusy();
      }
      break;
    case N_BUSY:
      if (e == EV_LEFT || e == EV_UP) { routesLoading = false; linkSendf("NX"); drawList(); }
      break;
    case N_ROUTES:
      if (e == EV_LEFT) { linkSendf("NX"); drawList(); }
      else if (e == EV_DOWN) moveRoute(+1);
      else if (e == EV_UP) moveRoute(-1);
      else if ((e == EV_OK || e == EV_RIGHT) && routeN > 0) {
        stepN = 0; live[0] = 0; liveStep = 0; stepSel = stepTop = 0;
        linkSendf("NR %d", routeSel);
        drawSteps();
        drawFooter("안내를 시작해요...", C_SUBTEXT);
      }
      break;
    case N_STEPS:
      if (e == EV_LEFT) { linkSendf("NX"); drawRoutes(); }
      else if (e == EV_DOWN) moveSteps(+1);
      else if (e == EV_UP) moveSteps(-1);
      else if (e == EV_OK) { manualUntil = 0; scrollToLive(); for (int r = 0; r < SROWS; r++) drawStepRow(r); }
      break;
  }
  return false;
}

void navUiEncoder(int delta) {
  const int d = delta > 0 ? +1 : -1;
  if (st == N_LIST) moveList(d);
  else if (st == N_STEPS) moveSteps(d);
  else if (st == N_ROUTES) moveRoute(d);
}

void navUiUpdate() {
  if (revStatus != seenStatus) { seenStatus = revStatus; if (st == N_LIST) drawBaseFooter(); }
  if (revPlaces != seenPlaces) {
    seenPlaces = revPlaces;
    if (placeSel >= placeN) placeSel = max(placeN - 1, 0);
    if (st == N_LIST) drawList();
  }
  if (revNote != seenNote) { seenNote = revNote; drawNoteFooter(); }
  if (revErr != seenErr) {
    seenErr = revErr;
    if (st == N_BUSY) { routesLoading = false; drawList(); }
    else drawBaseFooter();
  }
  if (revRoutes != seenRoutes) {
    seenRoutes = revRoutes;
    if (st == N_BUSY) {
      if (routeN > 0) { routeSel = 0; routeTop = 0; drawRoutes(); }
      else if (!(errAt && millis() - errAt < 6000)) { drawList(); }
    }
  }
  if (revSteps != seenSteps) {
    seenSteps = revSteps;
    if (st == N_STEPS) drawSteps();
  }
  if (revArr != seenArr) {
    seenArr = revArr;
    if (st == N_STEPS) for (int r = 0; r < SROWS; r++) drawStepRow(r);
  }
  if (revLive != seenLive) {
    seenLive = revLive;
    if (st == N_STEPS) {
      const bool moved = liveStep != lastLiveStep;
      lastLiveStep = liveStep;
      if (moved && (int32_t)(millis() - manualUntil) >= 0) { scrollToLive(); for (int r = 0; r < SROWS; r++) drawStepRow(r); }
      else if (moved) { for (int r = 0; r < SROWS; r++) drawStepRow(r); }
      drawBaseFooter();
    }
  }
  if (st == N_BUSY && routesLoading && millis() - busyAt > 30000) {
    routesLoading = false;
    copyStr(errText, sizeof(errText), "응답이 없어요. 폰 앱과 인터넷을 확인해 주세요");
    errAt = millis();
    drawList();
  }
  if (errAt && millis() - errAt >= 6000 && errAt != 1) {
    errAt = 1;
    if (st == N_STEPS) { for (int r = 0; r < SROWS; r++) drawStepRow(r); drawBaseFooter(); }
    else if (st == N_ROUTES) { bgFill(0, 200, SCREEN_W, 40); for (int i = routeTop; i < routeTop + RVIS; i++) drawRouteRow(i); drawRouteMore(); drawBaseFooter(); }
    else if (st != N_BUSY) drawBaseFooter();
  }
  if (st == N_LIST && status < 0 && linkReady() && millis() - askAt > 3000) { askAt = millis(); linkSendf("NH"); }
}
