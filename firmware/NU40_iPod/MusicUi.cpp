#include "MusicUi.h"
#include "Media.h"
#include "Spotify.h"
#include "Hid.h"
#include "Link.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include <math.h>

#define CV_X 16
#define CV_Y 32
#define CV_S 104
#define TX_X 132
#define TX_W 176
#define BAR_Y 152
#define TIME_BASE 178
#define CTL_Y 193

static uint32_t shownTrack = 0, shownRev = 0, nextSecMs = 0, nextEqMs = 0, volUntil = 0;
static uint8_t shownState = 255, shownShuffle = 255;
static int shownSec = -1;
static bool shownActive = false, shownSpotify = false;
static bool apple = false;
void musicUiSource(bool a) { apple = a; spSource(a); }
static bool ready() { return apple || spStatus() == SP_READY; }   // Apple Music needs no login

// What is playing: the Spotify answer from the phone while it is fresh, otherwise the iPhone's media service.
static const MediaInfo& cur() { return spNowFresh() ? spNow() : mediaInfo(); }
static float posOf(const MediaInfo& m) {
  float p = m.elapsed;
  if (m.state == 1) p += (millis() - m.elapsedAtMs) / 1000.0f * (m.rate > 0 ? m.rate : 1.0f);
  if (p < 0) p = 0;
  if (m.duration > 0 && p > m.duration) p = m.duration;
  return p;
}
static bool useSpotify() { return ready() && spNowFresh(); }      // the phone app drives the chosen player
static uint32_t volSeenAt = 0;
static void showVolume();
static void sendCmd(MediaCmd c) {
  if (c == MC_VOL_UP || c == MC_VOL_DOWN) {                     // volume: iPhone media keys (works for every app)
    volStep(c == MC_VOL_UP ? +1 : -1);
    showVolume();
    return;
  }
  if (useSpotify()) {
    static const char* const N[] = {"toggle", "toggle", "toggle", "next", "prev", "", "", "", "shuffle"};
    if (c <= MC_SHUFFLE && N[c][0]) spCommand(N[c]);
    return;
  }
  switch (c) {                                                    // any other app: media keys
    case MC_TOGGLE: case MC_PLAY: case MC_PAUSE: hidKey(HK_PLAYPAUSE); break;
    case MC_NEXT: hidKey(HK_NEXT); break;
    case MC_PREV: hidKey(HK_PREV); break;
    default: break;
  }
}

