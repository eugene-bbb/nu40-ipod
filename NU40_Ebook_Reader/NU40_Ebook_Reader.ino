// ============================================================
// NU40 DK  E-Book Reader (landscape 320x240, Korean text)
//
//  PC (book_server.py)  --USB serial-->  board  --> TFT
//
//  The PC (later: the iPhone app over BLE) splits the book into
//  display lines. The board asks for a chunk of lines, keeps it in a
//  small cache, scrolls line by line and flips pages with an animation.
//
//  Protocol
//    board -> host : "LIST\n"                      host -> "BOOKS <n>\n<title>\n...\x03"
//    board -> host : "OPEN <i>\n"                  host -> "OK\x03"
//    board -> host : "GET <startLine> <count>\n"   (startLine -1 = bookmark)
//    host  -> board: "LINES <start> <count> <totalLines>\n<line>\n<line>...\x03"
//    board -> host : "MARK <line>\n"               (save reading position)
//
//  Controls
//    Encoder CW / CCW : scroll 1 line down / up. After SCROLL_LINES lines
//                       it turns to the next / previous page (long pages).
//    RIGHT / LEFT     : next / previous page (page-turn animation)
//    DOWN  / UP       : +10 / -10 pages (jump)
//    OK               : reload   (hold OK ~0.7s : back to the library)
//    Library menu     : encoder / buttons choose a book, OK opens it
// ============================================================
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <U8g2_for_Adafruit_GFX.h>

// ---------------- Pins ----------------
#define TFT_RST    5
#define TFT_DC     4
#define TFT_CS     3

#define ENCA       35
#define ENCB       36
#define SW_CENTER  37
#define SW_DOWN    38
#define SW_RIGHT   39
#define SW_UP      40
#define SW_LEFT    41

// ---------------- Settings ----------------
#define LCD_ROTATION      1     // landscape, flipped upside down (3 = original landscape)
#define REVERSE_ENCODER   0
#define ENCODER_STEPS     2
#define DEBOUNCE_MS      20
#define RX_TIMEOUT_MS  2000

#define SCROLL_LINES     16     // line scrolls before the encoder flips the page
                                // (page = SCROLL_LINES + 11 lines, about 2.5x)
#define FLIP_FRAMES      10     // page-turn animation frames (more = smoother/slower)

// ---------------- Layout ----------------
#define SCREEN_W 320
#define SCREEN_H 240

#define TEXT_Y       4          // text region on screen (y .. y+TEXT_H)
#define TEXT_H     218
#define TEXT_X       8
#define TEXT_TOP     8          // first text line top (screen y)
#define LINE_PITCH  19
#define MAX_LINES   11          // lines per page

// ---------------- Colors (warm paper / warm black) ----------------
#define COLOR_BG      0xF79C    // warm off-white  (247,241,225)
#define COLOR_INK     0x3165    // warm black      ( 52, 46, 40)
#define COLOR_MUTED   0x944F    // warm gray
#define COLOR_ACCENT  0xA327    // warm brown
#define COLOR_BORDER  0xD677    // light beige line
#define COLOR_ERR     0xA9E5    // brick red

#define SHADOW_W     12         // page-turn shadow width (px)
#define LEAF_SH       8         // shading on the turning page edge (px)

Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
U8G2_FOR_ADAFRUIT_GFX u8g2;

GFXcanvas1* shown    = nullptr; // 1-bit page that is currently on screen (320 x TEXT_H)
GFXcanvas1* spare    = nullptr; // 1-bit page being prepared
GFXcanvas1* cvFooter = nullptr; // 1-bit footer strip (320 x 18)
bool shownValid = false;        // false after a message overwrote the text area

#define FOOTER_Y  222
#define FOOTER_H  (SCREEN_H - FOOTER_Y)

