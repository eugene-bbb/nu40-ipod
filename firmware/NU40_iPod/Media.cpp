#include "Media.h"
#include "Link.h"
#include <bluefruit.h>

// Apple Media Service (little-endian UUID bytes)
static const uint8_t UUID_AMS[]    = {0xDC, 0xF8, 0x55, 0xAD, 0x02, 0xC5, 0xF4, 0x8E, 0x3A, 0x43, 0x36, 0x0F, 0x2B, 0x50, 0xD3, 0x89};
static const uint8_t UUID_REMOTE[] = {0xC2, 0x51, 0xCA, 0xF7, 0x56, 0x0E, 0xDF, 0xB8, 0x8A, 0x4A, 0xB1, 0x57, 0xD8, 0x81, 0x3C, 0x9B};
static const uint8_t UUID_UPDATE[] = {0x02, 0xC1, 0x96, 0xBA, 0x92, 0xBB, 0x0C, 0x9A, 0x1F, 0x41, 0x8D, 0x80, 0xCE, 0xAB, 0x7C, 0x2F};
static const uint8_t UUID_ATTR[]   = {0xD7, 0xD5, 0xBB, 0x70, 0xA8, 0xA3, 0xAB, 0xA6, 0xD8, 0x46, 0xAB, 0x23, 0x8C, 0xF3, 0xB2, 0xC6};

static BLEClientService        amsSvc(UUID_AMS);
static BLEClientCharacteristic chrRemote(UUID_REMOTE);
static BLEClientCharacteristic chrUpdate(UUID_UPDATE);
static BLEClientCharacteristic chrAttr(UUID_ATTR);

static MediaInfo info;
static uint16_t  conn = BLE_CONN_HANDLE_INVALID;
static uint32_t  nextTryMs = 0;
static uint8_t   tries = 0;
#define MAX_TRIES 2

static void copyStr(char* dst, size_t cap, const uint8_t* src, size_t n) {
  if (n >= cap) { n = cap - 1; while (n > 0 && (src[n] & 0xC0) == 0x80) n--; }
  memcpy(dst, src, n);
  dst[n] = 0;
}

static float parseFloat(const char* s) { return (float)atof(s); }

// Entity update notification: [entity][attribute][flags][value ...]
static void onUpdate(BLEClientCharacteristic*, uint8_t* d, uint16_t len) {
  if (len < 3) return;
  const uint8_t ent = d[0], attr = d[1];
  char v[110];
  copyStr(v, sizeof(v), d + 3, len - 3);
  if (ent == 0) {                                       // player
    if (attr == 0) copyStr(info.player, sizeof(info.player), d + 3, len - 3);
    else if (attr == 1) {                               // "state,rate,elapsed"
      char* p = v;
      info.state = (uint8_t)atoi(p);
      p = strchr(p, ','); if (p) { info.rate = parseFloat(++p); p = strchr(p, ','); }
      if (p) info.elapsed = parseFloat(p + 1);
      info.elapsedAtMs = millis();
    } else if (attr == 2) info.volume = parseFloat(v);
  } else if (ent == 1) {                                // queue
    if (attr == 2) info.shuffle = (uint8_t)atoi(v);
    else if (attr == 3) info.repeat = (uint8_t)atoi(v);
  } else if (ent == 2) {                                // track
    if (attr == 0) copyStr(info.artist, sizeof(info.artist), d + 3, len - 3);
    else if (attr == 1) copyStr(info.album, sizeof(info.album), d + 3, len - 3);
    else if (attr == 2) copyStr(info.title, sizeof(info.title), d + 3, len - 3);
    else if (attr == 3) info.duration = parseFloat(v);
  }
  info.rev++;
}

static void onRemote(BLEClientCharacteristic*, uint8_t*, uint16_t) {}   // list of supported commands (not needed)

void mediaBegin() {
  amsSvc.begin();
  chrRemote.begin(&amsSvc);
  chrUpdate.begin(&amsSvc);
  chrAttr.begin(&amsSvc);
  chrUpdate.setNotifyCallback(onUpdate);
  chrRemote.setNotifyCallback(onRemote);
  memset(&info, 0, sizeof(info));
}

void mediaAdvertise() {
  if (!Bluefruit.ScanResponse.addService(amsSvc)) Serial.println("[ams] solicitation does not fit");
}

const MediaInfo& mediaInfo() { return info; }
int mediaTriesLeft() { return conn == BLE_CONN_HANDLE_INVALID || info.active ? 0 : (int)(MAX_TRIES - tries); }
bool mediaGaveUp() { return conn != BLE_CONN_HANDLE_INVALID && !info.active && tries >= MAX_TRIES; }

void mediaOnSecured(uint16_t hdl) {
  conn = hdl;
  tries = 0;
  info.active = false;
  nextTryMs = millis() + 3500;          // let the ANCS subscription finish first
}

void mediaOnDisconnect() {
  conn = BLE_CONN_HANDLE_INVALID;
  memset(&info, 0, sizeof(info));
  info.rev++;
}

static bool tryAms() {
  BLEConnection* c = Bluefruit.Connection(conn);
  if (!c || !c->secured()) { Serial.println("[ams] link not secured"); return false; }
  if (!amsSvc.discover(conn)) { Serial.println("[ams] service not found"); return false; }
  const uint8_t nch = Bluefruit.Discovery.discoverCharacteristic(conn, chrRemote, chrUpdate, chrAttr);
  Serial.print("[ams] characteristics found: "); Serial.println(nch);
  if (3 != nch) return false;
  if (!chrUpdate.enableNotify()) { Serial.println("[ams] notify enable failed"); return false; }
  chrRemote.enableNotify();
  // what we want to hear about
  static const uint8_t PLAYER[] = {0, 0, 1, 2};          // name, playback info, volume
  static const uint8_t QUEUE[]  = {1, 0, 1, 2, 3};       // index, count, shuffle, repeat
  static const uint8_t TRACK[]  = {2, 0, 1, 2, 3};       // artist, album, title, duration
  chrUpdate.write_resp(PLAYER, sizeof(PLAYER));
  chrUpdate.write_resp(QUEUE, sizeof(QUEUE));
  chrUpdate.write_resp(TRACK, sizeof(TRACK));
  return true;
}

void mediaPoll() {
  if (conn == BLE_CONN_HANDLE_INVALID || info.active || tries >= MAX_TRIES) return;
  if ((int32_t)(millis() - nextTryMs) < 0) return;
  tries++;
  info.active = tryAms();
  Serial.println(info.active ? "[ams] ready" : "[ams] not available yet");
  if (info.active) info.rev++;
  static const uint32_t gaps[] = {20000, 60000, 60000, 60000};
  nextTryMs = millis() + gaps[tries < 4 ? tries : 3];
}

float mediaPosition() {
  float p = info.elapsed;
  if (info.state == 1 || info.state == 2 || info.state == 3) p += (millis() - info.elapsedAtMs) / 1000.0f * info.rate;
  if (p < 0) p = 0;
  if (info.duration > 0 && p > info.duration) p = info.duration;
  return p;
}

bool mediaCommand(MediaCmd c) {
  if (!info.active) return false;
  const uint8_t b = (uint8_t)c;
  return chrRemote.write_resp(&b, 1) > 0;
}
