// BLE link to the iPhone app (Nordic UART service as a byte stream).
// See docs/PROTOCOL.md.
#pragma once
#include <Arduino.h>

// Extra message handlers (later phases register theirs here).
// Return true if the message was handled.  `args` is the rest of the line.
typedef bool (*LinkHandler)(const char* tag, char* args);

void linkBegin(bool clearBonds);
void linkPoll();                       // call every loop()
bool linkConnected();
uint16_t linkConnHandle();             // BLE connection handle (0xFFFF = none)                  // a phone is connected
bool linkReady();                      // connected AND notifications enabled
void linkAddHandler(LinkHandler h);
void linkSendf(const char* fmt, ...);  // sends one line (adds '\n')
void linkSendBattery();                // BAT message + Battery Service value

// Send one command line and wait for a reply that ends with 0x03 (the same
// request/response style the USB e-book reader used). Blocks up to timeoutMs.
// The reply (without the 0x03) is stored in buf; returns false on timeout/disconnect.
bool linkRequest(const char* cmd, char* buf, uint16_t cap, uint16_t& len, uint32_t timeoutMs);
