#include "Battery.h"
#include "Config.h"
#include "BatteryLut.h"
#include "BatterySaadcDma.h"
#include <nrf.h>
#include <nrf_soc.h>
#include <nrf_sdm.h>

static BatteryState state = {false, 0, 0, false, false, false};
static uint16_t mvHist[BATTERY_MEDIAN_N];
static uint8_t  histCount = 0;
static uint8_t  histPos = 0;
static uint32_t lastPollMs = 0;
static bool     lastUsb = false;
static uint8_t  shownPercent = 0;       // value with hysteresis applied

// VBUS (USB-C power) detect. With the SoftDevice running the POWER block must
// be read through the SoftDevice API.
static bool vbusPresent() {
  uint8_t sdEnabled = 0;
  sd_softdevice_is_enabled(&sdEnabled);
  uint32_t reg = 0;
  if (sdEnabled) {
    if (sd_power_usbregstatus_get(&reg) != NRF_SUCCESS) return false;
  } else {
    reg = NRF_POWER->USBREGSTATUS;
  }
  return (reg & POWER_USBREGSTATUS_VBUSDETECT_Msk) != 0;
}

static uint16_t median(const uint16_t* v, uint8_t n) {
  uint16_t t[BATTERY_MEDIAN_N];
  for (uint8_t i = 0; i < n; i++) t[i] = v[i];
  for (uint8_t i = 1; i < n; i++) {                 // insertion sort (n is tiny)
    uint16_t x = t[i];
    int8_t j = i - 1;
    while (j >= 0 && t[j] > x) { t[j + 1] = t[j]; j--; }
    t[j + 1] = x;
  }
  return t[n / 2];
}

void batteryBegin() {
  batterySaadcDmaBegin();
  lastPollMs = millis() - BATTERY_PERIOD_MS;        // measure on the first poll
}

bool batteryPoll() {
  uint32_t now = millis();
  if ((uint32_t)(now - lastPollMs) < BATTERY_PERIOD_MS) return false;
  lastPollMs = now;

  int16_t adc = 0;
  if (batterySaadcDmaReadAverage(adc) < 0) return false;

  const bool usb = vbusPresent();
  uint16_t mv = batteryLutAdcToVoltageMv(adc);

  // Median filter on voltage.
  mvHist[histPos] = mv;
  histPos = (histPos + 1) % BATTERY_MEDIAN_N;
  if (histCount < BATTERY_MEDIAN_N) histCount++;
  uint16_t mvFiltered = median(mvHist, histCount);

  // Percentage from the filtered voltage (fine LUT interpolation). While
  // charging the pack voltage reads a little high, CHARGE_V_OFFSET_MV
  // compensates once it has been measured.
  int32_t vForPercent = (int32_t)mvFiltered - (usb ? CHARGE_V_OFFSET_MV : 0);
  uint8_t pct = batteryLutVoltageToPercentFine(vForPercent);

  // Hysteresis: while discharging the number only goes down, while charging
  // it only goes up. On a plug/unplug the reference restarts from the reading.
  if (!state.valid || usb != lastUsb) {
    shownPercent = pct;
  } else if (usb) {
    if (pct > shownPercent) shownPercent = pct;
  } else {
    if (pct < shownPercent) shownPercent = pct;
  }
  lastUsb = usb;

  BatteryState next;
  next.valid    = true;
  next.mv       = mvFiltered;
  next.percent  = shownPercent;
  next.usb      = usb;
  next.full     = usb && mvFiltered >= BATTERY_FULL_MV;
  next.charging = usb && !next.full;
  if (next.full) next.percent = 100;

  bool changed = !state.valid || next.mv / 10 != state.mv / 10 ||
                 next.percent != state.percent || next.usb != state.usb ||
                 next.charging != state.charging || next.full != state.full;
  state = next;
  return changed;
}

const BatteryState& batteryGet() { return state; }

uint8_t batteryFlags() {
  return (state.usb ? 1 : 0) | (state.charging ? 2 : 0) | (state.full ? 4 : 0);
}