uint16_t shadowBG[SHADOW_W], shadowInk[SHADOW_W];
uint16_t plainLUT[17];                 // ink coverage 0..16 -> color
uint16_t leafLUT[LEAF_SH][17];         // same, darkened near the leaf edge
uint16_t rowBuf[SCREEN_W];
uint16_t preSum[SCREEN_W + 1];
uint16_t cs0[SCREEN_W], cs1[SCREEN_W];

// ---------------- Encoder ----------------
volatile int32_t encoderPosition = 0;
volatile int8_t encoderAccumulator = 0;
volatile uint8_t previousAB = 0;
int32_t lastPosition = 0;

const int8_t transitionTable[16] = {
   0, -1,  1,  0,
   1,  0,  0, -1,
  -1,  0,  0,  1,
   0,  1, -1,  0
};

void encoderISR() {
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
enum Action { ACT_RELOAD, ACT_NEXT, ACT_PREV, ACT_JUMP_FWD, ACT_JUMP_BACK };

struct Button {
  uint8_t pin;
  Action action;
  bool rawState;
  bool stableState;
  unsigned long changedAt;
};

Button buttons[] = {
  {SW_CENTER, ACT_RELOAD,    false, false, 0},
  {SW_RIGHT,  ACT_NEXT,      false, false, 0},
  {SW_LEFT,   ACT_PREV,      false, false, 0},
  {SW_DOWN,   ACT_JUMP_FWD,  false, false, 0},
  {SW_UP,     ACT_JUMP_BACK, false, false, 0}
};
const uint8_t BUTTON_COUNT = 5;

// ---------------- Book / line cache ----------------
#define CACHE_LINES   60
#define FETCH_LINES   44
#define LINE_MAX      96

char    cacheLine[CACHE_LINES][LINE_MAX];
int32_t cacheStart = 0;
int32_t cacheCount = 0;
int32_t totalLines = 0;

char     rxBuf[5120];
uint16_t rxLen = 0;

bool    connected   = false;
int32_t topLine     = 0;       // first visible line
int     scrollCount = 0;       // line scrolls since last page turn
int32_t markedTop   = -1;
unsigned long lastChangeMs = 0;

// ---------------- Library menu ----------------
#define MAX_BOOKS       12
#define BOOK_TITLE_MAX  64
#define LONG_PRESS_MS  700

enum Mode { MODE_MENU, MODE_READER };
Mode mode = MODE_MENU;
char bookTitle[MAX_BOOKS][BOOK_TITLE_MAX];
int  bookCount = 0;
int  menuSel = 0;
int  menuTop = 0;

// ---------------- Color helpers ----------------
uint16_t scaleColor(uint16_t c, uint16_t k) {      // k: 0..256
  uint16_t r = (((c >> 11) & 31) * k) >> 8;
  uint16_t g = (((c >> 5) & 63) * k) >> 8;
  uint16_t b = ((c & 31) * k) >> 8;
  return (r << 11) | (g << 5) | b;
}

uint16_t blend565(uint16_t a, uint16_t b, int lvl) {   // lvl 0..16 : a -> b
  int r = (((a >> 11) & 31) * (16 - lvl) + ((b >> 11) & 31) * lvl) / 16;
  int g = (((a >> 5) & 63)  * (16 - lvl) + ((b >> 5) & 63)  * lvl) / 16;
  int bl = ((a & 31)        * (16 - lvl) + (b & 31)         * lvl) / 16;
  return (r << 11) | (g << 5) | bl;
}

void buildShadeTables() {
  for (int i = 0; i < SHADOW_W; i++) {          // soft, light shadow on the page below
    uint16_t k = 256 - (64 * (SHADOW_W - i)) / SHADOW_W;
    shadowBG[i]  = scaleColor(COLOR_BG,  k);
    shadowInk[i] = scaleColor(COLOR_INK, k);
  }
  for (int l = 0; l <= 16; l++) {
    plainLUT[l] = blend565(COLOR_BG, COLOR_INK, l);
    for (int d = 0; d < LEAF_SH; d++) {
      uint16_t k = 256 - (28 * (LEAF_SH - d)) / LEAF_SH;
      leafLUT[d][l] = scaleColor(plainLUT[l], k);
    }
  }
}

// ---------------- Host link ----------------
bool parseLines() {
  rxBuf[rxLen] = '\0';

  char* nl = strchr(rxBuf, '\n');
  if (!nl || strncmp(rxBuf, "LINES ", 6) != 0) return false;
  *nl = '\0';

  long s = 0, c = 0, t = 0;
  if (sscanf(rxBuf + 6, "%ld %ld %ld", &s, &c, &t) != 3) return false;
  if (c < 0) c = 0;
  if (c > CACHE_LINES) c = CACHE_LINES;

  char* p = nl + 1;
  for (int i = 0; i < c; i++) {
    char* e = p ? strchr(p, '\n') : nullptr;
    if (e) *e = '\0';

    size_t n = p ? strlen(p) : 0;
    if (n > LINE_MAX - 1) {                       // cut on a UTF-8 boundary
      n = LINE_MAX - 1;
      while (n > 0 && (((uint8_t)p[n]) & 0xC0) == 0x80) n--;
    }
    if (n) memcpy(cacheLine[i], p, n);
    cacheLine[i][n] = '\0';

    p = e ? e + 1 : nullptr;
  }

  cacheStart = s;
  cacheCount = c;
  totalLines = t;
  return true;
}

bool receiveReply(unsigned long timeoutMs) {
  rxLen = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (Serial.available()) {
      int c = Serial.read();
      if (c == 0x03) return true;
      if (rxLen < sizeof(rxBuf) - 1) rxBuf[rxLen++] = (char)c;
    }
  }
  return false;
}

