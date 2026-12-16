/*
 * Arduino-Battery_ADC_DMA
 *
 * Arduino port of the supplied Zephyr Battery_ADC_DMA example.
 *
 * Source behavior preserved:
 * - VBAT_MON: physical P0.02 / SAADC AIN0
 * - SAADC 12-bit, gain 1/6, internal reference, 40 us acquisition
 * - One EasyDMA sequence captures 16 samples
 * - TIMER2 + PPI trigger one SAADC sample every 1000 us
 * - DMA timeout: 100 ms
 * - Average of 16 samples
 * - One report every 1000 ms
 * - Battery LUT and boundaries are unchanged
 * - The same completed log line is sent to USB CDC and UART0
 * - UART0 pins: TX=P0.06, RX=P0.08
 */

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>
#include <nrf.h>

#include "BatteryLut.h"
#include "BatterySaadcDma.h"

static constexpr uint8_t UART_TX_PIN = 6; // Physical P0.06
static constexpr uint8_t UART_RX_PIN = 8; // Physical P0.08
static constexpr uint32_t UART_BAUD = 115200;
static constexpr uint32_t MEASUREMENT_PERIOD_MS = 1000U;
static uint8_t uartTxBuffer[128] __attribute__((aligned(4)));

static void uartBegin()
{
  NRF_UARTE0->ENABLE = UARTE_ENABLE_ENABLE_Disabled;
  NRF_UARTE0->PSEL.TXD = UART_TX_PIN;
  NRF_UARTE0->PSEL.RXD = UART_RX_PIN;
  NRF_UARTE0->PSEL.CTS = 0xFFFFFFFFUL;
  NRF_UARTE0->PSEL.RTS = 0xFFFFFFFFUL;
  NRF_UARTE0->BAUDRATE = UARTE_BAUDRATE_BAUDRATE_Baud115200;
  NRF_UARTE0->CONFIG = (UARTE_CONFIG_HWFC_Disabled << UARTE_CONFIG_HWFC_Pos) |
                       (UARTE_CONFIG_PARITY_Excluded << UARTE_CONFIG_PARITY_Pos);
  NRF_UARTE0->ENABLE = UARTE_ENABLE_ENABLE_Enabled;
}

static void uartWrite(const char *text)
{
  while (*text != '\0') {
    size_t length = strnlen(text, sizeof(uartTxBuffer));
    memcpy(uartTxBuffer, text, length);
    NRF_UARTE0->EVENTS_ENDTX = 0;
    NRF_UARTE0->TXD.PTR = (uint32_t)uartTxBuffer;
    NRF_UARTE0->TXD.MAXCNT = length;
    NRF_UARTE0->TASKS_STARTTX = 1;
    while (NRF_UARTE0->EVENTS_ENDTX == 0) {
    }
    NRF_UARTE0->EVENTS_ENDTX = 0;
    text += length;
  }
}

static void printBatteryLog(int16_t adcAverage)
{
  const uint16_t voltageMv = batteryLutAdcToVoltageMv(adcAverage);
  const uint8_t percent = batteryLutAdcToPercent(adcAverage);
  char line[96];

  /*
   * Exact Zephyr format:
   * Battery=%u.%03u V, Level=%u%%, ADC=%d\n
   */
  snprintf(line, sizeof(line), "Battery=%u.%03u V, Level=%u%%, ADC=%d\r\n",
           voltageMv / 1000U, voltageMv % 1000U, percent, adcAverage);
  Serial.print(line);
  uartWrite(line);
}

static void printErrorBoth(const char *message, int errorCode)
{
  Serial.print(message);
  Serial.println(errorCode);

  char line[96];
  snprintf(line, sizeof(line), "%s%d\r\n", message, errorCode);
  uartWrite(line);
}

void setup()
{
  Serial.begin(UART_BAUD);

  uartBegin();

  const int initResult = batterySaadcDmaBegin();

  if (initResult < 0) {
    printErrorBoth("ADC channel setup failed: ", initResult);

    while (true) {
      delay(1000);
    }
  }

  // Match the Zephyr one-second USB CDC enumeration delay.
  delay(1000);
}

void loop()
{
  int16_t adcAverage = 0;

  const int result = batterySaadcDmaReadAverage(adcAverage);

  if (result < 0) {
    printErrorBoth("ADC DMA read failed: ", result);
  } else {
    printBatteryLog(adcAverage);
  }

  delay(MEASUREMENT_PERIOD_MS);
}
