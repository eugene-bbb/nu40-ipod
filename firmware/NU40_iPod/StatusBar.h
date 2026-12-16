// iPhone-style status bar: (clock | link text) ........ [BT] 87% [battery]
#pragma once
#include <Arduino.h>

enum StatusLeft : uint8_t { LEFT_CLOCK, LEFT_LINK_TEXT };

void statusBarDraw(StatusLeft left);   // full repaint (repaints the wallpaper behind it)
void statusBarUpdate();                // call every loop(): repaints only when something changed
