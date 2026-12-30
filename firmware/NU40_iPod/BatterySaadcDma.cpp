/**
 * @file BatterySaadcDma.cpp
 * @brief nRF52840 SAADC EasyDMA with TIMER2 + PPI sample triggering.
 */

#include "BatterySaadcDma.h"

#include <nrf.h>

static constexpr uint32_t SAMPLE_INTERVAL_US = 1000U;
static constexpr uint32_t DMA_TIMEOUT_MS = 100U;
static constexpr uint8_t PPI_CHANNEL = 0U;

/*
 * EasyDMA destination must be in RAM and word-aligned.
 */
static int16_t dmaSamples[BATTERY_ADC_DMA_SAMPLE_COUNT] __attribute__((aligned(4)));

/* STOP alone leaves the timer drawing extra current (nRF52840 anomaly 78), so always shut it down too. */
static void shutdownTimer()
{
  NRF_TIMER2->TASKS_STOP = 1U;
  NRF_TIMER2->TASKS_SHUTDOWN = 1U;
}

static void stopSamplingHardware()
{
  shutdownTimer();
  NRF_TIMER2->TASKS_CLEAR = 1U;

  NRF_PPI->CHENCLR = (1UL << PPI_CHANNEL);

  NRF_SAADC->TASKS_STOP = 1U;

  const uint32_t stopStartMs = millis();

  while (NRF_SAADC->EVENTS_STOPPED == 0U) {
    if ((uint32_t)(millis() - stopStartMs) > 10U) {
      break;
    }
  }

  NRF_SAADC->EVENTS_STOPPED = 0U;

  /* A battery reading takes 16 ms every few seconds: no reason to keep the ADC powered in between. */
  NRF_SAADC->ENABLE = SAADC_ENABLE_ENABLE_Disabled;
}

int batterySaadcDmaBegin()
{
  /*
   * SAADC configuration copied from the Zephyr devicetree:
   * - channel 0
   * - AIN0 = physical P0.02
   * - gain 1/6
   * - internal reference
   * - 40 us acquisition
   * - 12-bit resolution
   * - single-ended
   */
  NRF_SAADC->ENABLE = SAADC_ENABLE_ENABLE_Disabled;

  NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;

  NRF_SAADC->OVERSAMPLE = SAADC_OVERSAMPLE_OVERSAMPLE_Bypass;

  NRF_SAADC->SAMPLERATE = SAADC_SAMPLERATE_MODE_Task;

  NRF_SAADC->CH[0].PSELP = SAADC_CH_PSELP_PSELP_AnalogInput0;

  NRF_SAADC->CH[0].PSELN = SAADC_CH_PSELN_PSELN_NC;

  NRF_SAADC->CH[0].CONFIG = (SAADC_CH_CONFIG_RESP_Bypass << SAADC_CH_CONFIG_RESP_Pos) |
                            (SAADC_CH_CONFIG_RESN_Bypass << SAADC_CH_CONFIG_RESN_Pos) |
                            (SAADC_CH_CONFIG_GAIN_Gain1_6 << SAADC_CH_CONFIG_GAIN_Pos) |
                            (SAADC_CH_CONFIG_REFSEL_Internal << SAADC_CH_CONFIG_REFSEL_Pos) |
                            (SAADC_CH_CONFIG_TACQ_40us << SAADC_CH_CONFIG_TACQ_Pos) |
                            (SAADC_CH_CONFIG_MODE_SE << SAADC_CH_CONFIG_MODE_Pos) |
                            (SAADC_CH_CONFIG_BURST_Disabled << SAADC_CH_CONFIG_BURST_Pos);

  for (uint8_t i = 1U; i < 8U; ++i) {
    NRF_SAADC->CH[i].PSELP = SAADC_CH_PSELP_PSELP_NC;
    NRF_SAADC->CH[i].PSELN = SAADC_CH_PSELN_PSELN_NC;
  }

  NRF_SAADC->EVENTS_STARTED = 0U;
  NRF_SAADC->EVENTS_END = 0U;
  NRF_SAADC->EVENTS_STOPPED = 0U;

  /*
   * TIMER2:
   * - 16 MHz timer clock
   * - Prescaler 4 -> 1 MHz timer tick
   * - Compare every 1000 ticks -> 1000 us
   * - Auto-clear on compare
   */
  NRF_TIMER2->TASKS_STOP = 1U;
  NRF_TIMER2->MODE = TIMER_MODE_MODE_Timer;
  NRF_TIMER2->BITMODE = TIMER_BITMODE_BITMODE_32Bit;
  NRF_TIMER2->PRESCALER = 4U;
  NRF_TIMER2->CC[0] = SAMPLE_INTERVAL_US;
  NRF_TIMER2->SHORTS = TIMER_SHORTS_COMPARE0_CLEAR_Msk;
  NRF_TIMER2->EVENTS_COMPARE[0] = 0U;

  /*
   * PPI channel:
   * TIMER2 COMPARE0 event -> SAADC SAMPLE task
   */
  NRF_PPI->CH[PPI_CHANNEL].EEP = (uint32_t)&NRF_TIMER2->EVENTS_COMPARE[0];
  NRF_PPI->CH[PPI_CHANNEL].TEP = (uint32_t)&NRF_SAADC->TASKS_SAMPLE;
  NRF_PPI->CHENCLR = (1UL << PPI_CHANNEL);
  shutdownTimer();

  return 0;
}

