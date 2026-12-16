/**
 * @file BatteryLut.h
 * @brief NU40DK measurement-derived battery conversion LUT.
 */

#ifndef BATTERY_LUT_H_
#define BATTERY_LUT_H_

#include <Arduino.h>

uint16_t batteryLutAdcToVoltageMv(int16_t adcAverage);
uint8_t batteryLutAdcToPercent(int16_t adcAverage);

#endif
