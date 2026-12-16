// Wallpaper stored in flash and received over BLE ("WP ..." messages).
#pragma once
#include <Arduino.h>

void wallpaperBegin();
bool wallpaperValid();
const uint16_t* wallpaperPixels();     // 320x240 RGB565 (little endian), memory mapped; null if none
bool wallpaperTakeChanged();           // true once after a new wallpaper arrived or was cleared