bool sendCommand(const char* cmd, unsigned long timeoutMs) {
  while (Serial.available()) Serial.read();       // drop stale bytes
  Serial.println(cmd);
  return receiveReply(timeoutMs);
}

bool fetchLines(int32_t start, int count) {
  char cmd[32];
  snprintf(cmd, sizeof(cmd), "GET %ld %d", (long)start, count);
  if (!sendCommand(cmd, RX_TIMEOUT_MS)) return false;
  return parseLines();
}

bool parseBooks() {
  rxBuf[rxLen] = '\0';

  char* nl = strchr(rxBuf, '\n');
  if (!nl || strncmp(rxBuf, "BOOKS ", 6) != 0) return false;
  *nl = '\0';

  int n = atoi(rxBuf + 6);
  if (n > MAX_BOOKS) n = MAX_BOOKS;
  if (n < 0) n = 0;

  char* p = nl + 1;
  for (int i = 0; i < n; i++) {
    char* e = p ? strchr(p, '\n') : nullptr;
    if (e) *e = '\0';

    size_t len = p ? strlen(p) : 0;
    if (len > BOOK_TITLE_MAX - 1) {
      len = BOOK_TITLE_MAX - 1;
      while (len > 0 && (((uint8_t)p[len]) & 0xC0) == 0x80) len--;
    }
    if (len) memcpy(bookTitle[i], p, len);
    bookTitle[i][len] = '\0';

    p = e ? e + 1 : nullptr;
  }
  bookCount = n;
  return true;
}

const char* getLine(int32_t i) {
  if (i < cacheStart || i >= cacheStart + cacheCount) return "";
  return cacheLine[i - cacheStart];
}

// make sure lines [top, top+MAX_LINES) are cached
bool ensureCache(int32_t top) {
  bool covered = top >= cacheStart &&
                 (top + MAX_LINES <= cacheStart + cacheCount ||
                  cacheStart + cacheCount >= totalLines);
  if (covered && cacheCount > 0) return true;

  int32_t start = top - MAX_LINES;
  if (start < 0) start = 0;
  return fetchLines(start, FETCH_LINES);
}

