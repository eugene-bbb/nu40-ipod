/**
 * @file BatteryLut.cpp
 * @brief NU40DK measurement-derived ADC-to-voltage and level conversion.
 *
 * Values are copied unchanged from the supplied Zephyr battery_lut.c.
 */

#include "BatteryLut.h"

static constexpr uint8_t BATTERY_STEP_COUNT = 25U;

struct BatteryLutEntry {
  uint16_t adc;
  uint16_t voltageMv;
};

static const BatteryLutEntry BATTERY_LUT[] = {
    {2332U, 3006U}, {2361U, 3046U}, {2398U, 3093U}, {2439U, 3157U}, {2475U, 3202U},
    {2513U, 3244U}, {2552U, 3287U}, {2587U, 3339U}, {2630U, 3401U}, {2667U, 3444U},
    {2704U, 3490U}, {2743U, 3554U}, {2780U, 3602U}, {2818U, 3644U}, {2860U, 3696U},
    {2897U, 3743U}, {2937U, 3782U}, {2973U, 3838U}, {3010U, 3895U}, {3048U, 3952U},
    {3089U, 4001U}, {3127U, 4044U}, {3159U, 4091U}, {3198U, 4134U}, {3238U, 4197U},
};

static const uint16_t BATTERY_BOUNDARIES[] = {
    2300U, 2379U, 2418U, 2457U, 2494U, 2532U, 2569U, 2608U, 2648U, 2685U, 2723U, 2761U,
    2799U, 2839U, 2878U, 2917U, 2955U, 2991U, 3029U, 3068U, 3108U, 3143U, 3178U, 3270U,
};

static_assert(sizeof(BATTERY_LUT) / sizeof(BATTERY_LUT[0]) == BATTERY_STEP_COUNT,
              "Battery LUT entry count must remain 25");

static_assert(sizeof(BATTERY_BOUNDARIES) / sizeof(BATTERY_BOUNDARIES[0]) == BATTERY_STEP_COUNT - 1U,
              "Battery boundary count must remain 24");

static uint8_t batteryLutAdcToStep(int16_t adcAverage)
{
  for (uint8_t i = 0U; i < sizeof(BATTERY_BOUNDARIES) / sizeof(BATTERY_BOUNDARIES[0]); ++i) {
    if ((int32_t)adcAverage < (int32_t)BATTERY_BOUNDARIES[i]) {
      return i;
    }
  }

  return BATTERY_STEP_COUNT - 1U;
}

uint16_t batteryLutAdcToVoltageMv(int16_t adcAverage)
{
  const size_t count = sizeof(BATTERY_LUT) / sizeof(BATTERY_LUT[0]);
  const size_t last = count - 1U;

  if ((int32_t)adcAverage <= (int32_t)BATTERY_LUT[0].adc) {
    return BATTERY_LUT[0].voltageMv;
  }

  if ((int32_t)adcAverage >= (int32_t)BATTERY_LUT[last].adc) {
    return BATTERY_LUT[last].voltageMv;
  }

  for (size_t i = 1U; i < count; ++i) {
    const BatteryLutEntry &lower = BATTERY_LUT[i - 1U];
    const BatteryLutEntry &upper = BATTERY_LUT[i];

    if ((int32_t)adcAverage <= (int32_t)upper.adc) {
      const int32_t adcSpan = (int32_t)upper.adc - (int32_t)lower.adc;
      const int32_t adcOffset = (int32_t)adcAverage - (int32_t)lower.adc;
      const int32_t voltageSpan = (int32_t)upper.voltageMv - (int32_t)lower.voltageMv;
      const int32_t interpolated = ((adcOffset * voltageSpan) + (adcSpan / 2)) / adcSpan;

      return (uint16_t)((int32_t)lower.voltageMv + interpolated);
    }
  }

  return BATTERY_LUT[last].voltageMv;
}

uint8_t batteryLutAdcToPercent(int16_t adcAverage)
{
  const uint8_t step = batteryLutAdcToStep(adcAverage);

  return (uint8_t)(((uint16_t)step * 100U + 12U) / 24U);
}

/*
 * Added for NU40_iPod (the LUT and boundaries above are unchanged).
 * The reference batteryLutAdcToPercent() moves in 4 % steps (25 steps).
 * Here the same LUT is interpolated so the on-screen percentage changes
 * smoothly: LUT entry i is i/24 of the range.
 */
uint8_t batteryLutAdcToPercentFine(int16_t adcAverage)
{
  const size_t count = sizeof(BATTERY_LUT) / sizeof(BATTERY_LUT[0]);

  if ((int32_t)adcAverage <= (int32_t)BATTERY_LUT[0].adc) {
    return 0U;
  }

  if ((int32_t)adcAverage >= (int32_t)BATTERY_LUT[count - 1U].adc) {
    return 100U;
  }

  for (size_t i = 1U; i < count; ++i) {
    if ((int32_t)adcAverage <= (int32_t)BATTERY_LUT[i].adc) {
      const int32_t span = (int32_t)BATTERY_LUT[i].adc - (int32_t)BATTERY_LUT[i - 1U].adc;
      const int32_t offset = (int32_t)adcAverage - (int32_t)BATTERY_LUT[i - 1U].adc;
      const int32_t num = (((int32_t)(i - 1U)) * span + offset) * 100;
      const int32_t den = span * (int32_t)(count - 1U);
      return (uint8_t)((num + den / 2) / den);
    }
  }

  return 100U;
}

uint8_t batteryLutVoltageToPercentFine(int32_t voltageMv)
{
  const size_t count = sizeof(BATTERY_LUT) / sizeof(BATTERY_LUT[0]);

  if (voltageMv <= (int32_t)BATTERY_LUT[0].voltageMv) {
    return 0U;
  }

  if (voltageMv >= (int32_t)BATTERY_LUT[count - 1U].voltageMv) {
    return 100U;
  }

  for (size_t i = 1U; i < count; ++i) {
    if (voltageMv <= (int32_t)BATTERY_LUT[i].voltageMv) {
      const int32_t span = (int32_t)BATTERY_LUT[i].voltageMv - (int32_t)BATTERY_LUT[i - 1U].voltageMv;
      const int32_t offset = voltageMv - (int32_t)BATTERY_LUT[i - 1U].voltageMv;
      const int32_t num = (((int32_t)(i - 1U)) * span + offset) * 100;
      const int32_t den = span * (int32_t)(count - 1U);
      return (uint8_t)((num + den / 2) / den);
    }
  }

  return 100U;
}
