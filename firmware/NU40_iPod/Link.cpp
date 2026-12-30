#include "Link.h"
#include "Config.h"
#include "Battery.h"
#include "Clock.h"
#include "Notify.h"
#include "Media.h"
#include "Hid.h"
#include <bluefruit.h>
#include <stdarg.h>

// Custom service. Both characteristics require an encrypted (bonded) link, so
// only a phone that completed pairing can talk to the device.
#define UUID_SVC "5C1A0001-4E55-4034-8F0D-6970306F6430"
#define UUID_RX  "5C1A0002-4E55-4034-8F0D-6970306F6430"   // phone -> device (write)
#define UUID_TX  "5C1A0003-4E55-4034-8F0D-6970306F6430"   // device -> phone (notify)

static BLEService        svc(UUID_SVC);
static BLECharacteristic chrRx(UUID_RX);
static BLECharacteristic chrTx(UUID_TX);
static BLEDis            bledis;
static BLEBas            blebas;

static volatile bool     connected = false;
static volatile uint16_t connHdl = BLE_CONN_HANDLE_INVALID;

// ---- RX ring (written by the BLE callback task, read by loop()) ----
#define RX_RING 12288
static uint8_t           rxRing[RX_RING];
static volatile uint16_t rxHead = 0, rxTail = 0;

// ---- TX ring (loop() only) ----
#define TX_RING 4096
static uint8_t  txRing[TX_RING];
static uint16_t txHead = 0, txTail = 0;

// ---- line parser ----
#define LINE_MAX 240
static char     lineBuf[LINE_MAX];
static uint16_t lineLen = 0;
static bool     lineOverflow = false;

#define MAX_HANDLERS 12
static LinkHandler handlers[MAX_HANDLERS];
static uint8_t     handlerCount = 0;

static uint32_t lastBatSendMs = 0;
static volatile bool pendingConnect = false;

// ---------------- callbacks ----------------
static void onRxWrite(uint16_t, BLECharacteristic*, uint8_t* data, uint16_t len) {
  for (uint16_t i = 0; i < len; i++) {
    uint16_t next = (rxHead + 1) % RX_RING;
    if (next == rxTail) return;               // overflow: drop the rest
    rxRing[rxHead] = data[i];
    rxHead = next;
  }
}

static void onConnect(uint16_t hdl) {
  // Stale bytes of a previous connection go away here: this callback runs
  // before any write of the new connection is delivered, so nothing the phone
  // sends right after connecting (even while the UI is still booting) is lost.
  rxHead = rxTail = 0;
  connHdl = hdl;
  connected = true;
  pendingConnect = true;
  BLEConnection* conn = Bluefruit.Connection(hdl);
  if (conn) {
    conn->requestPHY();                       // 2M PHY if the phone supports it
    conn->requestDataLengthUpdate();
    conn->requestMtuExchange(247);
  }
  Serial.println("[link] connected");
}

static void onDisconnect(uint16_t, uint8_t reason) {
  notifyOnDisconnect();
  mediaOnDisconnect();
  connected = false;
  connHdl = BLE_CONN_HANDLE_INVALID;
  Serial.print("[link] disconnected, reason 0x");
  Serial.println(reason, HEX);
}

static void onSecured(uint16_t hdl) {
  notifyOnSecured(hdl);
  mediaOnSecured(hdl);
}

static void onPairComplete(uint16_t, uint8_t auth_status) {
  Serial.print("[link] pairing ");
  Serial.println(auth_status == BLE_GAP_SEC_STATUS_SUCCESS ? "ok" : "failed");
}

// ---------------- setup ----------------
void linkBegin(bool clearBonds) {
  Bluefruit.autoConnLed(false);
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);
  Bluefruit.begin();
  // Buck (DC/DC) regulator instead of the LDO: the radio and CPU draw noticeably less. The NU40 module carries the
  // inductors (NUCODE's Zephyr board definition selects DC/DC too). Must go through the SoftDevice once it runs.
  sd_power_dcdc_mode_set(NRF_POWER_DCDC_ENABLE);
  Bluefruit.setTxPower(4);
  Bluefruit.setName(BLE_DEVICE_NAME);

  Bluefruit.Security.setIOCaps(false, false, false);   // Just Works pairing
  Bluefruit.Security.setPairCompleteCallback(onPairComplete);
  Bluefruit.Security.setSecuredCallback(onSecured);
  // Share the iPhone's radio politely with Bluetooth audio (AirPods): a relaxed connection interval, no slave latency tricks.
  Bluefruit.Periph.setConnIntervalMS(30, 50);
  Bluefruit.Periph.setConnSlaveLatency(0);
  Bluefruit.Periph.setConnSupervisionTimeoutMS(4000);
  Bluefruit.Periph.setConnectCallback(onConnect);
  Bluefruit.Periph.setDisconnectCallback(onDisconnect);

  if (clearBonds) {
    Bluefruit.Periph.clearBonds();
    Serial.println("[link] bonds cleared");
  }

  bledis.setManufacturer("NUCODE");
  bledis.setModel("NU40 iPod");
  bledis.setSoftwareRev(FW_VERSION);
  bledis.begin();

  blebas.begin();
  blebas.write(100);
  hidBegin();                                      // media keys: volume works for every app

  notifyBegin();

  svc.begin();

  chrRx.setProperties(CHR_PROPS_WRITE | CHR_PROPS_WRITE_WO_RESP);
  chrRx.setPermission(SECMODE_NO_ACCESS, SECMODE_ENC_NO_MITM);
  chrRx.setMaxLen(244);
  chrRx.setWriteCallback(onRxWrite);
  chrRx.begin();

  chrTx.setProperties(CHR_PROPS_NOTIFY);
  chrTx.setPermission(SECMODE_ENC_NO_MITM, SECMODE_NO_ACCESS);   // also guards the CCCD
  chrTx.setMaxLen(244);
  chrTx.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  notifyAdvertise();                              // ANCS service solicitation: makes iOS offer "Share System Notifications"
  // iOS only publishes the Apple Media Service to a peripheral that solicits it (like ANCS). The packets are
  // tiny, so the custom service UUID is not advertised; the app recognises the device by its name.
  mediaAdvertise();
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 1600);   // 20 ms fast, 1 s slow (0.625 ms units)
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);                // advertise forever
}

