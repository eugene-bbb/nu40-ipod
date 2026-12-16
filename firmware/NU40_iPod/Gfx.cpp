#include "Gfx.h"
#include "Config.h"
#include <math.h>

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
U8G2_FOR_ADAFRUIT_GFX u8g2;

const uint8_t* const FONT_KO       = u8g2_font_unifont_t_korean2;
const uint8_t* const FONT_KO_SMALL = u8g2_font_6x10_tf;
const uint8_t* const FONT_BOLD     = u8g2_font_helvB10_tf;
const uint8_t* const FONT_BOLD_BIG = u8g2_font_helvB24_tf;
const uint8_t* const FONT_CLOCK    = u8g2_font_logisoso58_tn;
const uint8_t* const FONT_JA       = u8g2_font_unifont_t_japanese2;
const uint8_t* const FONT_ZH       = u8g2_font_unifont_t_chinese2;
const uint8_t* const FONT_EXT      = u8g2_font_unifont_t_extended;

// ---------------- Wallpaper ----------------
static uint16_t bgTop = RGB565(16, 22, 50);
static uint16_t bgBottom = RGB565(74, 44, 108);

static uint16_t lerp565(uint16_t a, uint16_t b, int pos, int range) {
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (br - ar) * pos / range;
  int g = ag + (bg - ag) * pos / range;
  int bl = ab + (bb - ab) * pos / range;
  return (r << 11) | (g << 5) | bl;
}

void bgSetGradient(uint16_t top, uint16_t bottom) {
  bgTop = top;
  bgBottom = bottom;
}

static const uint16_t* wallpaper = nullptr;
static bool wallpaperEnabled = false;
void bgSetWallpaper(const uint16_t* p) { wallpaper = p; }
void bgSetWallpaperEnabled(bool on) { wallpaperEnabled = on; }

void bgFill(int x, int y, int w, int h) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > SCREEN_W) w = SCREEN_W - x;
  if (y + h > SCREEN_H) h = SCREEN_H - y;
  if (w <= 0 || h <= 0) return;
  if (wallpaper && wallpaperEnabled) {
    // Rows go through a RAM buffer: the SPI driver must not read (or byte-swap) straight from flash.
    static uint16_t line[SCREEN_W];
    tft.startWrite();
    tft.setAddrWindow(x, y, w, h);
    for (int row = y; row < y + h; row++) {
      memcpy(line, wallpaper + (size_t)row * SCREEN_W + x, (size_t)w * 2);
      tft.writePixels(line, w, true, false);
    }
    tft.endWrite();
    return;
  }
  for (int row = y; row < y + h; row++) {
    tft.fillRect(x, row, w, 1, lerp565(bgTop, bgBottom, row, SCREEN_H - 1));
  }
}

// ---------------- Text ----------------
static void useFont(const uint8_t* font, uint16_t color) {
  u8g2.setFont(font);
  u8g2.setFontMode(1);                 // transparent; must come AFTER setFont()
  u8g2.setForegroundColor(color);
}

int textWidth(const char* s, const uint8_t* font) {
  u8g2.setFont(font);
  return u8g2.getUTF8Width(s);
}

int textDraw(int x, int y, const char* s, uint16_t color, const uint8_t* font) {
  useFont(font, color);
  u8g2.setCursor(x, y);
  return u8g2.drawUTF8(x, y, s);
}

void textCenter(int cx, int y, const char* s, uint16_t color, const uint8_t* font) {
  int w = textWidth(s, font);
  textDraw(cx - w / 2, y, s, color, font);
}

void textRight(int rx, int y, const char* s, uint16_t color, const uint8_t* font) {
  int w = textWidth(s, font);
  textDraw(rx - w, y, s, color, font);
}

static size_t utf8Len(uint8_t c) { return c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1; }

