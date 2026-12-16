/**
 * @file BatteryLut.h
 * @brief NU40DK measurement-derived battery conversion LUT.
 */

#ifndef BATTERY_LUT_H_
#define BATTERY_LUT_H_

#include <Arduino.h>

uint16_t batteryLutAdcToVoltageMv(int16_t adcAverage);
uint8_t batteryLutAdcToPercent(int16_t adcAverage);

/* Added for NU40_iPod: continuous 0..100 % (interpolated between LUT steps). */
uint8_t batteryLutAdcToPercentFine(int16_t adcAverage);
/* Same, but from a (filtered) battery voltage in mV. */
uint8_t batteryLutVoltageToPercentFine(int32_t voltageMv);

#endif
