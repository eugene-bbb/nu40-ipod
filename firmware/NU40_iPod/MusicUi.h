// Music screen: now playing (any app) + remote control through AMS.
#pragma once
#include <Arduino.h>
#include "Input.h"

void musicUiSource(bool apple);        // which app the screens are: Spotify or Apple Music (set before entering)
void musicUiEnter();
bool musicUiEvent(InputEvent e);      // true = back to the main menu
void musicUiEncoder(int delta);       // volume
void musicUiVolume(int delta);        // volume in every sub-screen (OK held + knob)
void musicUiUpdate();                 // every loop while on this screen
void musicUiRedraw();
void musicUiLeave();                  // stop asking the phone for the playing song