// ---------------- Drawing ----------------
void drawMessage(const char* line1, const char* line2, uint16_t color) {
  tft.fillRect(0, TEXT_Y, SCREEN_W, TEXT_H, COLOR_BG);
  shownValid = false;
  u8g2.begin(tft);
  u8g2.setFont(u8g2_font_unifont_t_korean2);
  u8g2.setFontMode(1);                       // must come AFTER setFont()
  u8g2.setForegroundColor(color);
  u8g2.setCursor(TEXT_X, 90);
  u8g2.print(line1);
  u8g2.setForegroundColor(COLOR_MUTED);
  u8g2.setCursor(TEXT_X, 118);
  u8g2.print(line2);
}

// Footer: drawn into a 1-bit strip and pushed in ONE pass (no clear/redraw
// flash). Only redrawn when the numbers change; the progress bar only
// repaints the part that moved.
char lastFooter[48] = "";
int barW = 0;

void footerText(const char* text, int nw) {
  if (nw > barW)      tft.fillRect(barW, 0, nw - barW, 3, COLOR_ACCENT);
  else if (nw < barW) tft.fillRect(nw, 0, barW - nw, 3, COLOR_BORDER);
  barW = nw;

  if (strcmp(text, lastFooter) == 0) return;
  strncpy(lastFooter, text, sizeof(lastFooter) - 1);
  lastFooter[sizeof(lastFooter) - 1] = '\0';

  cvFooter->fillScreen(0);
  cvFooter->drawFastHLine(8, 0, SCREEN_W - 16, 1);

  u8g2.begin(*cvFooter);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.setFontMode(1);                       // must come AFTER setFont()
  u8g2.setForegroundColor(1);
  u8g2.setCursor(TEXT_X, 13);
  u8g2.print(text);
  u8g2.setCursor(SCREEN_W - 8 - 6 * 7, 13);
  u8g2.print("NU40 DK");

  const uint8_t* fb = cvFooter->getBuffer();
  const int stride = (SCREEN_W + 7) / 8;
  tft.startWrite();
  tft.setAddrWindow(0, FOOTER_Y, SCREEN_W, FOOTER_H);
  for (int y = 0; y < FOOTER_H; y++) {
    const uint8_t* r = fb + y * stride;
    for (int x = 0; x < SCREEN_W; x++) {
      if (r[x >> 3] & (0x80 >> (x & 7))) {
        rowBuf[x] = (y == 0) ? COLOR_BORDER : (x < 200 ? COLOR_MUTED : COLOR_ACCENT);
      } else {
        rowBuf[x] = COLOR_BG;
      }
    }
    tft.writePixels(rowBuf, SCREEN_W);
  }
  tft.endWrite();
}

void drawFooter() {
  int32_t pages = (totalLines + MAX_LINES - 1) / MAX_LINES;
  int32_t page  = topLine / MAX_LINES + 1;
  int32_t end   = topLine + MAX_LINES;
  if (end > totalLines) end = totalLines;
  int pct = totalLines > 0 ? (int)((long)end * 100 / totalLines) : 0;
  int nw  = totalLines > 0 ? (int)((long)SCREEN_W * end / totalLines) : 0;

  char buf[40];
  snprintf(buf, sizeof(buf), "%ld / %ld   %d%%", (long)page, (long)pages, pct);
  footerText(buf, nw);
}

// render one page (starting at 'top') into a 1-bit canvas
void renderView(GFXcanvas1* cv, int32_t top) {
  cv->fillScreen(0);

  u8g2.begin(*cv);
  u8g2.setFont(u8g2_font_unifont_t_korean2);
  u8g2.setFontMode(1);
  u8g2.setForegroundColor(1);

  for (int i = 0; i < MAX_LINES; i++) {
    const char* line = getLine(top + i);
    if (!line[0]) continue;
    u8g2.setCursor(TEXT_X, (TEXT_TOP - TEXT_Y) + 14 + i * LINE_PITCH);
    u8g2.print(line);
  }
}

