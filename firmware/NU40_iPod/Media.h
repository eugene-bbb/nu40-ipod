// Music remote: the iPhone's Apple Media Service (AMS) tells us what is playing (Spotify, Apple Music,
// podcasts ... any app) and accepts play / pause / next / previous / volume commands.
#pragma once
#include <Arduino.h>

struct MediaInfo {
  bool     active;              // AMS is up on this link
  char     player[28];          // "Spotify", "Music" ...
  char     title[100];
  char     artist[68];
  char     album[68];
  uint8_t  state;               // 0 paused, 1 playing, 2 rewinding, 3 forwarding
  float    rate;
  float    elapsed;             // seconds at elapsedAtMs
  uint32_t elapsedAtMs;
  float    duration;            // seconds (0 = unknown / live)
  float    volume;              // 0..1
  uint8_t  shuffle, repeat;     // 0 off, 1 one, 2 all
  uint32_t rev;                 // grows whenever anything changed
};

enum MediaCmd : uint8_t {
  MC_PLAY = 0, MC_PAUSE, MC_TOGGLE, MC_NEXT, MC_PREV, MC_VOL_UP, MC_VOL_DOWN, MC_REPEAT, MC_SHUFFLE, MC_SKIP_FWD, MC_SKIP_BACK
};

void mediaBegin();
void mediaAdvertise();                     // AMS service solicitation in the scan response (after mediaBegin)
void mediaOnSecured(uint16_t connHdl);
void mediaOnDisconnect();
void mediaPoll();                          // every loop()
const MediaInfo& mediaInfo();
float mediaPosition();                     // current playback position in seconds (extrapolated)
bool mediaCommand(MediaCmd c);
int  mediaTriesLeft();                     // >0 while still looking for the service
bool mediaGaveUp();
