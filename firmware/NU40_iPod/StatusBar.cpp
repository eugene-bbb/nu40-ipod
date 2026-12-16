#include "StatusBar.h"
#include "Config.h"
#include "Gfx.h"
#include "Battery.h"
#include "Clock.h"
#include "Link.h"

static StatusLeft leftMode = LEFT_CLOCK;

// What is currently painted (so we repaint only on change)
static struct {
  bool     valid;
  StatusLeft left;
  bool     linked;
  bool     batValid;
  uint8_t  percent;
  bool     charging, full;
  int      minute;           // -1 = clock unknown
} shown = {false, LEFT_CLOCK, false, false, 0, false, false, -2};

#define BAT_W   25
#define BAT_H   12
#define BAT_X   (SCREEN_W - 8 - BAT_W - 2)     // 2 = nub
#define BAT_Y   ((STATUS_H - BAT_H) / 2)

static void paint(StatusLeft left, bool linked, const BatteryState& b, int minuteKey) {
  bgFill(0, 0, SCREEN_W, STATUS_H);

  // ---- left side ----
  if (left == LEFT_CLOCK) {
    char t[8];
    ClockTime c;
    if (clockValid()) {
      clockNow(c);
      snprintf(t, sizeof(t), "%d:%02d", c.hour, c.minute);
    } else {
      snprintf(t, sizeof(t), "--:--");
    }
    textDraw(12, 18, t, C_TEXT, FONT_BOLD);
  } else {
    textDraw(12, 19, linked ? "iPhone 연결됨" : "연결 대기 중", linked ? C_TEXT : C_SUBTEXT, FONT_KO);
  }

  // ---- right side: battery, percent, bluetooth ----
  int rightEdge = BAT_X - 6;
  if (b.valid) {
    char p[8];
    snprintf(p, sizeof(p), "%u%%", (unsigned)b.percent);
    textRight(rightEdge, 18, p, C_TEXT, FONT_BOLD);
    rightEdge -= textWidth(p, FONT_BOLD) + 8;
    drawBatteryIcon(BAT_X, BAT_Y, BAT_W, BAT_H, b.percent, b.charging, b.full);
  } else {
    drawBatteryIcon(BAT_X, BAT_Y, BAT_W, BAT_H, 0, false, false);
  }
  if (linked) {
    drawBluetoothIcon(rightEdge - 7, (STATUS_H - 12) / 2, C_BLUE);
  }

  shown.valid = true;
  shown.left = left;
  shown.linked = linked;
  shown.batValid = b.valid;
  shown.percent = b.percent;
  shown.charging = b.charging;
  shown.full = b.full;
  shown.minute = minuteKey;
}

static int minuteKey() {
  if (!clockValid()) return -1;
  ClockTime c;
  clockNow(c);
  return c.hour * 60 + c.minute;
}

void statusBarDraw(StatusLeft left) {
  leftMode = left;
  paint(left, linkConnected(), batteryGet(), minuteKey());
}

void statusBarUpdate() {
  const BatteryState& b = batteryGet();
  bool linked = linkConnected();
  int mk = (leftMode == LEFT_CLOCK) ? minuteKey() : shown.minute;

  bool changed = !shown.valid || shown.left != leftMode || shown.linked != linked ||
                 shown.batValid != b.valid || shown.percent != b.percent ||
                 shown.charging != b.charging || shown.full != b.full ||
                 (leftMode == LEFT_CLOCK && shown.minute != mk);
  if (changed) paint(leftMode, linked, b, mk);
}
