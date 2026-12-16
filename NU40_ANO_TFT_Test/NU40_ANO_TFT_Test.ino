#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>

// ======================================
// TFT LCD Pins
// ======================================
#define TFT_SCLK  47
#define TFT_MOSI  45
#define TFT_RST    5
#define TFT_DC     4
#define TFT_CS     3

// ======================================
// ANO Encoder Pins
// ======================================
#define ENCA       35
#define ENCB       36
#define SW_CENTER  37
#define SW_DOWN    38
#define SW_RIGHT   39
#define SW_UP      40
#define SW_LEFT    41

// ======================================
// Settings
// ======================================
// 0 = portrait, 1 = 90 CW, 2 = 180, 3 = 90 CCW (landscape)
// 기존 세로(0)에서 반시계 90도 -> 3
#define LCD_ROTATION       3
#define REVERSE_ENCODER    0
#define ENCODER_STEPS      2
#define DEBOUNCE_MS       20
#define USE_SOFTWARE_SPI   0

// Landscape screen size (rotation 3)
#define SCREEN_W 320
#define SCREEN_H 240

// ======================================
// LCD Object
// ======================================
#if USE_SOFTWARE_SPI

Adafruit_ST7789 tft(
  TFT_CS,
  TFT_DC,
  TFT_MOSI,
  TFT_SCLK,
  TFT_RST
);

#else

Adafruit_ST7789 tft(
  TFT_CS,
  TFT_DC,
  TFT_RST
);

#endif

// ======================================
// UI Colors
// ======================================
#define COLOR_BG       0x1082
#define COLOR_PANEL    0x2186
#define COLOR_BORDER   0x52EB
#define COLOR_TEXT     0xFFFF
#define COLOR_MUTED    0x9CF3
#define COLOR_ACCENT   0x5F19
#define COLOR_ACTIVE   0x07E0
#define COLOR_YELLOW   0xFFE0

// ======================================
// Layout (landscape 320x240)
// Left  : rotary count  (x 0..155)
// Right : D-pad buttons (x 160..315)
// ======================================
#define ROTARY_CX      80     // center x of rotary area
#define ROTARY_AREA_W  156    // clear width for rotary area

// ======================================
// Encoder Variables
// ======================================
volatile int32_t encoderPosition = 0;
volatile int8_t encoderAccumulator = 0;
volatile uint8_t previousAB = 0;

int32_t lastPosition = 0;

int lastA = -1;
int lastB = -1;

unsigned long lastRefresh = 0;

// Quadrature transition table
const int8_t transitionTable[16] = {
   0, -1,  1,  0,
   1,  0,  0, -1,
  -1,  0,  0,  1,
   0,  1, -1,  0
};

// ======================================
// Button Configuration
// ======================================
struct Button {
  uint8_t pin;
  const char* label;

  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;

  bool rawState;
  bool stableState;

  unsigned long changedAt;
};

//            pin        label    x    y   w   h
Button buttons[] = {
  {SW_CENTER, "OK",     214, 108, 48, 40, false, false, 0},
  {SW_DOWN,   "DOWN",   214, 156, 48, 40, false, false, 0},
  {SW_RIGHT,  "RIGHT",  266, 108, 48, 40, false, false, 0},
  {SW_UP,     "UP",     214,  60, 48, 40, false, false, 0},
  {SW_LEFT,   "LEFT",   162, 108, 48, 40, false, false, 0}
};

const uint8_t BUTTON_COUNT = 5;

// ======================================
// Encoder Interrupt
// No external encoder library required
// ======================================
void encoderISR() {

  uint8_t currentAB =
    (digitalRead(ENCA) << 1) |
     digitalRead(ENCB);

  uint8_t oldAB = previousAB;

  if (currentAB == oldAB) {
    return;
  }

  previousAB = currentAB;

  // Invalid transition
  if ((oldAB ^ currentAB) == 0x03) {
    encoderAccumulator = 0;
    return;
  }

  uint8_t index =
    (oldAB << 2) | currentAB;

  encoderAccumulator += transitionTable[index];

  if (encoderAccumulator >= ENCODER_STEPS) {

#if REVERSE_ENCODER
    encoderPosition--;
#else
    encoderPosition++;
#endif

    encoderAccumulator = 0;
  }

  else if (encoderAccumulator <= -ENCODER_STEPS) {

#if REVERSE_ENCODER
    encoderPosition++;
#else
    encoderPosition--;
#endif

    encoderAccumulator = 0;
  }
}

// ======================================
// Centered Text
// ======================================
void drawCenteredText(
  const char* text,
  int16_t centerX,
  int16_t centerY,
  uint8_t size,
  uint16_t color
) {
  int16_t x1, y1;
  uint16_t w, h;

  tft.setTextSize(size);
  tft.setTextColor(color);
  tft.setTextWrap(false);

  tft.getTextBounds(
    text, 0, 0,
    &x1, &y1, &w, &h
  );

  tft.setCursor(
    centerX - w / 2 - x1,
    centerY - h / 2 - y1
  );

  tft.print(text);
}

// ======================================
// Draw Single Button
// ======================================
void drawButton(uint8_t index) {

  Button &b = buttons[index];

  uint16_t bg = b.stableState
    ? COLOR_ACTIVE
    : COLOR_PANEL;

  uint16_t fg = b.stableState
    ? 0x0000
    : COLOR_TEXT;

  tft.fillRoundRect(
    b.x, b.y,
    b.w, b.h,
    6, bg
  );

  tft.drawRoundRect(
    b.x, b.y,
    b.w, b.h,
    6, COLOR_BORDER
  );

  drawCenteredText(
    b.label,
    b.x + b.w / 2,
    b.y + b.h / 2,
    1,
    fg
  );
}

