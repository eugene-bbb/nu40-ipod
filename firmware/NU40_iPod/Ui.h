// Screen manager: Home, Menu, Settings (battery / link), "coming soon" stub.
#pragma once
#include <Arduino.h>
#include "Input.h"

void uiBegin(bool bondsCleared);
void uiHandle(InputEvent e);
void uiEncoder(int delta);     // knob turns since the last call (+ = clockwise)
void uiVolume(int delta);       // OK held + knob (+ = louder): works on every screen
void uiUpdate();               // call every loop()
void uiBatteryChanged();       // battery state changed
void uiRedraw();                // repaint the current screen (new wallpaper)