// push columns [0, w) of a canvas to the text region
void blitWindow(GFXcanvas1* cv, int w) {
  if (w > SCREEN_W) w = SCREEN_W;
  if (w <= 0) return;
  const uint8_t* buf = cv->getBuffer();
  const int stride = (SCREEN_W + 7) / 8;

  tft.startWrite();
  tft.setAddrWindow(0, TEXT_Y, w, TEXT_H);
  for (int y = 0; y < TEXT_H; y++) {
    const uint8_t* r = buf + y * stride;
    for (int x = 0; x < w; x++) {
      rowBuf[x] = (r[x >> 3] & (0x80 >> (x & 7))) ? COLOR_INK : COLOR_BG;
    }
    tft.writePixels(rowBuf, w);
  }
  tft.endWrite();
}

// push only the rows that differ from what is already on screen
void blitDiff(GFXcanvas1* now, GFXcanvas1* prev) {
  const uint8_t* nb = now->getBuffer();
  const uint8_t* pb = prev->getBuffer();
  const int stride = (SCREEN_W + 7) / 8;

  int y = 0;
  while (y < TEXT_H) {
    if (memcmp(nb + y * stride, pb + y * stride, stride) == 0) { y++; continue; }

    int y0 = y, y1 = y;                       // run of changed rows (merge small gaps)
    while (y < TEXT_H) {
      if (memcmp(nb + y * stride, pb + y * stride, stride) != 0) { y1 = y; y++; }
      else if (y - y1 <= 3) y++;
      else break;
    }

    tft.startWrite();
    tft.setAddrWindow(0, TEXT_Y + y0, SCREEN_W, y1 - y0 + 1);
    for (int yy = y0; yy <= y1; yy++) {
      const uint8_t* r = nb + yy * stride;
      for (int x = 0; x < SCREEN_W; x++) {
        rowBuf[x] = (r[x >> 3] & (0x80 >> (x & 7))) ? COLOR_INK : COLOR_BG;
      }
      tft.writePixels(rowBuf, SCREEN_W);
    }
    tft.endWrite();
  }
}

// One animation frame. 'leaf' is squeezed into x < f (a page rotating around
// the left spine, anti-aliased by averaging source columns), 'base' shows on
// the right with a soft shadow. Only columns [0, winW) are sent.
void drawFlipFrame(GFXcanvas1* leaf, GFXcanvas1* base, int f, int winW) {
  const uint8_t* lb = leaf->getBuffer();
  const uint8_t* bb = base->getBuffer();
  const int stride = (SCREEN_W + 7) / 8;

  if (winW > SCREEN_W) winW = SCREEN_W;
  int lim = f < winW ? f : winW;

  for (int x = 0; x < lim; x++) {
    uint16_t a = (uint32_t)x * SCREEN_W / f;
    uint16_t b = (uint32_t)(x + 1) * SCREEN_W / f;
    if (b <= a) b = a + 1;
    cs0[x] = a;
    cs1[x] = b;
  }

  tft.startWrite();
  tft.setAddrWindow(0, TEXT_Y, winW, TEXT_H);
  for (int y = 0; y < TEXT_H; y++) {
    const uint8_t* lr = lb + y * stride;
    const uint8_t* br = bb + y * stride;

    preSum[0] = 0;
    for (int i = 0; i < SCREEN_W; i++) {
      preSum[i + 1] = preSum[i] + ((lr[i >> 3] >> (7 - (i & 7))) & 1);
    }

    for (int x = 0; x < lim; x++) {
      int n   = cs1[x] - cs0[x];
      int cnt = preSum[cs1[x]] - preSum[cs0[x]];
      int lvl = (cnt * 16 + n / 2) / n;
      int d = f - 1 - x;
      rowBuf[x] = (d < LEAF_SH) ? leafLUT[d][lvl] : plainLUT[lvl];
    }
    for (int x = f; x < winW; x++) {
      bool bit = br[x >> 3] & (0x80 >> (x & 7));
      int d = x - f;
      if (d < SHADOW_W) rowBuf[x] = bit ? shadowInk[d] : shadowBG[d];
      else              rowBuf[x] = bit ? COLOR_INK    : COLOR_BG;
    }
    tft.writePixels(rowBuf, winW);
  }
  tft.endWrite();
}

