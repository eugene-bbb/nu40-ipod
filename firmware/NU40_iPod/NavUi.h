// Map screen: favorite destinations -> transit routes -> step-by-step guidance (the phone searches and follows the position).
#pragma once
#include <Arduino.h>
#include "Input.h"

void navBegin();                      // register the phone messages
void navUiEnter();
bool navUiEvent(InputEvent e);        // true = back to the main menu
void navUiEncoder(int delta);
void navUiUpdate();
void navUiRedraw();
void navUiLeave();