static uint32_t trackKey(const MediaInfo& m) {
  uint32_t h = 2166136261u;
  for (const char* s = m.title; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
  for (const char* s = m.artist; *s; s++) h = (h ^ (uint8_t)*s) * 16777619u;
  return h ^ (uint32_t)m.duration;
}

static uint16_t hsv565(float h, float s, float v) {
  const float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2) - 1)), m = v - c;
  float r = 0, g = 0, b = 0;
  if (h < 60) { r = c; g = x; } else if (h < 120) { r = x; g = c; } else if (h < 180) { g = c; b = x; }
  else if (h < 240) { g = x; b = c; } else if (h < 300) { r = x; b = c; } else { r = c; b = x; }
  return RGB565((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}

static uint16_t coverColor(const MediaInfo& m) { return hsv565((float)(trackKey(m) % 360), 0.55f, 0.62f); }

// Pick a font that has the glyphs of this string.
static const uint8_t* fontFor(const char* s) {
  bool kana = false, cjk = false, hangul = false, ext = false;
  for (const uint8_t* p = (const uint8_t*)s; *p;) {
    uint32_t cp; int n;
    if (*p < 0x80) { cp = *p; n = 1; }
    else if ((*p & 0xE0) == 0xC0 && p[1]) { cp = ((*p & 0x1F) << 6) | (p[1] & 0x3F); n = 2; }
    else if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) { cp = ((*p & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); n = 3; }
    else { cp = 0; n = 1; if ((*p & 0xF8) == 0xF0) { n = 4; for (int i = 1; i < 4 && p[i]; i++) {} } }
    p += n;
    if (cp >= 0x3040 && cp <= 0x30FF) kana = true;
    else if (cp >= 0xAC00 && cp <= 0xD7AF) hangul = true;
    else if (cp >= 0x4E00 && cp <= 0x9FFF) cjk = true;
    else if (cp >= 0xC0 && cp < 0x250) ext = true;
  }
  if (hangul) return FONT_KO;
  if (kana) return FONT_JA;
  if (cjk) return FONT_ZH;
  if (ext) return FONT_EXT;
  return FONT_KO;
}

static void fmtTime(int sec, char* out, size_t n) { snprintf(out, n, "%d:%02d", sec / 60, sec % 60); }

// ---------------------------------------------------------------- pieces
static uint32_t shownCoverRev = 0xFFFFFFFF;
static void drawCover() {
  const MediaInfo& m = cur();
  if (spNowFresh() && spCoverValid()) {
    tft.drawRGBBitmap(CV_X, CV_Y, (uint16_t*)spCoverPixels(), SP_COVER, SP_COVER);
    shownCoverRev = spCoverRev();
    return;
  }
  const uint16_t c = coverColor(m);
  tft.fillRoundRect(CV_X, CV_Y, CV_S, CV_S, 14, c);
  const uint16_t light = (uint16_t)(((c & 0xF7DE) >> 1) + 0x7BEF & 0xFFFF);
  const int cx = CV_X + CV_S / 2, cy = CV_Y + 44;
  tft.fillCircle(cx - 10, cy + 16, 10, light);
  tft.fillCircle(cx + 14, cy + 10, 10, light);
  tft.fillRect(cx - 3, cy - 18, 5, 36, light);
  tft.fillRect(cx + 21, cy - 24, 5, 36, light);
  tft.fillTriangle(cx - 3, cy - 18, cx + 26, cy - 24, cx + 26, cy - 14, light);
  tft.fillTriangle(cx - 3, cy - 18, cx - 3, cy - 8, cx + 26, cy - 14, light);
  shownCoverRev = spCoverRev();
}

static void drawText() {
  const MediaInfo& m = cur();
  bgFill(TX_X - 4, CV_Y - 2, SCREEN_W - TX_X + 4, CV_S + 10);
  char fit[100];
  textFit(m.player[0] ? m.player : "재생 중", TX_W, FONT_KO, fit, sizeof(fit));
  textDraw(TX_X, CV_Y + 12, fit, C_ORANGE, FONT_KO);
  const char* title = m.title[0] ? m.title : "(제목 없음)";
  const uint8_t* f = fontFor(title);
  char lines[2][100];
  const int n = textWrap(title, TX_W, f, &lines[0][0], 100, 2);
  for (int i = 0; i < n; i++) textDraw(TX_X, CV_Y + 38 + i * 22, lines[i], C_TEXT, f);
  if (m.artist[0]) { textFit(m.artist, TX_W, fontFor(m.artist), fit, sizeof(fit)); textDraw(TX_X, CV_Y + 38 + 2 * 22 + 4, fit, C_SUBTEXT, fontFor(m.artist)); }
  if (m.album[0])  { textFit(m.album, TX_W, fontFor(m.album), fit, sizeof(fit)); textDraw(TX_X, CV_Y + 38 + 3 * 22 + 2, fit, C_FAINT, fontFor(m.album)); }
}

static void drawProgress() {
  const MediaInfo& m = cur();
  bgFill(10, BAR_Y - 6, SCREEN_W - 20, 36);
  const float pos = posOf(m);
  const int bx = 16, bw = SCREEN_W - 32;
  tft.fillRoundRect(bx, BAR_Y, bw, 6, 3, C_TRACK);
  if (m.duration > 1) {
    const int fw = (int)(bw * min(1.0f, pos / m.duration));
    if (fw > 2) tft.fillRoundRect(bx, BAR_Y, fw, 6, 3, C_TEXT);
    tft.fillCircle(bx + fw, BAR_Y + 3, 5, C_TEXT);
  }
  char t[12];
  fmtTime((int)pos, t, sizeof(t));
  textDraw(bx, TIME_BASE, t, C_SUBTEXT, FONT_KO);
  if (m.duration > 1) {
    fmtTime((int)m.duration, t, sizeof(t));
    textRight(SCREEN_W - 16, TIME_BASE, t, C_SUBTEXT, FONT_KO);
  }
  shownSec = (int)pos;
}

static void drawControls() {
  const MediaInfo& m = cur();
  bgFill(10, CTL_Y - 8, SCREEN_W - 20, 30);
  const int y = CTL_Y + 7;
  // previous
  tft.fillRect(92, y - 9, 3, 18, C_TEXT);
  tft.fillTriangle(110, y - 9, 110, y + 9, 96, y, C_TEXT);
  // play / pause
  const int cx = SCREEN_W / 2;
  tft.fillCircle(cx, y, 14, C_TEXT);
  if (m.state == 1) { tft.fillRect(cx - 6, y - 7, 4, 14, C_BLACK); tft.fillRect(cx + 2, y - 7, 4, 14, C_BLACK); }
  else tft.fillTriangle(cx - 4, y - 8, cx - 4, y + 8, cx + 8, y, C_BLACK);
  // next
  tft.fillRect(225, y - 9, 3, 18, C_TEXT);
  tft.fillTriangle(210, y - 9, 210, y + 9, 224, y, C_TEXT);
  // shuffle indicator (lit when on)
  const uint16_t sc = m.shuffle ? C_GREEN : C_FAINT;
  tft.drawLine(24, y - 6, 34, y + 6, sc); tft.drawLine(24, y + 6, 34, y - 6, sc);
  tft.drawLine(34, y - 6, 38, y - 6, sc); tft.drawLine(34, y + 6, 38, y + 6, sc);
  tft.fillTriangle(38, y - 9, 38, y - 3, 43, y - 6, sc); tft.fillTriangle(38, y + 3, 38, y + 9, 43, y + 6, sc);
  shownState = m.state;
  shownShuffle = m.shuffle;
}

static void drawNoMusic() {
  bgFill(0, 30, SCREEN_W, SCREEN_H - 30);
  const int cx = SCREEN_W / 2, cy = 76;
  tft.fillCircle(cx - 12, cy + 20, 12, C_PINK); tft.fillCircle(cx + 18, cy + 12, 12, C_PINK);
  tft.fillRect(cx - 3, cy - 22, 5, 42, C_PINK); tft.fillRect(cx + 27, cy - 30, 5, 42, C_PINK);
  tft.fillTriangle(cx - 3, cy - 22, cx + 32, cy - 30, cx + 32, cy - 18, C_PINK);
  if (ready()) {
    textCenter(cx, 146, apple ? "Apple Music에서 재생 중인 곡이 없어요" : "Spotify에서 재생 중인 곡이 없어요", C_TEXT, FONT_KO);
    textCenter(cx, 170, "위쪽 버튼으로 돌아가 목록에서 골라 보세요", C_SUBTEXT, FONT_KO);
  } else {
    textCenter(cx, 146, "Spotify를 연결하면 곡을 고를 수 있어요", C_TEXT, FONT_KO);
    textCenter(cx, 170, "폰 앱 > 음악 에서 설정해 주세요", C_SUBTEXT, FONT_KO);
  }
  textCenter(cx, 206, "OK 재생  좌우 이전·다음  노브 볼륨", C_FAINT, FONT_KO);
}

// ============================================================ screens
enum UiState : uint8_t { U_HUB, U_LIST, U_NOW };
static UiState ui = U_HUB;
static char toastMsg[64];
static uint32_t toastUntil = 0;


static void drawVolBar() {
  const int y = 224, x = 74, w = 172;
  tft.fillRect(x - 40, y, 36, 14, C_BLACK);
  // speaker
  tft.fillRect(30, y + 4, 5, 7, C_TEXT);
  tft.fillTriangle(35, y + 4, 35, y + 10, 42, y + 15, C_TEXT);
  tft.fillTriangle(35, y + 4, 42, y - 1, 42, y + 15, C_TEXT);
  tft.fillRoundRect(x, y + 3, w, 8, 4, C_TRACK);
  const int fw = (int)(w * constrain(volLevel(), 0.0f, 100.0f) / 100.0f);
  if (fw > 1) tft.fillRoundRect(x, y + 3, max(fw, 8), 8, 4, C_TEXT);
  char n[8];
  snprintf(n, sizeof(n), "%d", (int)(volLevel() + 0.5f));
  textDraw(x + w + 10, y + 14, n, C_TEXT, FONT_KO);
}

static void drawHubHint();
static void drawToast() {
  bgFill(0, 222, SCREEN_W, 18);
  if (toastUntil && (int32_t)(millis() - toastUntil) < 0) textCenter(SCREEN_W / 2, 236, toastMsg, C_YELLOW, FONT_KO);
  else if (volUntil && (int32_t)(millis() - volUntil) < 0 && volLevel() >= 0) drawVolBar();
  else {
    volUntil = 0;
    toastUntil = 0;
    if (ui == U_NOW) textCenter(SCREEN_W / 2, 238, "노브 볼륨   위쪽 버튼 목록", C_FAINT, FONT_KO);
    else if (ui == U_HUB) drawHubHint();
  }
}
static void showVolume() {
  volSeenAt = volChangedAt();
  volUntil = millis() + 1600;
  toastUntil = 0;
  if (volLevel() >= 0) drawToast();
}
static void showToast(const char* s) {
  strncpy(toastMsg, s, sizeof(toastMsg) - 1);
  toastMsg[sizeof(toastMsg) - 1] = 0;
  toastUntil = millis() + 3500;
  drawToast();
}

// ---- now playing
static void drawNow() {
  ui = U_NOW;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  const MediaInfo& m = cur();
  shownActive = m.active;
  shownRev = m.rev;
  shownTrack = trackKey(m);
  shownSpotify = spNowFresh();
  if (!m.active || (!m.title[0] && !m.artist[0])) { drawNoMusic(); return; }
  drawCover();
  drawText();
  drawProgress();
  drawControls();
  drawToast();
}

static void updateNow() {
  const MediaInfo& m = cur();
  const bool hasTrack = m.active && (m.title[0] || m.artist[0]);
  if (m.active != shownActive || spNowFresh() != shownSpotify || trackKey(m) != shownTrack) { drawNow(); return; }
  if (!hasTrack) return;
  const uint32_t now = millis();
  if (spCoverRev() != shownCoverRev) drawCover();                 // the album cover arrived
  if (m.rev != shownRev) {
    shownRev = m.rev;
    if (m.state != shownState || m.shuffle != shownShuffle) drawControls();
    drawProgress();
  }
  if ((int32_t)(now - nextSecMs) >= 0) {
    nextSecMs = now + 500;
    if ((int)posOf(m) != shownSec) drawProgress();
  }
}

// ---- hub + lists
#define LROWS 6
#define LY 54
#define LH 28
static int hubSel = 0;
static int listSel = 0, listTop = 0, listShownCount = -2;
static int listKindShown = -1, listBackKind = -1;
static bool listShownLoading = false;
static const char* const HUB[] = {"지금 재생 중", "내 플레이리스트", "좋아요 표시한 곡", "최근 재생한 곡", "팟캐스트 (구독)", "저장한 에피소드", "저장한 앨범"};
static const int HUB_KIND[] = {-1, 0, 1, 2, 3, 6, 4};
static const int HUB_N = 7;
static const char* const AP_HUB[] = {"지금 재생 중", "내 재생목록", "최근 추가한 곡", "최근 재생한 곡", "앨범"};
static const int AP_KIND[] = {-1, 0, 1, 2, 4};
static int hubCount() { return apple ? 5 : HUB_N; }

static void rowBg(int y, bool sel) {
  bgFill(6, y, SCREEN_W - 12, LH - 1);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, LH - 2, 8, C_SEL);
}