// ======================================
// Draw Rotary Count
// ======================================
void drawRotary(int32_t position, int direction) {

  char buffer[20];

  snprintf(
    buffer,
    sizeof(buffer),
    "%ld",
    (long)position
  );

  // Update count area only
  tft.fillRect(
    0, 84, ROTARY_AREA_W, 40, COLOR_BG
  );

  drawCenteredText(
    buffer,
    ROTARY_CX, 104,
    4,
    COLOR_TEXT
  );

  // Update direction area only
  tft.fillRect(
    0, 130, ROTARY_AREA_W, 24, COLOR_BG
  );

  if (direction > 0) {

    drawCenteredText(
      "CW >>",
      ROTARY_CX, 142,
      2,
      COLOR_ACCENT
    );
  }

  else if (direction < 0) {

    drawCenteredText(
      "<< CCW",
      ROTARY_CX, 142,
      2,
      COLOR_YELLOW
    );
  }

  else {

    drawCenteredText(
      "READY",
      ROTARY_CX, 142,
      2,
      COLOR_MUTED
    );
  }
}

// ======================================
// Raw Encoder Signals
// ======================================
void updateRawSignals() {

  int a = digitalRead(ENCA);
  int b = digitalRead(ENCB);

  if (a == lastA && b == lastB) {
    return;
  }

  lastA = a;
  lastB = b;

  tft.fillRect(
    8, 214, 110, 18, COLOR_BG
  );

  tft.setTextSize(1);
  tft.setTextColor(COLOR_MUTED);
  tft.setCursor(10, 219);

  tft.print("A:");
  tft.print(a);

  tft.print("  B:");
  tft.print(b);
}

// ======================================
// Draw Initial UI
// ======================================
void drawUI() {

  tft.fillScreen(COLOR_BG);

  drawCenteredText(
    "ANO INPUT TEST",
    SCREEN_W / 2, 20,
    2,
    COLOR_ACCENT
  );

  tft.drawFastHLine(
    10, 38, SCREEN_W - 20, COLOR_BORDER
  );

  drawCenteredText(
    "ROTARY COUNT",
    ROTARY_CX, 66,
    1,
    COLOR_MUTED
  );

  // Vertical divider between rotary and buttons
  tft.drawFastVLine(
    158, 48, 150, COLOR_BORDER
  );

  drawRotary(0, 0);

  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
    drawButton(i);
  }

  tft.drawFastHLine(
    10, 208, SCREEN_W - 20, COLOR_BORDER
  );

  tft.setTextSize(1);
  tft.setTextColor(COLOR_ACCENT);
  tft.setCursor(SCREEN_W - 10 - 7 * 6, 219);
  tft.print("NU40 DK");

  updateRawSignals();
}

// ======================================
// Button Debouncing
// ======================================
void updateButtons() {

  unsigned long now = millis();

  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {

    Button &b = buttons[i];

    bool pressed =
      digitalRead(b.pin) == LOW;

    if (pressed != b.rawState) {

      b.rawState = pressed;
      b.changedAt = now;
    }

    if (
      now - b.changedAt >= DEBOUNCE_MS &&
      b.stableState != b.rawState
    ) {

      b.stableState = b.rawState;

      drawButton(i);

      if (Serial) {

        Serial.print("[BUTTON] ");
        Serial.print(b.label);

        Serial.println(
          b.stableState
            ? " PRESSED"
            : " RELEASED"
        );
      }
    }
  }
}

// ======================================
// Setup
// ======================================
void setup() {

  Serial.begin(115200);

  // Encoder inputs
  pinMode(ENCA, INPUT_PULLUP);
  pinMode(ENCB, INPUT_PULLUP);

  // Button inputs
  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {

    pinMode(
      buttons[i].pin,
      INPUT_PULLUP
    );
  }

  // Initialize encoder state
  previousAB =
    (digitalRead(ENCA) << 1) |
     digitalRead(ENCB);

  encoderPosition = 0;
  encoderAccumulator = 0;

  // Attach interrupts
  attachInterrupt(
    digitalPinToInterrupt(ENCA),
    encoderISR,
    CHANGE
  );

  attachInterrupt(
    digitalPinToInterrupt(ENCB),
    encoderISR,
    CHANGE
  );

  // Initialize LCD (native portrait 240x320)
  tft.init(240, 320);
  tft.setRotation(LCD_ROTATION);

  drawUI();

  if (Serial) {
    Serial.println("[SYSTEM] NU40 DK READY");
  }
}

// ======================================
// Main Loop
// ======================================
void loop() {

  updateButtons();

  if (millis() - lastRefresh >= 20) {

    lastRefresh = millis();

    noInterrupts();
    int32_t position = encoderPosition;
    interrupts();

    if (position != lastPosition) {

      int direction =
        position > lastPosition ? 1 : -1;

      drawRotary(position, direction);

      lastPosition = position;

      if (Serial) {

        Serial.print("[ROTARY] ");
        Serial.print(position);

        Serial.println(
          direction > 0 ? " CW" : " CCW"
        );
      }
    }

    updateRawSignals();
  }
}
