// Vocabulary study screens on the device: flash cards, multiple choice, O/X, list, statistics.
#pragma once
#include <Arduino.h>
#include "Input.h"

void vocabUiEnter();                    // show the vocabulary menu
bool vocabUiEvent(InputEvent e);        // true = leave to the main menu
void vocabUiEncoder(int delta);         // knob (+ = clockwise)
void vocabUiUpdate();                   // call every loop while on this screen
void vocabUiLeave();                    // leaving for good (saves progress)
void vocabUiRedraw();
