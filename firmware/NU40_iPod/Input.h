// Rotary encoder + 5-way buttons -> event queue.
#pragma once
#include <Arduino.h>

enum InputEvent : uint8_t {
  EV_NONE = 0,
  EV_CW,        // encoder clockwise
  EV_CCW,       // encoder counter-clockwise
  EV_OK,        // center, short press (fires on release)
  EV_OK_LONG,   // center held >= LONG_PRESS_MS
  EV_UP,
  EV_DOWN,
  EV_LEFT,
  EV_RIGHT,
  EV_VOL_UP,    // knob turned clockwise while OK is held (volume, works on every screen)
  EV_VOL_DOWN,
};

void inputBegin();
void inputPoll();                 // call every loop()
InputEvent inputNext();           // EV_NONE when the queue is empty
bool inputHeld(uint8_t pin);      // raw "is this button down right now"
void inputFlushEncoder();         // drop pending knob turns
