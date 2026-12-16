#include "Clock.h"

static bool     valid = false;
static uint32_t baseLocalEpoch = 0;   // local time (epoch + tz) at baseMillis
static uint32_t baseMillis = 0;

void clockSet(uint32_t epochUtc, int16_t tzOffsetMin) {
  baseLocalEpoch = (uint32_t)((int64_t)epochUtc + (int64_t)tzOffsetMin * 60);
  baseMillis = millis();
  valid = true;
}

bool clockValid() { return valid; }

// Days since 1970-01-01 -> civil date (Howard Hinnant's algorithm).
static void civilFromDays(int32_t z, int& y, int& m, int& d) {
  z += 719468;
  const int32_t era = (z >= 0 ? z : z - 146096) / 146097;
  const uint32_t doe = (uint32_t)(z - era * 146097);
  const uint32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = (int)yoe + era * 400;
  const uint32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const uint32_t mp = (5 * doy + 2) / 153;
  d = (int)(doy - (153 * mp + 2) / 5 + 1);
  m = (int)(mp < 10 ? mp + 3 : mp - 9);
  if (m <= 2) y++;
}

void clockNow(ClockTime& t) {
  // Re-base regularly so millis() wrap-around (49 days) never matters.
  uint32_t elapsed = millis() - baseMillis;
  uint32_t secs = elapsed / 1000;
  if (secs >= 3600) {
    baseLocalEpoch += secs;
    baseMillis += secs * 1000;
    elapsed = millis() - baseMillis;
    secs = elapsed / 1000;
  }
  uint32_t local = baseLocalEpoch + secs;

  int32_t days = (int32_t)(local / 86400);
  uint32_t rem = local % 86400;
  civilFromDays(days, t.year, t.month, t.day);
  t.hour = rem / 3600;
  t.minute = (rem % 3600) / 60;
  t.second = rem % 60;
  t.weekday = (days + 4) % 7;     // 1970-01-01 was a Thursday
}

uint32_t clockEpoch() {
  const uint32_t secs = (millis() - baseMillis) / 1000;
  return baseLocalEpoch + secs;
}
