#include "Hid.h"
#include "Link.h"
#include "Spotify.h"
#include <bluefruit.h>
#include "class/hid/hid_device.h"

static BLEHidGeneric hid(1, 0, 0);
static const uint8_t reportMap[] = { TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(1)) };

static uint16_t queue[8];
static uint8_t  qHead = 0, qTail = 0;
static bool     pressed = false;
static uint32_t stepAt = 0;

void hidBegin() {
  uint16_t inLen[] = {2};
  hid.setReportLen(inLen, NULL, NULL);
  hid.setReportMap(reportMap, sizeof(reportMap));
  hid.begin();
}

void hidKey(uint16_t usage) {
  const uint8_t next = (qHead + 1) % 8;
  if (next == qTail) return;
  queue[qHead] = usage;
  qHead = next;
}

void hidPoll() {
  const uint16_t hdl = linkConnHandle();
  if (hdl == BLE_CONN_HANDLE_INVALID) { qHead = qTail = 0; pressed = false; return; }
  if ((int32_t)(millis() - stepAt) < 0) return;
  if (pressed) {
    const uint16_t zero = 0;
    hid.inputReport(hdl, 1, &zero, 2);
    pressed = false;
    stepAt = millis() + 40;
  } else if (qTail != qHead) {
    const uint16_t u = queue[qTail];
    qTail = (qTail + 1) % 8;
    hid.inputReport(hdl, 1, &u, 2);
    pressed = true;
    stepAt = millis() + 40;
  }
}

static float    level = -1;
static uint32_t levelAt = 0, seenReportAt = 0;

float volLevel() { return level; }
uint32_t volChangedAt() { return levelAt; }

void volStep(int dir) {
  hidKey(dir > 0 ? HK_VOL_UP : HK_VOL_DOWN);
  if (level < 0 && spPhoneVolume() >= 0) level = (float)spPhoneVolume();
  if (level >= 0) level = constrain(level + (dir > 0 ? 6.25f : -6.25f), 0.0f, 100.0f);
  levelAt = millis();
  if (levelAt == 0) levelAt = 1;
}

void volSync() {
  const uint32_t at = spPhoneVolumeAt();
  if (at == seenReportAt) return;
  seenReportAt = at;
  const int v = spPhoneVolume();
  if (v < 0) return;
  if (level < 0 || fabsf(level - v) >= 3.0f) { level = (float)v; levelAt = millis(); }
  else level = (float)v;
}