static void drawHubRow(int i) {
  const int y = 32 + i * 26;
  bgFill(6, y, SCREEN_W - 12, 25);
  if (i == hubSel) tft.fillRoundRect(8, y, SCREEN_W - 16, 24, 8, C_SEL);
  uint16_t col = i == 0 ? C_PINK : apple ? C_RED : (spStatus() == SP_READY ? C_GREEN : C_FAINT);
  tft.fillRoundRect(16, y + 2, 20, 20, 6, col);
  tft.fillTriangle(22, y + 6, 22, y + 18, 31, y + 12, C_BLACK);
  textDraw(46, y + 18, apple ? AP_HUB[i] : HUB[i], ready() || i == 0 ? C_TEXT : C_SUBTEXT, FONT_KO);
  if (i == 0 && cur().active && cur().title[0]) {
    char fit[64];
    textFit(cur().title, 110, fontFor(cur().title), fit, sizeof(fit));
    textRight(SCREEN_W - 18, y + 18, fit, C_SUBTEXT, fontFor(cur().title));
  } else if (i == hubSel) textRight(SCREEN_W - 20, y + 18, ">", C_SUBTEXT, FONT_KO);
}

static void drawHubHint() {
  const int st = apple ? SP_READY : spStatus();
  const char* msg = st == SP_READY ? "OK 선택   왼쪽 메뉴"
                  : st == SP_LOGGED_OUT ? "폰 앱 > 음악 에서 Spotify에 로그인해 주세요"
                  : st == SP_NO_ID ? "폰 앱 > 음악 에서 Spotify를 설정해 주세요"
                  : "폰과 연결 중...";
  bgFill(0, 222, SCREEN_W, 18);
  textCenter(SCREEN_W / 2, 236, msg, st == SP_READY ? C_FAINT : C_YELLOW, FONT_KO);
}

