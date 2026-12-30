// Spotify through the iPhone app: the device asks for lists and says what to play, the app talks to Spotify.
#pragma once
#include <Arduino.h>
#include "Media.h"

#define SP_MAX 40
enum { SP_UNKNOWN = -1, SP_NO_ID = 0, SP_LOGGED_OUT = 1, SP_READY = 2 };
struct SpItem { char title[58]; char sub[34]; };

void spBegin();
void spSource(bool apple);                        // the same requests and replies for Apple Music (tags A.. instead of S..)
int  spStatus();                                  // SP_*
void spAskStatus();
// lists: 0 playlists, 1 liked songs, 2 recent, 3 podcasts, 4 albums, 5 episodes of podcast #arg
void spRequestList(int kind, int arg);
bool spListLoading();
bool spListTimedOut();
int  spListKind();
int  spListCount();
const SpItem& spItem(int i);
void spPlay(int kind, int idx);
void spCommand(const char* cmd);                  // toggle next prev shuffle volup voldown
void spWatch(bool on);                            // ask for "now playing" every 2 s
void spPoll();
bool spNowFresh();                                // a recent answer with a track in it
bool spNowAnswered();                             // a recent answer (maybe "nothing playing")
const MediaInfo& spNow();
bool spTakeError(char* out, size_t cap);
int  spPhoneVolume();                             // iPhone output volume 0..100 (-1 = unknown)
uint32_t spPhoneVolumeAt();                       // millis() of the last report
const char* spRecentError();                      // the last error text if it is less than a minute old
// album cover (104 x 104 RGB565) sent by the phone
#define SP_COVER 104
bool spCoverValid();
uint32_t spCoverRev();
const uint16_t* spCoverPixels();
