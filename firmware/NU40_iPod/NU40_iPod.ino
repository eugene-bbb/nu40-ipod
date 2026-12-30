// ============================================================
// NU40 iPod  -  wireless (BLE) companion firmware for the iPhone app
//
//   NU40 DK (nRF52840) + 2.0" ST7789 TFT (320x240) + ANO rotary encoder
//
//  Phase 0 : BLE link, time sync, battery gauge (iPhone style), home, menu
//  Next    : wallpaper / widgets, e-book over BLE, vocabulary, tamagotchi,
//            Spotify remote, transit arrival info
//
//  Protocol: see docs/PROTOCOL.md
//  Hold LEFT while powering on to erase the stored pairing (bond) info.
// ============================================================
#include <Arduino.h>
#include "Config.h"
#include "Input.h"
#include "Gfx.h"
#include "Battery.h"
#include "Link.h"
#include "Notify.h"
#include "Wallpaper.h"
#include "HomeData.h"
#include "Theme.h"
#include "Vocab.h"
#include "Pet.h"
#include "Media.h"
#include "Spotify.h"
#include "Hid.h"
#include "NavUi.h"
#include "Ui.h"

void setup() {
  Serial.begin(115200);                 // debug log only (USB)

  // The DK's four green LEDs sit behind inverters, so they light on LOW, and the board package leaves the pins LOW.
  // Drive them HIGH: nothing here uses them and lit LEDs only drain the battery.
  const uint8_t boardLeds[] = {PIN_LED1, PIN_LED2, PIN_LED3, PIN_LED4};
  for (uint8_t pin : boardLeds) digitalWrite(pin, HIGH);

  inputBegin();
  delay(30);
  const bool clearBonds = inputHeld(SW_BACK_PIN);

  gfxBegin();
  batteryBegin();
  wallpaperBegin();
  bgSetWallpaper(wallpaperPixels());
  homeDataBegin();
  themeBegin();
  vocabBegin();
  petBegin();
  mediaBegin();
  spBegin();
  navBegin();
  linkBegin(clearBonds);
  uiBegin(clearBonds);
}

void loop() {
  inputPoll();
  int knob = 0, vol = 0;                                   // merge queued knob detents into one step
  for (InputEvent e = inputNext(); e != EV_NONE; e = inputNext()) {
    if (e == EV_VOL_UP)   vol++;
    else if (e == EV_VOL_DOWN) vol--;
    else if (e == EV_CW)       knob++;
    else if (e == EV_CCW) knob--;
    else                  uiHandle(e);
  }
  uiEncoder(knob);
  if (vol) uiVolume(vol);

  linkPoll();
  notifyPoll();
  mediaPoll();
  spPoll();
  hidPoll();
  volSync();
  homePoll();
  vocabPoll();
  petPoll();
  if (themeTakeChanged()) uiRedraw();
  if (wallpaperTakeChanged()) { bgSetWallpaper(wallpaperPixels()); uiRedraw(); }

  if (batteryPoll()) {
    linkSendBattery();
    uiBatteryChanged();
  }

  uiUpdate();
  delay(5);
}