static void drawHub() {
  ui = U_HUB;
  spWatch(true);
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  for (int i = 0; i < hubCount(); i++) drawHubRow(i);
  drawHubHint();
  if (!apple && spStatus() == SP_UNKNOWN) spAskStatus();
}

static void moveHub(int d) {
  const int old = hubSel;
  hubSel = (hubSel + d + hubCount()) % hubCount();
  drawHubRow(old);
  drawHubRow(hubSel);
}

static void drawListRow(int r) {
  const int pos = listTop + r;
  const int y = LY + r * LH;
  if (pos >= spListCount()) { bgFill(6, y, SCREEN_W - 12, LH - 1); return; }
  rowBg(y, pos == listSel);
  const SpItem& it = spItem(pos);
  char fit[64];
  const uint8_t* f = fontFor(it.title);
  const int sw = it.sub[0] ? 88 : 0;
  textFit(it.title, SCREEN_W - 40 - sw - 8, f, fit, sizeof(fit));
  textDraw(16, y + 19, fit, C_TEXT, f);
  if (sw) {
    char sf[40];
    textFit(it.sub, sw, fontFor(it.sub), sf, sizeof(sf));
    textRight(SCREEN_W - 16, y + 19, sf, C_FAINT, fontFor(it.sub));
  }
}