int batterySaadcDmaReadAverage(int16_t &average)
{
  int32_t sum = 0;

  for (uint8_t i = 0U; i < BATTERY_ADC_DMA_SAMPLE_COUNT; ++i) {
    dmaSamples[i] = 0;
  }

  NRF_TIMER2->TASKS_STOP = 1U;
  NRF_TIMER2->TASKS_CLEAR = 1U;
  NRF_TIMER2->EVENTS_COMPARE[0] = 0U;

  NRF_SAADC->RESULT.PTR = (uint32_t)dmaSamples;
  NRF_SAADC->RESULT.MAXCNT = BATTERY_ADC_DMA_SAMPLE_COUNT;

  NRF_SAADC->EVENTS_STARTED = 0U;
  NRF_SAADC->EVENTS_END = 0U;
  NRF_SAADC->EVENTS_STOPPED = 0U;
  NRF_SAADC->ENABLE = SAADC_ENABLE_ENABLE_Enabled;

  /*
   * START prepares the SAADC EasyDMA transfer.
   */
  NRF_SAADC->TASKS_START = 1U;

  const uint32_t startTimeoutMs = millis();

  while (NRF_SAADC->EVENTS_STARTED == 0U) {
    if ((uint32_t)(millis() - startTimeoutMs) > 10U) {
      stopSamplingHardware();
      return -5;
    }
  }

  NRF_SAADC->EVENTS_STARTED = 0U;

  /*
   * Enable the PPI trigger and start TIMER2.
   * The first sample is taken after 1 ms, followed by 15 more samples
   * at 1 ms spacing, matching Zephyr interval_us + extra_samplings.
   */
  NRF_PPI->CHENSET = (1UL << PPI_CHANNEL);
  NRF_TIMER2->TASKS_START = 1U;

  const uint32_t dmaStartMs = millis();

  while (NRF_SAADC->EVENTS_END == 0U) {
    if ((uint32_t)(millis() - dmaStartMs) > DMA_TIMEOUT_MS) {
      stopSamplingHardware();
      return -110;
    }
  }

  shutdownTimer();
  NRF_PPI->CHENCLR = (1UL << PPI_CHANNEL);
  NRF_SAADC->EVENTS_END = 0U;

  /*
   * RESULT.AMOUNT must equal the requested EasyDMA sample count.
   */
  if (NRF_SAADC->RESULT.AMOUNT != BATTERY_ADC_DMA_SAMPLE_COUNT) {
    stopSamplingHardware();
    return -5;
  }

  stopSamplingHardware();

  for (uint8_t i = 0U; i < BATTERY_ADC_DMA_SAMPLE_COUNT; ++i) {
    if (dmaSamples[i] < 0) {
      dmaSamples[i] = 0;
    }
    sum += dmaSamples[i];
  }

  average = (int16_t)(sum / (int32_t)BATTERY_ADC_DMA_SAMPLE_COUNT);

  return 0;
}