void textFit(const char* s, int maxW, const uint8_t* font, char* out, size_t cap) {
  u8g2.setFont(font);
  const size_t n = strlen(s);
  if (n < cap && u8g2.getUTF8Width(s) <= maxW) {
    memcpy(out, s, n + 1);
    return;
  }
  const int dots = u8g2.getUTF8Width("..");
  size_t len = 0;
  while (len < n) {
    size_t cl = utf8Len((uint8_t)s[len]);
    if (len + cl + 3 > cap) break;
    memcpy(out, s, len + cl);
    out[len + cl] = '\0';
    if (u8g2.getUTF8Width(out) + dots > maxW) break;
    len += cl;
  }
  memcpy(out, s, len);
  out[len] = '.';
  out[len + 1] = '.';
  out[len + 2] = '\0';
}

int textWrap(const char* s, int maxW, const uint8_t* font, char* out, size_t lineCap, int maxLines) {
  u8g2.setFont(font);
  const size_t n = strlen(s);
  int lines = 0;
  size_t len = 0, i = 0;
  out[0] = '\0';
  while (i < n) {
    size_t cl = utf8Len((uint8_t)s[i]);
    if (i + cl > n) break;
    char* cur = out + (size_t)lines * lineCap;
    bool full = (len + cl + 1 >= lineCap);
    if (!full) {
      memcpy(cur + len, s + i, cl);
      cur[len + cl] = '\0';
      full = (len > 0 && u8g2.getUTF8Width(cur) > maxW);
    }
    if (full) {
      cur[len] = '\0';
      lines++;
      if (lines >= maxLines) {                       // out of room: mark the cut
        char* last = out + (size_t)(maxLines - 1) * lineCap;
        size_t L = strlen(last);
        while (L > 0 && (((uint8_t)last[L - 1]) & 0xC0) == 0x80) L--;
        if (L > 0) L--;
        if (L + 3 < lineCap) { last[L] = '.'; last[L + 1] = '.'; last[L + 2] = '\0'; }
        return maxLines;
      }
      len = 0;
      out[(size_t)lines * lineCap] = '\0';
      continue;                                      // retry this character on the new line
    }
    len += cl;
    i += cl;
  }
  if (len > 0) lines++;
  return lines;
}

void gfxBindTft() { u8g2.begin(tft); }

void gfxBegin() {
  tft.init(240, 320);
  tft.setRotation(LCD_ROTATION);
  tft.fillScreen(C_BLACK);
  u8g2.begin(tft);
}

// ---------------- Icons ----------------
// iPhone-style battery: outlined body, nub on the right, inner fill that
// follows the percentage. Green + bolt while charging, red at <= 20 %.
void drawBatteryIcon(int x, int y, int w, int h, uint8_t percent, bool charging, bool full) {
  const int r = max(2, h / 4);
  const uint16_t outline = RGB565(120, 120, 126);
  const int nubW = max(2, h / 6);
  const int nubH = max(4, h * 4 / 10);

  tft.fillRoundRect(x, y, w, h, r, C_TRACK);                       // track
  tft.drawRoundRect(x, y, w, h, r, outline);                       // outline
  tft.fillRect(x + w, y + (h - nubH) / 2, nubW, nubH, outline);    // nub

  const int pad = 2;
  const int innerW = w - pad * 2;
  const int innerH = h - pad * 2;
  int fillW = (int)percent * innerW / 100;
  if (percent > 0 && fillW < 3) fillW = 3;
  uint16_t color = C_WHITE;
  if (charging || full) color = C_GREEN;
  else if (percent <= 20) color = C_RED;
  if (fillW > 0) {
    tft.fillRoundRect(x + pad, y + pad, fillW, innerH, max(1, r - pad), color);
  }

  if (charging) {                                                   // lightning bolt
    const int u = max(1, h / 12);
    const int cx = x + w / 2, cy = y + h / 2;
    const int16_t p0x = cx + 2 * u, p0y = cy - 5 * u;
    const int16_t p1x = cx - 3 * u, p1y = cy + 1 * u;
    const int16_t p2x = cx,         p2y = cy + 1 * u;
    const int16_t p3x = cx - 2 * u, p3y = cy + 5 * u;
    const int16_t p4x = cx + 3 * u, p4y = cy - 1 * u;
    const int16_t p5x = cx,         p5y = cy - 1 * u;
    const uint16_t bolt = (percent > 50) ? C_BLACK : C_WHITE;
    tft.fillTriangle(p0x, p0y, p1x, p1y, p2x, p2y, bolt);
    tft.fillTriangle(p0x, p0y, p2x, p2y, p5x, p5y, bolt);
    tft.fillTriangle(p2x, p2y, p3x, p3y, p4x, p4y, bolt);
    tft.fillTriangle(p2x, p2y, p4x, p4y, p5x, p5y, bolt);
  }
}

