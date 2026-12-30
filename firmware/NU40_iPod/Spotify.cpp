#include "Spotify.h"
#include "Link.h"
#include "Hid.h"

static int b64decode(const char* s, uint8_t* out, int cap);

static int       status = SP_UNKNOWN;
static char      src = 'S';                       // 'S' Spotify, 'A' Apple Music
static SpItem    items[SP_MAX];
static int       listKind = -1, listCount = 0;
static bool      loading = false;
static uint32_t  loadStart = 0;
static MediaInfo now;
static uint32_t  nowAt = 0;
static bool      nowValid = false, nowNone = false;
static bool      watching = false;
static uint32_t  nextPollMs = 0;
// The cover lives on the heap only while the music screen is open: the pet screen needs ~38 KB for its scene canvas
// and the static RAM left over is too small for both.
static const size_t COVER_BYTES = sizeof(uint16_t) * SP_COVER * SP_COVER;
static uint16_t* coverBuf = nullptr;
static bool      coverOk = false;
static uint32_t  coverRev = 0;
static uint32_t  coverBytes = 0, coverLines = 0;
static char      err[64];
static bool      errNew = false;
static uint32_t  errAt = 0;
static int       phoneVol = -1;
static uint32_t  phoneVolAt = 0;

bool spCoverValid() { return coverOk; }
uint32_t spCoverRev() { return coverRev; }
const uint16_t* spCoverPixels() { return coverBuf; }
static void coverAlloc() { if (!coverBuf) coverBuf = (uint16_t*)malloc(COVER_BYTES); coverOk = false; }
static void coverFree() { free(coverBuf); coverBuf = nullptr; coverOk = false; }
int  spStatus() { return status; }
void spAskStatus() { linkSendf("SH"); }
int  spListKind() { return listKind; }
int  spListCount() { return listCount; }
bool spListLoading() { return loading; }
bool spListTimedOut() { return loading && millis() - loadStart > 20000; }
const SpItem& spItem(int i) { return items[constrain(i, 0, SP_MAX - 1)]; }
const MediaInfo& spNow() { return now; }
bool spNowFresh() { return nowValid && millis() - nowAt < 7000; }
bool spNowAnswered() { return (nowValid || nowNone) && millis() - nowAt < 7000; }

void spSource(bool apple) {
  const char s = apple ? 'A' : 'S';
  if (s == src) return;
  src = s;                                          // forget what the other service said
  listKind = -1; listCount = 0; loading = false;
  nowValid = nowNone = false;
  errNew = false; errAt = 0;
  coverOk = false; coverRev++;
}

void spRequestList(int kind, int arg) {
  listKind = kind;
  listCount = 0;
  loading = true;
  loadStart = millis();
  linkSendf("%cL %d %d", src, kind, arg);
}
void spPlay(int kind, int idx) { linkSendf("%cP %d %d", src, kind, idx); }
void spCommand(const char* cmd) { linkSendf("%cC %s", src, cmd); }
void spWatch(bool on) {
  watching = on;
  nextPollMs = 0;
  if (on) coverAlloc(); else coverFree();
}

void spPoll() {
  if (watching && linkReady() && (int32_t)(millis() - nextPollMs) >= 0) {
    nextPollMs = millis() + 2000;
    linkSendf("%cG %d", src, coverOk ? 1 : 0);
  }
}

int spPhoneVolume() { return phoneVol; }
uint32_t spPhoneVolumeAt() { return phoneVolAt; }
const char* spRecentError() { return (err[0] && errAt && millis() - errAt < 60000) ? err : nullptr; }

bool spTakeError(char* out, size_t cap) {
  if (!errNew) return false;
  errNew = false;
  strncpy(out, err, cap - 1);
  out[cap - 1] = 0;
  return true;
}

static void copyStr(char* dst, size_t cap, const char* s) {
  size_t n = strlen(s);
  if (n >= cap) { n = cap - 1; while (n > 0 && (((uint8_t)s[n]) & 0xC0) == 0x80) n--; }
  memcpy(dst, s, n);
  dst[n] = 0;
}

static int split(char* s, char** f, int max) {
  int n = 0;
  f[n++] = s;
  for (; *s && n < max; s++) if (*s == 0x1F) { *s = 0; f[n++] = s + 1; }
  return n;
}

