# NU40DK Battery ADC — EasyDMA

This Arduino example is a basic production-board test for the NU40DK. It measures
the battery-divider voltage with the nRF52840 SAADC and reports the result through
both USB CDC and the board UART. TIMER2 and PPI trigger a 16-sample EasyDMA
acquisition, so samples are collected without software polling.

## What this example tests

- Battery voltage input on `P0.02 / AIN0`
- SAADC, TIMER2, PPI, and EasyDMA operation
- USB CDC serial output
- 3.3 V UART output on the board test connector
- Battery percentage conversion through the project lookup table

This example does not drive the OLED, LEDs, or charger interface.

## Pin assignment

| Function | nRF52840 pin | Notes |
| --- | --- | --- |
| Battery ADC | P0.02 / AIN0 | On-board battery divider |
| UART TX | P0.06 | Connect to the adapter RX |
| UART RX | P0.08 | Connect to the adapter TX |

The UART is `115200 baud, 8 data bits, no parity, 1 stop bit`. Use only a 3.3 V
UART adapter, cross TX/RX, and connect the grounds together. Do not connect an external
adapter's VCC pin unless the hardware setup specifically requires it.

## Arduino IDE setup

1. Install Arduino IDE 2.x.
2. Open **File > Preferences** and add this Boards Manager URL:

   `https://raw.githubusercontent.com/Nucode01/Adafruit_nRF52_Arduino/refs/heads/master/package_nuduino_index.json`

3. Open **Boards Manager**, install **NUBoards nRF52**, and select the NU40DK
   nRF52840 board.
4. Open `Arduino-Battery_ADC_DMA.ino`.
5. Select the board's USB port and click **Upload**.

If the IDE asks for Adafruit TinyUSB support, install the **Adafruit TinyUSB
Library** from Library Manager. A `USE_TINYUSB redefined` warning from the board
core is harmless when the build finishes successfully.

Arduino CLI users can compile with:

```sh
arduino-cli compile --fqbn nucode:nrf52:nu40dk Arduino-Battery_ADC_DMA
```

## Expected result

Open the USB Serial Monitor at 115200 baud, or monitor the hardware UART. About
once per second, both interfaces print a line similar to:

```text
Battery=3.644 V, Level=54%, ADC=2818
```

Each report is based on 16 samples taken 1 ms apart. The ADC value is converted
to the measured battery voltage and then to a percentage with the calibration
lookup table in the sketch.

## Troubleshooting

- No USB port: reconnect USB, press reset twice to enter the bootloader if
  necessary, and select the newly appearing port.
- No UART output: cross TX/RX, connect GND, and confirm 115200 8-N-1.
- Constant zero or full-scale ADC: check the battery, divider connection, and
  `P0.02`; do not apply a voltage outside the board's supported input range.
- Unstable values: verify the board ground and battery connection before
  changing the filtering or calibration data.