float easeInOut(float t) { return t * t * (3.0f - 2.0f * t); }

void swapCanvases() {
  GFXcanvas1* t = shown;
  shown = spare;
  spare = t;
}

void showView() {
  if (!ensureCache(topLine)) {
    connected = false;
    drawMessage("PC 연결 없음", "book_server.py 실행 후 OK", COLOR_ERR);
    return;
  }
  renderView(spare, topLine);
  if (shownValid) blitDiff(spare, shown);
  else            blitWindow(spare, SCREEN_W);
  swapCanvases();
  shownValid = true;
  drawFooter();
  lastChangeMs = millis();
}

// Turn the page with an animation. dir: +1 next, -1 previous.
// Only the part of the screen that actually changes is redrawn each frame.
void flipPage(int dir, int32_t newTop, int newScroll) {
  if (!shownValid) {                               // make sure the old page is on screen
    renderView(shown, topLine);
    blitWindow(shown, SCREEN_W);
    shownValid = true;
  }

  if (!ensureCache(newTop)) {
    connected = false;
    drawMessage("PC 연결 없음", "book_server.py 실행 후 OK", COLOR_ERR);
    return;
  }
  renderView(spare, newTop);                       // destination page

  GFXcanvas1* oldPg = shown;
  GFXcanvas1* newPg = spare;

  int fPrev = (dir > 0) ? SCREEN_W : 0;

  for (int i = 1; i < FLIP_FRAMES; i++) {
    float e = easeInOut((float)i / FLIP_FRAMES);

    if (dir > 0) {
      int f = (int)(SCREEN_W * (1.0f - e));        // old page folds away to the left
      if (f < 1) f = 1;
      if (f >= fPrev) continue;
      int win = fPrev + SHADOW_W;
      drawFlipFrame(oldPg, newPg, f, win);
      fPrev = f;
    } else {
      int f = (int)(SCREEN_W * e);                 // previous page unfolds from the left
      if (f < 1) f = 1;
      if (f <= fPrev) continue;
      int win = f + SHADOW_W;
      drawFlipFrame(newPg, oldPg, f, win);
      fPrev = f;
    }
  }

  // final: put the destination page on screen
  if (dir > 0) blitWindow(newPg, fPrev + SHADOW_W);
  else         blitWindow(newPg, SCREEN_W);

  swapCanvases();                                  // shown = destination page
  topLine = newTop;
  scrollCount = newScroll;
  drawFooter();
  lastChangeMs = millis();
}

// ---------------- Library ----------------
void swapAndShow() {
  swapCanvases();
  shownValid = true;
}

void showMenu() {
  if (menuSel < menuTop) menuTop = menuSel;
  if (menuSel >= menuTop + (MAX_LINES - 1)) menuTop = menuSel - (MAX_LINES - 2);

  spare->fillScreen(0);
  u8g2.begin(*spare);
  u8g2.setFont(u8g2_font_unifont_t_korean2);
  u8g2.setFontMode(1);

  u8g2.setForegroundColor(1);
  u8g2.setCursor(TEXT_X, (TEXT_TOP - TEXT_Y) + 14);
  u8g2.print("서재");
  spare->drawFastHLine(8, (TEXT_TOP - TEXT_Y) + 14 + 5, SCREEN_W - 16, 1);

  for (int r = 0; r < MAX_LINES - 1; r++) {
    int idx = menuTop + r;
    if (idx >= bookCount) break;

    int baseline = (TEXT_TOP - TEXT_Y) + 14 + (r + 1) * LINE_PITCH;
    bool sel = (idx == menuSel);

    if (sel) spare->fillRect(4, baseline - 15, SCREEN_W - 8, 18, 1);
    u8g2.setForegroundColor(sel ? 0 : 1);
    u8g2.setCursor(TEXT_X + 4, baseline);
    u8g2.print(bookTitle[idx]);
  }

  if (shownValid) blitDiff(spare, shown);
  else            blitWindow(spare, SCREEN_W);
  swapAndShow();

  footerText("OK:open  hold OK:library", 0);
  lastChangeMs = millis();
}

