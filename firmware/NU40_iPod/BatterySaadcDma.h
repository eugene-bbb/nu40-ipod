/**
 * @file BatterySaadcDma.h
 * @brief nRF52840 SAADC EasyDMA battery acquisition.
 */

#ifndef BATTERY_SAADC_DMA_H_
#define BATTERY_SAADC_DMA_H_

#include <Arduino.h>

static constexpr uint8_t BATTERY_ADC_DMA_SAMPLE_COUNT = 16U;

int batterySaadcDmaBegin();
int batterySaadcDmaReadAverage(int16_t &average);

#endif