static bool handler(const char* tag, char* args) {
  if (strcmp(tag, "SPS") == 0) { status = atoi(args); return true; }
  if (strcmp(tag, "SWK") == 0) { hidKey(HK_PLAYPAUSE); return true; }   // phone app: wake the sleeping music app
  if (strcmp(tag, "SV") == 0) { phoneVol = constrain(atoi(args), 0, 100); phoneVolAt = millis(); return true; }
  if (strcmp(tag, "SE") == 0) { copyStr(err, sizeof(err), args); errNew = true; errAt = millis(); return true; }
  if (strcmp(tag, "SLB") == 0) {
    const int kind = atoi(args);
    const char* sp = strchr(args, ' ');
    if (kind == listKind) { listCount = 0; loading = true; (void)sp; }
    return true;
  }
  if (strcmp(tag, "SLI") == 0) {
    char* f[3];
    const int n = split(args, f, 3);
    const int idx = atoi(f[0]);
    if (n >= 2 && idx >= 0 && idx < SP_MAX) {
      copyStr(items[idx].title, sizeof(items[idx].title), f[1]);
      copyStr(items[idx].sub, sizeof(items[idx].sub), n >= 3 ? f[2] : "");
      if (idx + 1 > listCount) listCount = idx + 1;
    }
    return true;
  }
  if (strcmp(tag, "SLE") == 0) { if (atoi(args) == listKind) loading = false; return true; }
  if (strcmp(tag, "SAB") == 0) { coverBytes = 0; coverLines = 0; coverOk = false; return true; }
  if (strcmp(tag, "SAC") == 0) { coverOk = false; coverRev++; return true; }
  if (strcmp(tag, "SAD") == 0) {                    // SAD <byte offset> <base64>
    char* sp = strchr(args, ' ');
    if (!sp) return true;
    *sp = 0;
    const uint32_t off = strtoul(args, nullptr, 10);
    if (!coverBuf || off != coverBytes) return true;  // no buffer (screen closed) or out of order: wait for the next cover
    const int n = b64decode(sp + 1, (uint8_t*)coverBuf + off, (int)(COVER_BYTES - off));
    coverBytes += n;
    if (++coverLines % 16 == 0) linkSendf("SA ACK %u", (unsigned)coverLines);
    return true;
  }
  if (strcmp(tag, "SAE") == 0) {
    if (coverBuf && coverBytes == COVER_BYTES) { coverOk = true; coverRev++; }
    return true;
  }
  if (strcmp(tag, "SN") == 0) {
    nowAt = millis();
    if (args[0] == '-') { nowValid = false; nowNone = true; return true; }
    char* f[4];
    const int n = split(args, f, 4);
    int playing = 0, prog = 0, dur = 0, vol = 0, shuf = 0;
    sscanf(f[0], "%d %d %d %d %d", &playing, &prog, &dur, &vol, &shuf);
    const bool newTrack = strcmp(now.title, n > 1 ? f[1] : "") != 0;
    copyStr(now.title, sizeof(now.title), n > 1 ? f[1] : "");
    copyStr(now.artist, sizeof(now.artist), n > 2 ? f[2] : "");
    copyStr(now.album, sizeof(now.album), n > 3 ? f[3] : "");
    strcpy(now.player, src == 'A' ? "Apple Music" : "Spotify");
    now.active = true;
    now.state = playing ? 1 : 0;
    now.rate = 1.0f;
    now.elapsed = prog / 1000.0f;
    now.elapsedAtMs = millis();
    now.duration = dur / 1000.0f;
    now.volume = vol / 100.0f;
    now.shuffle = shuf ? 2 : 0;
    now.rev++;
    (void)newTrack;
    nowValid = true;
    nowNone = false;
    return true;
  }
  return false;
}

static int b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static int b64decode(const char* s, uint8_t* out, int cap) {
  int n = 0, acc = 0, bits = 0;
  for (; *s; s++) {
    const int v = b64val(*s);
    if (v < 0) continue;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) { bits -= 8; if (n < cap) out[n++] = (uint8_t)((acc >> bits) & 0xFF); }
  }
  return n;
}

void spBegin() {
  memset(&now, 0, sizeof(now));
  linkAddHandler(handler);
}
