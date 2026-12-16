# 배선 / Wiring

NU40 DK (nRF52840) · 2.0" TFT (GMT020-02-8P, ST7789, 240×320 panel used in landscape 320×240) · ANO rotary encoder.
Pins are written as `P<port>.<pin>`. Arduino pin numbers: `0–31 = P0.00–P0.31`, `32–47 = P1.00–P1.15`.
The pin numbers live in `firmware/NU40_iPod/Config.h`.

## TFT (GMT020-02-8P)

| Display signal | NU40 DK | Arduino pin | Note |
|---|---|---|---|
| SCL (SCK) | **P1.15** | 47 | hardware SPI SCK |
| SDA (MOSI) | **P1.13** | 45 | hardware SPI MOSI |
| RES (RST) | **P0.05** | 5 | |
| DC | **P0.04** | 4 | |
| CS | **P0.03** | 3 | |
| VCC | **3V3** | – | 3.3 V |
| GND | **GND** | – | |
| BLK / LED (backlight) | **3V3** | – | if your module has this pin, tie it to 3.3 V |

- MISO (P1.14) is not used.
- The pin order of 8-pin modules differs between products. Wire by the names printed on the board. / 8핀 모듈은 제품마다 핀 순서가 다르니 기판에 인쇄된 이름 기준으로 연결하세요.

## ANO encoder

| ANO signal | NU40 DK | Arduino pin |
|---|---|---|
| ENC A | **P1.03** | 35 |
| ENC B | **P1.04** | 36 |
| CENTER (OK) | **P1.05** | 37 |
| DOWN | **P1.06** | 38 |
| RIGHT | **P1.07** | 39 |
| UP | **P1.08** | 40 |
| LEFT | **P1.09** | 41 |
| COMMON | **GND** | – |

All inputs use the internal pull-ups (`INPUT_PULLUP`), so no external resistors are needed. A pressed button or a turned knob pulls the pin to GND.
모든 입력은 내부 풀업을 써서 외부 저항이 필요 없어요.

## At a glance

```
P0.03 -> TFT CS        P1.03 -> ENC A
P0.04 -> TFT DC        P1.04 -> ENC B
P0.05 -> TFT RST       P1.05 -> OK (CENTER)
P1.13 -> TFT SDA(MOSI) P1.06 -> DOWN
P1.15 -> TFT SCL(SCK)  P1.07 -> RIGHT
3V3   -> TFT VCC, BLK  P1.08 -> UP
GND   -> TFT GND       P1.09 -> LEFT
                       GND   -> ANO COMMON
```

## Orientation settings (`Config.h`)

- `ENCODER_BOARD_ROTATED_180` = 1 if the encoder board is mounted rotated by 180° (UP/DOWN and LEFT/RIGHT swap). Set it to 0 for the original orientation. / 엔코더 보드를 180° 돌려 달았으면 1.
- `REVERSE_ENCODER` = 1 flips the knob's turning direction.
- `LCD_ROTATION` sets the screen orientation.
