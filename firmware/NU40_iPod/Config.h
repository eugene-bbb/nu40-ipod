// ============================================================
// NU40 iPod - shared configuration (pins, sizes, colors)
// Pin map is identical to NU40_Ebook_Reader (see its README).
// ============================================================
#pragma once
#include <Arduino.h>

#define FW_VERSION    "0.1.0"
#define PROTO_VERSION 1

// ---------------- Pins ----------------
#define TFT_RST    5
#define TFT_DC     4
#define TFT_CS     3

#define ENCA       35
#define ENCB       36
#define SW_CENTER  37
#define SW_DOWN    38
#define SW_RIGHT   39
#define SW_UP      40
#define SW_LEFT    41

// ---------------- Display ----------------
#define LCD_ROTATION   1        // landscape, flipped (same as the e-book reader)
// Wallpaper: raw RGB565 pixels kept in flash, in an area the sketch never grows into
// (the sketch must stay below WALLPAPER_HDR_ADDR - 0x26000 = 495 KB; it is ~260 KB now).
#define WALLPAPER_HDR_ADDR  0xA0000UL       // one 4 KB page: header
#define WALLPAPER_PIX_ADDR  0xA1000UL       // 320 x 240 x 2 bytes = 153600
// Vocabulary: raw flash too (sketch < 0xA0000, wallpaper 0xA0000..0xC6800, LittleFS from 0xED000).
#define VOCAB_PROG_ADDR   0xC7000UL   // study progress, 5 pages
#define VOCAB_PROG_SIZE   0x6000UL
#define VOCAB_DATA_ADDR   0xCD000UL   // packed word set, up to 0xED000 (LittleFS)
#define VOCAB_DATA_SIZE   0x20000UL
#define SCREEN_W       320
#define SCREEN_H       240
#define STATUS_H       26       // status bar height

// ---------------- Input ----------------
#define REVERSE_ENCODER  0               // 1 = flip the knob's turning direction
// The ANO encoder board is mounted rotated by 180 degrees: UP/DOWN and
// LEFT/RIGHT swap places (the knob itself turns the same way). Set to 0 if
// the board is mounted in the original orientation.
#define ENCODER_BOARD_ROTATED_180  1
// Physical button that means "left / back" (used for the boot-time bond reset)
#define SW_BACK_PIN  (ENCODER_BOARD_ROTATED_180 ? SW_RIGHT : SW_LEFT)
#define ENCODER_STEPS    2
#define DEBOUNCE_MS      20
#define LONG_PRESS_MS    700

// ---------------- Battery ----------------
#define BATTERY_PERIOD_MS     3000   // one ADC measurement every 3 s
#define BATTERY_FULL_MV       4150   // USB connected and >= this -> "full"
#define CHARGE_V_OFFSET_MV    0      // voltage read while charging is a bit high; tune after measuring
#define BATTERY_MEDIAN_N      5

// ---------------- Link ----------------
#define BLE_DEVICE_NAME       "NU40 iPod"
#define LINK_BAT_REPORT_MS    10000

// ---------------- Colors (RGB565) ----------------
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))

#define C_WHITE     0xFFFF
#define C_BLACK     0x0000
#define C_TEXT      RGB565(245, 245, 247)
#define C_SUBTEXT   RGB565(174, 174, 178)
#define C_FAINT     RGB565(99, 99, 102)
#define C_TRACK     RGB565(72, 72, 76)
#define C_GREEN     RGB565(48, 209, 88)
#define C_RED       RGB565(255, 69, 58)
#define C_BLUE      RGB565(10, 132, 255)
#define C_YELLOW    RGB565(255, 214, 10)
#define C_ORANGE    RGB565(255, 159, 10)
#define C_PURPLE    RGB565(191, 90, 242)
#define C_PINK      RGB565(255, 55, 95)
#define C_TEAL      RGB565(64, 200, 224)
#define C_SEL       RGB565(58, 58, 74)