static const char* listTitle(int kind) {
  if (apple) { for (int i = 1; i < hubCount(); i++) if (AP_KIND[i] == kind) return AP_HUB[i]; }
  static const char* const T[] = {"내 플레이리스트", "좋아요 표시한 곡", "최근 재생한 곡", "팟캐스트 (구독)", "저장한 앨범", "에피소드", "저장한 에피소드"};
  return T[kind >= 0 && kind < 7 ? kind : 0];
}

static void drawListBody() {
  bgFill(0, 28, SCREEN_W, SCREEN_H - 28);
  textDraw(14, 46, listTitle(spListKind()), C_ORANGE, FONT_KO);
  if (spListLoading()) {
    textCenter(SCREEN_W / 2, 130, spListTimedOut() ? "응답이 없어요. 폰 앱과 인터넷을 확인해 주세요" : "불러오는 중...", C_SUBTEXT, FONT_KO);
  } else if (spListCount() == 0) {
    const int k = spListKind();
    textCenter(SCREEN_W / 2, 100, "비어 있어요", C_SUBTEXT, FONT_KO);
    const char* e = spRecentError();
    if (e) {                                         // why: the answer of Spotify, shown until the user leaves
      char w[3][64];
      const int n = textWrap(e, SCREEN_W - 40, FONT_KO, &w[0][0], 64, 3);
      for (int i = 0; i < n; i++) textCenter(SCREEN_W / 2, 132 + i * 22, w[i], C_YELLOW, FONT_KO);
    } else if (k == 3 && !apple) {
      textCenter(SCREEN_W / 2, 148, "Spotify 앱 > 내 라이브러리에서", C_FAINT, FONT_KO);
      textCenter(SCREEN_W / 2, 168, "팟캐스트를 팔로우하면 나와요", C_FAINT, FONT_KO);
    } else if (k == 6 && !apple) {
      textCenter(SCREEN_W / 2, 148, "Spotify에서 에피소드를", C_FAINT, FONT_KO);
      textCenter(SCREEN_W / 2, 168, "저장(+)하면 나와요", C_FAINT, FONT_KO);
    }
  } else {
    for (int r = 0; r < LROWS; r++) drawListRow(r);
  }
  listShownCount = spListCount();
  listShownLoading = spListLoading();
  drawToast();
}

static void openList(int kind, int arg) {
  ui = U_LIST;
  if (!ready()) { showToast("먼저 폰 앱에서 Spotify를 설정해 주세요"); ui = U_HUB; return; }
  listSel = listTop = 0;
  spRequestList(kind, arg);
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  drawListBody();
}

