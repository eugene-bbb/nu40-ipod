#include "Wallpaper.h"
#include "Config.h"
#include "Gfx.h"
#include "Link.h"
#include <InternalFileSystem.h>
#include "flash/flash_nrf5x.h"

#define WP_MAGIC   0x5057554EUL            // "NUWP"
#define WP_BYTES   (SCREEN_W * SCREEN_H * 2UL)
#define WP_CHUNK   144                     // raw bytes per "WP D" line (multiple of 4)

struct WpHeader { uint32_t magic; uint16_t w, h; uint32_t length; uint32_t reserved; };

static bool     valid = false;
static bool     changed = false;
static bool     receiving = false;
static uint32_t expectOff = 0;

static const WpHeader* header() { return (const WpHeader*)WALLPAPER_HDR_ADDR; }

static bool headerOk() {
  const WpHeader* h = header();
  return h->magic == WP_MAGIC && h->w == SCREEN_W && h->h == SCREEN_H && h->length == WP_BYTES;
}

bool wallpaperValid() { return valid; }
const uint16_t* wallpaperPixels() { return valid ? (const uint16_t*)WALLPAPER_PIX_ADDR : nullptr; }
bool wallpaperTakeChanged() { bool c = changed; changed = false; return c; }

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
    int v = b64val(*s);
    if (v < 0) continue;                   // '=' and anything else ends a group
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= cap) return -1;
      out[n++] = (uint8_t)(acc >> bits);
      acc &= (1 << bits) - 1;
    }
  }
  return n;
}

static void fail() {
  receiving = false;
  linkSendf("WP ERR %lu", (unsigned long)expectOff);
}

static bool wpHandler(const char* tag, char* args) {
  if (strcmp(tag, "WP") != 0) return false;

  if (strncmp(args, "BEGIN", 5) == 0) {
    valid = false;                                   // the old picture is gone from here on
    changed = true;
    if (!flash_nrf5x_erase(WALLPAPER_HDR_ADDR)) { fail(); return true; }
    expectOff = 0;
    receiving = true;
    linkSendf("WP READY");

  } else if (strncmp(args, "D ", 2) == 0) {
    if (!receiving) { fail(); return true; }
    char* p = args + 2;
    char* sp = strchr(p, ' ');
    if (!sp) { fail(); return true; }
    *sp = '\0';
    uint32_t off = strtoul(p, nullptr, 10);
    if (off != expectOff) { fail(); return true; }

    uint8_t raw[WP_CHUNK + 8];
    int n = b64decode(sp + 1, raw, sizeof(raw));
    if (n <= 0 || expectOff + n > WP_BYTES) { fail(); return true; }
    int padded = (n + 3) & ~3;
    for (int i = n; i < padded; i++) raw[i] = 0;
    if (flash_nrf5x_write(WALLPAPER_PIX_ADDR + off, raw, padded) < 0) { fail(); return true; }
    expectOff += n;
    if ((expectOff / WP_CHUNK) % 16 == 0 || expectOff == WP_BYTES) linkSendf("WP ACK %lu", (unsigned long)expectOff);

  } else if (strncmp(args, "END", 3) == 0) {
    flash_nrf5x_flush();
    if (!receiving || expectOff != WP_BYTES) { fail(); return true; }
    WpHeader h = {WP_MAGIC, SCREEN_W, SCREEN_H, (uint32_t)WP_BYTES, 0};
    if (flash_nrf5x_write(WALLPAPER_HDR_ADDR, &h, sizeof(h)) < 0) { fail(); return true; }
    flash_nrf5x_flush();
    receiving = false;
    valid = headerOk();
    changed = true;
    linkSendf(valid ? "WP DONE" : "WP ERR 0");

  } else if (strncmp(args, "CLEAR", 5) == 0) {
    receiving = false;
    valid = false;
    changed = true;
    flash_nrf5x_erase(WALLPAPER_HDR_ADDR);
    linkSendf("WP DONE");
  }
  return true;
}

void wallpaperBegin() {
  valid = headerOk();
  linkAddHandler(wpHandler);
}