void drawBluetoothIcon(int x, int y, uint16_t color) {
  // Bluetooth rune inside a 7 x 12 box
  tft.drawLine(x + 0, y + 3, x + 6, y + 9, color);
  tft.drawLine(x + 6, y + 9, x + 3, y + 12, color);
  tft.drawLine(x + 3, y + 12, x + 3, y + 0, color);
  tft.drawLine(x + 3, y + 0, x + 6, y + 3, color);
  tft.drawLine(x + 6, y + 3, x + 0, y + 9, color);
}

void drawIcon(int x, int y, const uint8_t* alpha, uint16_t bg, uint16_t fg) {
  uint16_t buf[16 * 16];
  const int br = (bg >> 11) & 31, bgc = (bg >> 5) & 63, bb = bg & 31;
  const int fr = (fg >> 11) & 31, fgc = (fg >> 5) & 63, fb = fg & 31;
  for (int i = 0; i < 16 * 16; i++) {
    const int a = alpha[i];
    const int r = br + ((fr - br) * a) / 255;
    const int g = bgc + ((fgc - bgc) * a) / 255;
    const int b = bb + ((fb - bb) * a) / 255;
    buf[i] = (r << 11) | (g << 5) | b;
  }
  tft.startWrite();
  tft.setAddrWindow(x, y, 16, 16);
  tft.writePixels(buf, 16 * 16, true, false);
  tft.endWrite();
}

// ---------------- Translucent shapes ----------------
static uint16_t bgPixelAt(int x, int y) {
  if (wallpaper && wallpaperEnabled) return wallpaper[(size_t)y * SCREEN_W + x];
  return lerp565(bgTop, bgBottom, y, SCREEN_H - 1);
}

static inline uint16_t mix565(uint16_t base, uint16_t top, int a) {
  const int br = (base >> 11) & 31, bg = (base >> 5) & 63, bb = base & 31;
  const int tr = (top >> 11) & 31, tg = (top >> 5) & 63, tb = top & 31;
  return ((br + (tr - br) * a / 255) << 11) | ((bg + (tg - bg) * a / 255) << 5) | (bb + (tb - bb) * a / 255);
}

void fillRoundRectBlend(int x, int y, int w, int h, int r, uint16_t color, uint8_t alpha) {
  if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > SCREEN_W || y + h > SCREEN_H) return;
  static uint16_t line[SCREEN_W];
  if (r * 2 > h) r = h / 2;
  tft.startWrite();
  for (int row = 0; row < h; row++) {
    float dy = 0;
    if (row < r) dy = r - row - 0.5f;
    else if (row >= h - r) dy = row - (h - r) + 0.5f;
    const int inset = dy > 0 ? r - (int)(sqrtf((float)r * r - dy * dy) + 0.5f) : 0;
    const int span = w - 2 * inset;
    if (span <= 0) continue;
    for (int i = 0; i < span; i++) line[i] = mix565(bgPixelAt(x + inset + i, y + row), color, alpha);
    tft.setAddrWindow(x + inset, y + row, span, 1);
    tft.writePixels(line, span, true, false);
  }
  tft.endWrite();
}

void drawIconGlass(int x, int y, const uint8_t* mask, uint16_t fg, uint16_t glass, uint8_t glassAlpha) {
  uint16_t buf[16 * 16];
  for (int j = 0; j < 16; j++) {
    for (int i = 0; i < 16; i++) {
      const uint16_t base = mix565(bgPixelAt(x + i, y + j), glass, glassAlpha);
      buf[j * 16 + i] = mix565(base, fg, mask[j * 16 + i]);
    }
  }
  tft.startWrite();
  tft.setAddrWindow(x, y, 16, 16);
  tft.writePixels(buf, 16 * 16, true, false);
  tft.endWrite();
}