// ---------------- state ----------------
bool linkConnected() { return connected; }
uint16_t linkConnHandle() { return connected ? connHdl : BLE_CONN_HANDLE_INVALID; }

bool linkReady() {
  return connected && connHdl != BLE_CONN_HANDLE_INVALID && chrTx.notifyEnabled(connHdl);
}

void linkAddHandler(LinkHandler h) {
  if (handlerCount < MAX_HANDLERS) handlers[handlerCount++] = h;
}

// ---------------- sending ----------------
static void txPush(const uint8_t* data, size_t len) {
  for (size_t i = 0; i < len; i++) {
    uint16_t next = (txHead + 1) % TX_RING;
    if (next == txTail) return;               // full: drop (phone is not draining)
    txRing[txHead] = data[i];
    txHead = next;
  }
}

void linkSendf(const char* fmt, ...) {
  if (!connected) return;
  char buf[420];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if (n > (int)sizeof(buf) - 2) n = sizeof(buf) - 2;
  buf[n++] = '\n';
  txPush((const uint8_t*)buf, n);
}

static void txPump() {
  if (txHead == txTail || !linkReady()) return;
  BLEConnection* conn = Bluefruit.Connection(connHdl);
  if (!conn) return;
  uint16_t mtu = conn->getMtu();
  uint16_t maxChunk = (mtu > 3) ? (mtu - 3) : 20;
  if (maxChunk > 244) maxChunk = 244;

  uint8_t chunk[244];
  for (int guard = 0; guard < 8 && txHead != txTail; guard++) {
    uint16_t n = 0;
    uint16_t t = txTail;
    while (t != txHead && n < maxChunk) {
      chunk[n++] = txRing[t];
      t = (t + 1) % TX_RING;
    }
    if (!chrTx.notify(connHdl, chunk, n)) break;     // SoftDevice queue full: retry next loop
    txTail = t;
  }
}

void linkSendBattery() {
  const BatteryState& b = batteryGet();
  if (!b.valid) return;
  blebas.write(b.percent);
  linkSendf("BAT %u %u %u", (unsigned)b.mv, (unsigned)b.percent, (unsigned)batteryFlags());
  lastBatSendMs = millis();
}

// ---------------- receiving ----------------
static void handleLine(char* line) {
  char* args = strchr(line, ' ');
  if (args) { *args++ = '\0'; } else { args = line + strlen(line); }
  const char* tag = line;

  if (strcmp(tag, "HELLO") == 0) {
    linkSendf("HI %s %d", FW_VERSION, PROTO_VERSION);
    linkSendBattery();
    return;
  }
  if (strcmp(tag, "TIME") == 0) {
    char* end = nullptr;
    unsigned long epoch = strtoul(args, &end, 10);
    long tz = (end && *end) ? strtol(end, nullptr, 10) : 0;
    if (epoch > 1000000000UL) {
      clockSet((uint32_t)epoch, (int16_t)tz);
      linkSendf("ACK TIME");
    } else {
      linkSendf("ERR TIME");
    }
    return;
  }
  for (uint8_t i = 0; i < handlerCount; i++) {
    if (handlers[i](tag, args)) return;
  }
  // A late reply to a request that already timed out lands here: ignore it quietly.
  if (strcmp(tag, "LINES") == 0 || strcmp(tag, "BOOKS") == 0 || strcmp(tag, "OK") == 0) return;
  linkSendf("ERR %s", tag);
}

void linkPoll() {
  if (!connected) txHead = txTail = 0;          // nothing to send to nobody

  if (pendingConnect) {
    pendingConnect = false;
    lineLen = 0;                                  // drop a half-received line of the old connection
    lineOverflow = false;
  }

  while (rxTail != rxHead) {
    char c = (char)rxRing[rxTail];
    rxTail = (rxTail + 1) % RX_RING;
    if (c == '\r') continue;
    if (c == '\n') {
      if (!lineOverflow && lineLen > 0) {
        lineBuf[lineLen] = '\0';
        handleLine(lineBuf);
      }
      lineLen = 0;
      lineOverflow = false;
    } else if (lineLen < LINE_MAX - 1) {
      lineBuf[lineLen++] = c;
    } else {
      lineOverflow = true;
    }
  }

  if (linkReady() && (uint32_t)(millis() - lastBatSendMs) >= LINK_BAT_REPORT_MS) {
    linkSendBattery();
  }
  txPump();
}

bool linkRequest(const char* cmd, char* buf, uint16_t cap, uint16_t& len, uint32_t timeoutMs) {
  len = 0;
  if (!linkReady()) return false;

  rxTail = rxHead;                 // drop stale bytes
  lineLen = 0;
  lineOverflow = false;
  linkSendf("%s", cmd);

  uint32_t t0 = millis();
  while ((uint32_t)(millis() - t0) < timeoutMs) {
    if (!connected) return false;
    txPump();
    while (rxTail != rxHead) {
      uint8_t c = rxRing[rxTail];
      rxTail = (rxTail + 1) % RX_RING;
      if (c == 0x03) {
        buf[len] = '\0';
        return true;
      }
      if (len < cap - 1) buf[len++] = (char)c;
    }
    delay(2);
  }
  buf[len] = '\0';
  return false;
}
