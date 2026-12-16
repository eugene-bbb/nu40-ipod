// Battery monitor: SAADC/EasyDMA measurement (from Arduino-Battery_ADC_DMA)
// + smoothing, USB (VBUS) based charge detection.
#pragma once
#include <Arduino.h>

struct BatteryState {
  bool     valid;      // false until the first measurement
  uint16_t mv;         // filtered battery voltage (mV)
  uint8_t  percent;    // 0..100
  bool     usb;        // VBUS present (USB-C plugged in)
  bool     charging;   // usb && not full
  bool     full;       // usb && voltage >= BATTERY_FULL_MV
};

void batteryBegin();
// Call from loop(). Returns true when mv/percent/flags changed.
bool batteryPoll();
const BatteryState& batteryGet();
// bit0 usb, bit1 charging, bit2 full  (same layout as the BAT message)
uint8_t batteryFlags();
