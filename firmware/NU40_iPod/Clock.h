// Wall clock: the phone sends epoch + timezone offset, we count with millis().
#pragma once
#include <Arduino.h>

struct ClockTime {
  int year, month, day;     // month 1..12
  int hour, minute, second;
  int weekday;              // 0 = Sunday
};

void clockSet(uint32_t epochUtc, int16_t tzOffsetMin);
bool clockValid();
void clockNow(ClockTime& t);   // valid only if clockValid()
uint32_t clockEpoch();      // local wall clock in seconds (valid only if clockValid())