void menuMove(int d) {
  if (bookCount == 0) return;
  menuSel = (menuSel + d + bookCount) % bookCount;
  showMenu();
}

void loadLibrary() {
  mode = MODE_MENU;
  drawMessage("NU40 E-BOOK", "PC 연결 중...", COLOR_ACCENT);

  if (!sendCommand("LIST", 3000) || !parseBooks() || bookCount == 0) {
    connected = false;
    bookCount = 0;
    drawMessage("PC 연결 없음", "book_server.py 실행 후 OK", COLOR_ERR);
    return;
  }

  connected = true;
  if (menuSel >= bookCount) menuSel = 0;
  showMenu();
}

void openBook(int index) {
  char cmd[16];
  snprintf(cmd, sizeof(cmd), "OPEN %d", index);

  if (!sendCommand(cmd, 5000) || !fetchLines(-1, FETCH_LINES)) {
    connected = false;
    drawMessage("PC 연결 없음", "book_server.py 실행 후 OK", COLOR_ERR);
    return;
  }

  mode = MODE_READER;
  connected = true;
  topLine = cacheStart;
  scrollCount = 0;
  markedTop = topLine;
  showView();
}

void openLibrary() {
  if (mode == MODE_READER && topLine != markedTop) {   // save position first
    Serial.print("MARK ");
    Serial.println((long)topLine);
    markedTop = topLine;
  }
  mode = MODE_MENU;
  if (bookCount == 0) loadLibrary();
  else                showMenu();
}

// ---------------- Navigation ----------------
void pageTurn(int dir) {
  if (!connected) return;
  if (dir > 0) {
    if (topLine + MAX_LINES >= totalLines) return;
    flipPage(+1, topLine + MAX_LINES, 0);
  } else {
    if (topLine <= 0) return;
    int32_t t = topLine - MAX_LINES;
    flipPage(-1, t < 0 ? 0 : t, 0);
  }
}

void jumpPages(int pages) {
  if (!connected) return;
  int32_t t = topLine + (int32_t)pages * MAX_LINES;
  if (t < 0) t = 0;
  int32_t last = totalLines > MAX_LINES ? totalLines - MAX_LINES : 0;
  if (t > last) t = last;
  if (t == topLine) return;
  topLine = t;
  scrollCount = 0;
  showView();
}

void reloadView() {
  cacheCount = 0;                                  // force refetch
  connected = true;
  showView();                                      // sets connected=false on failure
}

void shortOK() {
  if (mode == MODE_MENU) {
    if (bookCount == 0) loadLibrary();
    else                openBook(menuSel);
  } else {
    reloadView();
  }
}

void onNavButton(int a) {   // int: Arduino auto-prototypes precede enum Action
  if (mode == MODE_MENU) {
    if (a == ACT_NEXT || a == ACT_JUMP_FWD)       menuMove(+1);
    else if (a == ACT_PREV || a == ACT_JUMP_BACK) menuMove(-1);
    return;
  }
  switch (a) {
    case ACT_NEXT:      pageTurn(+1);    break;
    case ACT_PREV:      pageTurn(-1);    break;
    case ACT_JUMP_FWD:  jumpPages(+10);  break;
    case ACT_JUMP_BACK: jumpPages(-10);  break;
    default: break;
  }
}

unsigned long centerDownAt = 0;
bool centerLongDone = false;

void dropQueuedEncoder() {
  noInterrupts();
  lastPosition = encoderPosition;
  interrupts();
}

