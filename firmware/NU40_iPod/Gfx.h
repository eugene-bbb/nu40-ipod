// Display + text helpers + wallpaper background.
#pragma once
#include <Arduino.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <U8g2_for_Adafruit_GFX.h>

extern Adafruit_ST7789 tft;
extern U8G2_FOR_ADAFRUIT_GFX u8g2;

// Fonts
extern const uint8_t* const FONT_KO;       // 16 px, Hangul + Latin
extern const uint8_t* const FONT_KO_SMALL; // 6x10, Latin only
extern const uint8_t* const FONT_BOLD;     // helvetica bold 10 px
extern const uint8_t* const FONT_BOLD_BIG; // helvetica bold 24 px
extern const uint8_t* const FONT_CLOCK;
extern const uint8_t* const FONT_JA;    // Japanese (kana + kanji)
extern const uint8_t* const FONT_ZH;    // Chinese
extern const uint8_t* const FONT_EXT;   // Latin extended (accents: es, fr, de ...)    // 58 px digits

void gfxBegin();

// ----- Wallpaper (Phase 1 will add bitmap wallpapers behind the same calls) -----
void bgSetGradient(uint16_t top, uint16_t bottom);
void bgFill(int x, int y, int w, int h);   // repaint this rectangle with the wallpaper
void bgSetWallpaper(const uint16_t* pixels320x240);   // null = gradient
void bgSetWallpaperEnabled(bool on);                  // the wallpaper is only used on the home screen

// ----- Text -----
// y is the text BASELINE. Returns the drawn width.
int  textDraw(int x, int y, const char* s, uint16_t color, const uint8_t* font);
int  textWidth(const char* s, const uint8_t* font);
void textCenter(int cx, int y, const char* s, uint16_t color, const uint8_t* font);
void textRight(int rx, int y, const char* s, uint16_t color, const uint8_t* font);
// Copy s into out, cutting it (with "..") so that it is at most maxW pixels wide.
void textFit(const char* s, int maxW, const uint8_t* font, char* out, size_t cap);
// Word-wrap by pixel width into out[maxLines][lineCap]; returns the number of lines.
int  textWrap(const char* s, int maxW, const uint8_t* font, char* out, size_t lineCap, int maxLines);
// The e-book reader binds u8g2 to off-screen canvases; call this before drawing text on the display.
void gfxBindTft();

// ----- Shapes -----
void drawBatteryIcon(int x, int y, int w, int h, uint8_t percent, bool charging, bool full);
void drawBluetoothIcon(int x, int y, uint16_t color);   // 7 x 12
// Translucent rounded rectangle: tints whatever the background (wallpaper or theme) shows there.
void fillRoundRectBlend(int x, int y, int w, int h, int r, uint16_t color, uint8_t alpha);
// Same glass tint underneath, with a 16x16 glyph on top (fg colour through an 8-bit alpha mask).
void drawIconGlass(int x, int y, const uint8_t* alpha, uint16_t fg, uint16_t glass, uint8_t glassAlpha);
// 16x16 white glyph from an 8-bit alpha mask, blended over the tile colour bg.
void drawIcon(int x, int y, const uint8_t* alpha, uint16_t bg, uint16_t fg = 0xFFFF);
