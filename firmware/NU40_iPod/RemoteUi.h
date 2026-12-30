// Remote for whatever music app the iPhone is playing (YouTube Music, ...): Bluetooth media keys.
#pragma once
#include <Arduino.h>
#include "Input.h"

void remoteUiEnter();
bool remoteUiEvent(InputEvent e);     // true = back to the main menu
void remoteUiVolume(int delta);       // knob, with or without OK held
void remoteUiUpdate();                // every loop while on this screen
void remoteUiRedraw();
