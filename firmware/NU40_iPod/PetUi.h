// Tamagotchi screen: the pet in its room, care buttons, a small guessing game.
#pragma once
#include <Arduino.h>
#include "Input.h"

void petUiEnter();
bool petUiEvent(InputEvent e);       // true = back to the main menu
void petUiEncoder(int delta);
void petUiUpdate();                  // every loop while on this screen
void petUiLeave();                   // frees the scene buffer, saves
void petUiRedraw();