static void moveList(int d) {
  const int n = spListCount();
  if (n == 0) return;
  const int old = listSel, oldTop = listTop;
  listSel = (listSel + d + n) % n;
  if (listSel < listTop) listTop = listSel;
  if (listSel >= listTop + LROWS) listTop = listSel - LROWS + 1;
  if (listSel == 0) listTop = 0;
  if (listTop != oldTop) { for (int r = 0; r < LROWS; r++) drawListRow(r); }
  else { drawListRow(old - listTop); drawListRow(listSel - listTop); }
}

// ============================================================ entry points
void musicUiEnter() {
  hubSel = 0;
  toastUntil = 0;
  nextSecMs = nextEqMs = millis();
  drawHub();
}

void musicUiRedraw() {
  if (ui == U_NOW) drawNow();
  else if (ui == U_LIST) { bgFill(0, 0, SCREEN_W, SCREEN_H); statusBarDraw(LEFT_CLOCK); drawListBody(); }
  else drawHub();
}

void musicUiLeave() { spWatch(false); }

bool musicUiEvent(InputEvent e) {
  if (ui == U_HUB) {
    if (e == EV_LEFT) return true;
    if (e == EV_DOWN) moveHub(+1);
    else if (e == EV_UP) moveHub(-1);
    else if (e == EV_OK || e == EV_RIGHT) {
      if (hubSel == 0) { drawNow(); }
      else { listBackKind = -1; openList(apple ? AP_KIND[hubSel] : HUB_KIND[hubSel], 0); }
    }
    return false;
  }
  if (ui == U_LIST) {
    if (e == EV_LEFT) {
      if (spListKind() == 5) { openList(3, 0); }
      else drawHub();
    }
    else if (e == EV_DOWN) moveList(+1);
    else if (e == EV_UP) moveList(-1);
    else if ((e == EV_OK || e == EV_RIGHT) && spListCount() > 0 && !spListLoading()) {
      const int kind = spListKind();
      if (kind == 3 && !apple) { listBackKind = 3; openList(5, listSel); }
      else { spPlay(kind, listSel); drawNow(); showToast("재생을 요청했어요"); }
    }
    return false;
  }
  // now playing
  switch (e) {
    case EV_UP: drawHub(); break;
    case EV_OK: sendCmd(MC_TOGGLE); break;
    case EV_RIGHT: sendCmd(MC_NEXT); break;
    case EV_LEFT: sendCmd(MC_PREV); break;
    case EV_DOWN: sendCmd(MC_SHUFFLE); break;
    default: break;
  }
  return false;
}

void musicUiVolume(int delta) {                    // OK held + knob: always the volume, in every music sub-screen
  const int n = min(abs(delta), 4);
  for (int i = 0; i < n; i++) sendCmd(delta > 0 ? MC_VOL_UP : MC_VOL_DOWN);
}

void musicUiEncoder(int delta) {
  if (ui == U_HUB) { moveHub(delta > 0 ? +1 : -1); return; }
  if (ui == U_LIST) { moveList(delta > 0 ? +1 : -1); return; }
  const int n = min(abs(delta), 4);
  for (int i = 0; i < n; i++) sendCmd(delta > 0 ? MC_VOL_UP : MC_VOL_DOWN);
}

static void followPhoneVolume() {                                 // the volume changed on the phone itself
  if (volChangedAt() != volSeenAt) {
    const bool fresh = !volUntil;
    volSeenAt = volChangedAt();
    if (fresh) showVolume(); else drawToast();
  }
}

void musicUiUpdate() {
  followPhoneVolume();
  if (volUntil && (int32_t)(millis() - volUntil) >= 0) { volUntil = 0; drawToast(); }
  char t[64];
  if (spTakeError(t, sizeof(t))) showToast(t);
  if (toastUntil && (int32_t)(millis() - toastUntil) >= 0) drawToast();
  if (ui == U_NOW) updateNow();
  else if (ui == U_LIST) {
    if (spListCount() != listShownCount || spListLoading() != listShownLoading || (spListLoading() && spListTimedOut())) drawListBody();
  } else if (!apple) {
    static int lastSt = -2;
    if (spStatus() != lastSt) { lastSt = spStatus(); drawHub(); }
  }
}
