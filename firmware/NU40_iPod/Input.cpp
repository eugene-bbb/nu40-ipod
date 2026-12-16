#include "Input.h"
#include "Config.h"

// ---------------- Encoder (same decoder as NU40_Ebook_Reader) ----------------
static volatile int32_t encoderPosition = 0;
static volatile int8_t  encoderAccumulator = 0;
static volatile uint8_t previousAB = 0;
static int32_t lastPosition = 0;

static const int8_t transitionTable[16] = {
   0, -1,  1,  0,
   1,  0,  0, -1,
  -1,  0,  0,  1,
   0,  1, -1,  0
};

static void encoderISR() {
  uint8_t currentAB = (digitalRead(ENCA) << 1) | digitalRead(ENCB);
  uint8_t oldAB = previousAB;
  if (currentAB == oldAB) return;
  previousAB = currentAB;

  if ((oldAB ^ currentAB) == 0x03) {
    encoderAccumulator = 0;
    return;
  }

  encoderAccumulator += transitionTable[(oldAB << 2) | currentAB];

  if (encoderAccumulator >= ENCODER_STEPS) {
#if REVERSE_ENCODER
    encoderPosition--;
#else
    encoderPosition++;
#endif
    encoderAccumulator = 0;
  } else if (encoderAccumulator <= -ENCODER_STEPS) {
#if REVERSE_ENCODER
    encoderPosition++;
#else
    encoderPosition--;
#endif
    encoderAccumulator = 0;
  }
}

// ---------------- Buttons ----------------
struct Button {
  uint8_t pin;
  InputEvent shortEvent;
  bool rawState;
  bool stableState;
  uint32_t changedAt;
  uint32_t downAt;
  bool longDone;
};

#if ENCODER_BOARD_ROTATED_180
#define EV_FOR_SW_RIGHT EV_LEFT
#define EV_FOR_SW_LEFT  EV_RIGHT
#define EV_FOR_SW_DOWN  EV_UP
#define EV_FOR_SW_UP    EV_DOWN
#else
#define EV_FOR_SW_RIGHT EV_RIGHT
#define EV_FOR_SW_LEFT  EV_LEFT
#define EV_FOR_SW_DOWN  EV_DOWN
#define EV_FOR_SW_UP    EV_UP
#endif

static Button buttons[] = {
  {SW_CENTER, EV_OK,            false, false, 0, 0, false},
  {SW_RIGHT,  EV_FOR_SW_RIGHT,  false, false, 0, 0, false},
  {SW_LEFT,   EV_FOR_SW_LEFT,   false, false, 0, 0, false},
  {SW_DOWN,   EV_FOR_SW_DOWN,   false, false, 0, 0, false},
  {SW_UP,     EV_FOR_SW_UP,     false, false, 0, 0, false},
};
static bool chord = false;          // OK was held while the knob turned: it was a volume gesture
static const uint8_t BUTTON_COUNT = sizeof(buttons) / sizeof(buttons[0]);

// ---------------- Event queue ----------------
static InputEvent queue[16];
static uint8_t qHead = 0, qTail = 0;

static void push(InputEvent e) {
  uint8_t next = (qHead + 1) % sizeof(queue);
  if (next == qTail) return;           // full: drop
  queue[qHead] = e;
  qHead = next;
}

InputEvent inputNext() {
  if (qHead == qTail) return EV_NONE;
  InputEvent e = queue[qTail];
  qTail = (qTail + 1) % sizeof(queue);
  return e;
}

bool inputHeld(uint8_t pin) { return digitalRead(pin) == LOW; }

// Forget turns that happened while the screen was busy (page-turn animation).
void inputFlushEncoder() {
  noInterrupts();
  lastPosition = encoderPosition;
  interrupts();
  uint8_t t = qTail;
  uint8_t kept = 0;
  InputEvent tmp[sizeof(queue)];
  while (t != qHead) {
    if (queue[t] != EV_CW && queue[t] != EV_CCW) tmp[kept++] = queue[t];
    t = (t + 1) % sizeof(queue);
  }
  qTail = 0;
  qHead = kept;
  for (uint8_t k = 0; k < kept; k++) queue[k] = tmp[k];
}

void inputBegin() {
  pinMode(ENCA, INPUT_PULLUP);
  pinMode(ENCB, INPUT_PULLUP);
  for (uint8_t i = 0; i < BUTTON_COUNT; i++) pinMode(buttons[i].pin, INPUT_PULLUP);

  previousAB = (digitalRead(ENCA) << 1) | digitalRead(ENCB);
  attachInterrupt(digitalPinToInterrupt(ENCA), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENCB), encoderISR, CHANGE);
}

void inputPoll() {
  // Encoder -> one event per detent
  int32_t pos = encoderPosition;
  const bool okHeld = buttons[0].rawState;        // buttons[0] = center
  while (lastPosition < pos) { push(okHeld ? EV_VOL_UP : EV_CW);   if (okHeld) chord = true; lastPosition++; }
  while (lastPosition > pos) { push(okHeld ? EV_VOL_DOWN : EV_CCW); if (okHeld) chord = true; lastPosition--; }
  if (chord && buttons[0].stableState) buttons[0].longDone = true;   // no "long press = home" after a volume gesture

  // Buttons: debounce, short press on release, long press on center
  uint32_t now = millis();
  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
    Button& b = buttons[i];
    bool raw = digitalRead(b.pin) == LOW;
    if (raw != b.rawState) {
      b.rawState = raw;
      b.changedAt = now;
    }
    if ((now - b.changedAt) >= DEBOUNCE_MS && raw != b.stableState) {
      b.stableState = raw;
      if (raw) {
        b.downAt = now;
        b.longDone = false;
        if (b.pin == SW_CENTER) chord = false;
        if (b.pin != SW_CENTER) push(b.shortEvent);   // arrows fire on press
      } else {
        if (b.pin == SW_CENTER && !b.longDone && !chord) push(EV_OK);
      }
    }
    if (b.pin == SW_CENTER && b.stableState && !b.longDone && (now - b.downAt) >= LONG_PRESS_MS) {
      b.longDone = true;
      push(EV_OK_LONG);
    }
  }
}
