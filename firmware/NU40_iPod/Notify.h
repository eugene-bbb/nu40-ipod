// iPhone notifications on the device (ANCS) with an on-device filter.
//
// The device subscribes to the iPhone's Apple Notification Center Service,
// reads app id / title / subtitle / message of every new notification and
// shows only what the filter allows. The filter is edited from the app
// ("NF ..." messages) and kept in flash, so it works without the app running.
#pragma once
#include <Arduino.h>

struct NotifEntry {
  uint32_t uid;
  uint8_t  category;          // ANCS category (1 = incoming call)
  bool     unread;
  bool     silent;            // allowed, but inside the do-not-disturb window
  int16_t  minuteOfDay;       // -1 when the clock is not set
  char     appId[40];
  char     appName[20];
  char     title[48];
  char     subtitle[40];
  char     message[104];
};

enum NotifEvent : uint8_t { NE_NONE = 0, NE_NEW, NE_CALL_START, NE_CALL_END };

void notifyBegin();
void notifyAdvertise();                 // add the ANCS solicitation to the advertising packet (after notifyBegin)                       // after Bluefruit.begin()
void notifyOnSecured(uint16_t connHdl);   // link became encrypted -> (re)subscribe to ANCS
void notifyOnDisconnect();
void notifyPoll();                        // call every loop(): filter, SEEN reports, ANCS retry

NotifEvent notifyNextEvent(NotifEntry& out);   // out is filled for NE_NEW / NE_CALL_*

// History of allowed notifications, newest first.
int               notifyCount();
const NotifEntry& notifyAt(int i);
int               notifyUnread();
void              notifyMarkAllRead();
bool              notifyActive();         // ANCS subscription is up

void notifyDeclineCall(uint32_t uid);     // "reject" on the iPhone
