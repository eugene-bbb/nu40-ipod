// Background themes for every screen except the home wallpaper.
#pragma once
#include <Arduino.h>

int         themeCount();
const char* themeName(int i);
uint16_t    themeTop(int i);
uint16_t    themeBottom(int i);
int         themeIndex();
void        themeSet(int i);        // apply now (live preview)
void        themeCommit();          // keep it: save to flash and tell the app
bool        themeTakeChanged();     // the app changed the theme
void        themeBegin();
