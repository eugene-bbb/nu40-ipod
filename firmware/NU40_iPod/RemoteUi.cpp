#include "RemoteUi.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include "Hid.h"
#include "Link.h"

#define BTN_Y 128
#define FOOT_Y 200

static uint32_t pollMs, volSeenAt, barUntil, noteUntil;
static const char* note = "";

static void drawFooter() {
  bgFill(0, FOOT_Y, SCREEN_W, SCREEN_H - FOOT_Y);
  const float v = volLevel();
  if (barUntil && v >= 0) {
    textDraw(24, 224, "볼륨", C_SUBTEXT, FONT_KO);
    tft.fillRoundRect(70, 214, 220, 8, 4, C_TRACK);
    const int w = (int)(220 * v / 100.0f);
    if (w > 0) tft.fillRoundRect(70, 214, max(w, 8), 8, 4, C_TEXT);
  } else if (noteUntil) {
    textCenter(SCREEN_W / 2, 224, note, C_YELLOW, FONT_KO);
  } else {
    textCenter(SCREEN_W / 2, 224, "노브 볼륨   위쪽 버튼 메뉴", C_FAINT, FONT_KO);
  }
}

// dir: -1 previous, 0 play / pause, +1 next
static void drawButton(int dir) {
  const int cx = SCREEN_W / 2 + dir * 92, r = dir ? 28 : 38;
  tft.fillCircle(cx, BTN_Y, r, C_SEL);
  if (dir == 0) {                                   // play triangle and pause bars
    tft.fillTriangle(cx - 17, BTN_Y - 13, cx - 17, BTN_Y + 13, cx + 1, BTN_Y, C_TEXT);
    tft.fillRect(cx + 6, BTN_Y - 12, 5, 25, C_TEXT);
    tft.fillRect(cx + 15, BTN_Y - 12, 5, 25, C_TEXT);
  } else {
    for (int i = 0; i < 2; i++) {                   // two triangles pointing the way
      const int base = cx - dir * 12 + dir * i * 12;
      tft.fillTriangle(base, BTN_Y - 10, base, BTN_Y + 10, base + dir * 12, BTN_Y, C_TEXT);
    }
  }
}

static void draw() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  textCenter(SCREEN_W / 2, 54, "뮤직 리모컨", C_TEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 76, "YouTube Music 등 다른 음악 앱", C_FAINT, FONT_KO);
  for (int d = -1; d <= 1; d++) drawButton(d);
  textCenter(SCREEN_W / 2, 186, "OK 재생/정지   좌우 곡 넘기기", C_SUBTEXT, FONT_KO);
  drawFooter();
}

static void press(uint16_t key, const char* what) {
  hidKey(key);
  note = what;
  noteUntil = millis() + 1500;
  barUntil = 0;
  drawFooter();
}

void remoteUiEnter() {
  pollMs = millis();
  barUntil = noteUntil = 0;
  volSeenAt = volChangedAt();
  draw();
}

void remoteUiRedraw() { draw(); }

bool remoteUiEvent(InputEvent e) {
  switch (e) {
    case EV_UP:    return true;
    case EV_OK:    press(HK_PLAYPAUSE, "재생 / 일시정지"); break;
    case EV_RIGHT: press(HK_NEXT, "다음 곡"); break;
    case EV_LEFT:  press(HK_PREV, "이전 곡"); break;
    default: break;
  }
  return false;
}

void remoteUiVolume(int delta) {
  const int n = min(abs(delta), 4);
  for (int i = 0; i < n; i++) volStep(delta > 0 ? +1 : -1);
}

void remoteUiUpdate() {
  // the app answers with the iPhone's volume; without the app the keys still work
  if (linkReady() && (int32_t)(millis() - pollMs) >= 0) { pollMs = millis() + 2000; linkSendf("RG"); }
  if (volChangedAt() != volSeenAt) {
    volSeenAt = volChangedAt();
    barUntil = millis() + 1600;
    noteUntil = 0;
    drawFooter();
  }
  if (barUntil && (int32_t)(millis() - barUntil) >= 0) { barUntil = 0; drawFooter(); }
  if (noteUntil && (int32_t)(millis() - noteUntil) >= 0) { noteUntil = 0; drawFooter(); }
}