void updateButtons() {
  unsigned long now = millis();

  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
    Button& b = buttons[i];
    bool pressed = digitalRead(b.pin) == LOW;

    if (pressed != b.rawState) {
      b.rawState = pressed;
      b.changedAt = now;
    }

    if (now - b.changedAt >= DEBOUNCE_MS && b.stableState != b.rawState) {
      b.stableState = b.rawState;

      if (b.action == ACT_RELOAD) {                // OK: short = action, long = library
        if (b.stableState) {
          centerDownAt = now;
          centerLongDone = false;
        } else if (!centerLongDone) {
          shortOK();
          dropQueuedEncoder();
        }
      } else if (b.stableState) {
        onNavButton(b.action);
        dropQueuedEncoder();
      }
    }
  }

  Button& ok = buttons[0];
  if (ok.stableState && !centerLongDone && now - centerDownAt >= LONG_PRESS_MS) {
    centerLongDone = true;
    openLibrary();
    dropQueuedEncoder();
  }
}

void updateEncoder() {
  noInterrupts();
  int32_t position = encoderPosition;
  interrupts();

  int32_t delta = position - lastPosition;
  if (delta == 0) return;
  lastPosition = position;

  if (mode == MODE_MENU) {
    menuMove(delta > 0 ? 1 : -1);
    return;
  }
  if (!connected) return;

  int dir = delta > 0 ? 1 : -1;
  int n = abs(delta);
  if (n > 12) n = 12;

  bool changed = false;

  while (n-- > 0) {
    if (dir > 0) {
      if (scrollCount < SCROLL_LINES) {
        if (topLine + MAX_LINES < totalLines) {    // still text below
          topLine++;
          scrollCount++;
          changed = true;
        } else {
          break;
        }
      } else {
        if (topLine + MAX_LINES < totalLines) {
          if (changed) { showView(); changed = false; }
          flipPage(+1, topLine + MAX_LINES, 0);
          dropQueuedEncoder();                     // discard queued turns
        }
        break;
      }
    } else {
      if (scrollCount > 0) {
        topLine--;
        scrollCount--;
        changed = true;
      } else {
        if (topLine > 0) {
          if (changed) { showView(); changed = false; }
          int32_t t = topLine - MAX_LINES;
          flipPage(-1, t < 0 ? 0 : t, SCROLL_LINES);
          dropQueuedEncoder();
        }
        break;
      }
    }
  }

  if (changed) showView();
}

// save the reading position shortly after the user stops moving
void updateBookmark() {
  if (mode != MODE_READER || !connected || topLine == markedTop) return;
  if (millis() - lastChangeMs < 800) return;
  Serial.print("MARK ");
  Serial.println((long)topLine);
  markedTop = topLine;
}

// ---------------- Setup / loop ----------------
void setup() {
  Serial.begin(115200);

  pinMode(ENCA, INPUT_PULLUP);
  pinMode(ENCB, INPUT_PULLUP);
  for (uint8_t i = 0; i < BUTTON_COUNT; i++) {
    pinMode(buttons[i].pin, INPUT_PULLUP);
  }

  previousAB = (digitalRead(ENCA) << 1) | digitalRead(ENCB);
  attachInterrupt(digitalPinToInterrupt(ENCA), encoderISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENCB), encoderISR, CHANGE);

  tft.init(240, 320);
  tft.setRotation(LCD_ROTATION);
  tft.fillScreen(COLOR_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COLOR_BORDER);

  shown    = new GFXcanvas1(SCREEN_W, TEXT_H);
  spare    = new GFXcanvas1(SCREEN_W, TEXT_H);
  cvFooter = new GFXcanvas1(SCREEN_W, FOOTER_H);
  buildShadeTables();

  tft.fillRect(0, TEXT_Y, SCREEN_W, TEXT_H, COLOR_BG);
  delay(800);                                      // let USB serial enumerate

  loadLibrary();
}

void loop() {
  updateButtons();
  updateEncoder();
  updateBookmark();
}
