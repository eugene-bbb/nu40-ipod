// Bluetooth media keys (HID consumer control): volume and play / pause / next / previous for whatever the iPhone is playing.
#pragma once
#include <Arduino.h>

#define HK_VOL_UP    0x00E9
#define HK_VOL_DOWN  0x00EA
#define HK_MUTE      0x00E2
#define HK_PLAYPAUSE 0x00CD
#define HK_NEXT      0x00B5
#define HK_PREV      0x00B6

void hidBegin();                 // before advertising starts
void hidKey(uint16_t usage);     // queue one key press
void hidPoll();                  // every loop()

// Volume: knob steps become media keys; the level shown is the iPhone's real volume (reported by the app)
// moved locally by each step until the next report arrives.
void  volStep(int dir);          // +1 / -1
float volLevel();                // 0..100, -1 = unknown
uint32_t volChangedAt();         // millis() of the last change (local or reported)
void  volSync();                 // every loop(): adopt the phone's report
