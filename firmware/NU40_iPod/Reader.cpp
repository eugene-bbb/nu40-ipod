#include "Reader.h"
#include "Config.h"
#include "Gfx.h"
#include "Link.h"
#include "Battery.h"

// ---------------- Settings ----------------
#define RX_TIMEOUT_MS  3000
#define SCROLL_LINES     16     // line scrolls before the knob flips the page
#define FLIP_FRAMES      10     // page-turn animation frames

// ---------------- Layout (landscape 320x240) ----------------
#define TEXT_Y       4          // text region on screen (y .. y+TEXT_H)
#define TEXT_H     218
#define TEXT_X       8
#define TEXT_TOP     8          // first text line top (screen y)
#define LINE_PITCH  19
#define MAX_LINES   11          // lines per page

#define FOOTER_Y  222
#define FOOTER_H  (SCREEN_H - FOOTER_Y)

// ---------------- Colors (warm paper / warm black) ----------------
#define COLOR_BG      0xF79C    // warm off-white
#define COLOR_INK     0x3165    // warm black
#define COLOR_MUTED   0x944F    // warm gray
#define COLOR_ACCENT  0xA327    // warm brown
#define COLOR_BORDER  0xD677    // light beige line
#define COLOR_ERR     0xA9E5    // brick red

#define SHADOW_W     12         // page-turn shadow width (px)
#define LEAF_SH       8         // shading on the turning page edge (px)

static GFXcanvas1* shown    = nullptr;   // 1-bit page currently on screen (320 x TEXT_H)
static GFXcanvas1* spare    = nullptr;   // 1-bit page being prepared
static GFXcanvas1* cvFooter = nullptr;   // 1-bit footer strip (320 x 18)
static bool shownValid = false;          // false after a message overwrote the text area
static bool tablesBuilt = false;

static uint16_t shadowBG[SHADOW_W], shadowInk[SHADOW_W];
static uint16_t plainLUT[17];
static uint16_t leafLUT[LEAF_SH][17];
static uint16_t rowBuf[SCREEN_W];
static uint16_t preSum[SCREEN_W + 1];
static uint16_t cs0[SCREEN_W], cs1[SCREEN_W];

// ---------------- Book / line cache ----------------
#define CACHE_LINES   60
#define FETCH_LINES   44
#define R_LINE_MAX    96

static char    cacheLine[CACHE_LINES][R_LINE_MAX];
static int32_t cacheStart = 0;
static int32_t cacheCount = 0;
static int32_t totalLines = 0;

static char     rxBuf[5120];
static uint16_t rxLen = 0;

static bool    rdOk = false;            // the phone answered the last request
static int32_t topLine = 0;             // first visible line
static int     scrollCount = 0;         // line scrolls since the last page turn
static int32_t markedTop = -1;
static uint32_t lastChangeMs = 0;

// ---------------- Library ----------------
#define MAX_BOOKS       30
#define BOOK_TITLE_MAX  64
static char bookTitle[MAX_BOOKS][BOOK_TITLE_MAX];
static int  bookCount = 0;

// ---------------- Color helpers ----------------
static uint16_t scaleColor(uint16_t c, uint16_t k) {      // k: 0..256
  uint16_t r = (((c >> 11) & 31) * k) >> 8;
  uint16_t g = (((c >> 5) & 63) * k) >> 8;
  uint16_t b = ((c & 31) * k) >> 8;
  return (r << 11) | (g << 5) | b;
}

static uint16_t blend565(uint16_t a, uint16_t b, int lvl) {   // lvl 0..16 : a -> b
  int r = (((a >> 11) & 31) * (16 - lvl) + ((b >> 11) & 31) * lvl) / 16;
  int g = (((a >> 5) & 63)  * (16 - lvl) + ((b >> 5) & 63)  * lvl) / 16;
  int bl = ((a & 31)        * (16 - lvl) + (b & 31)         * lvl) / 16;
  return (r << 11) | (g << 5) | bl;
}

static void buildShadeTables() {
  if (tablesBuilt) return;
  tablesBuilt = true;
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

static bool ensureCanvases() {
  if (shown && spare && cvFooter) return true;
  if (!shown)    shown    = new GFXcanvas1(SCREEN_W, TEXT_H);
  if (!spare)    spare    = new GFXcanvas1(SCREEN_W, TEXT_H);
  if (!cvFooter) cvFooter = new GFXcanvas1(SCREEN_W, FOOTER_H);
  return shown && spare && cvFooter;
}

// ---------------- Host (phone) link ----------------
static bool sendCommand(const char* cmd, uint32_t timeoutMs) {
  return linkRequest(cmd, rxBuf, sizeof(rxBuf), rxLen, timeoutMs);
}

static bool parseLines() {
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
    if (n > R_LINE_MAX - 1) {                       // cut on a UTF-8 boundary
      n = R_LINE_MAX - 1;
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

static bool fetchLines(int32_t start, int count) {
  char cmd[32];
  snprintf(cmd, sizeof(cmd), "GET %ld %d", (long)start, count);
  if (!sendCommand(cmd, RX_TIMEOUT_MS)) return false;
  return parseLines();
}

static bool parseBooks() {
  rxBuf[rxLen] = '\0';

  char* nl = strchr(rxBuf, '\n');
  if (strncmp(rxBuf, "BOOKS ", 6) != 0) return false;
  if (nl) *nl = '\0';

  int n = atoi(rxBuf + 6);
  if (n > MAX_BOOKS) n = MAX_BOOKS;
  if (n < 0) n = 0;

  char* p = nl ? nl + 1 : nullptr;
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

static const char* getLine(int32_t i) {
  if (i < cacheStart || i >= cacheStart + cacheCount) return "";
  return cacheLine[i - cacheStart];
}

// make sure lines [top, top+MAX_LINES) are cached
static bool ensureCache(int32_t top) {
  bool covered = top >= cacheStart &&
                 (top + MAX_LINES <= cacheStart + cacheCount ||
                  cacheStart + cacheCount >= totalLines);
  if (covered && cacheCount > 0) return true;

  int32_t start = top - MAX_LINES;
  if (start < 0) start = 0;
  return fetchLines(start, FETCH_LINES);
}

// ---------------- Drawing ----------------
static void drawMessage(const char* line1, const char* line2, uint16_t color) {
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
// flash). Only redrawn when the text changes; the progress bar only repaints
// the part that moved. Left = page / percent, right = battery.
static char lastFooter[64] = "";
static int  barW = 0;

static void footerText(const char* left, const char* right, int nw) {
  if (nw > barW)      tft.fillRect(barW, 0, nw - barW, 3, COLOR_ACCENT);
  else if (nw < barW) tft.fillRect(nw, 0, barW - nw, 3, COLOR_BORDER);
  barW = nw;

  char key[64];
  snprintf(key, sizeof(key), "%s|%s", left, right);
  if (strcmp(key, lastFooter) == 0) return;
  strncpy(lastFooter, key, sizeof(lastFooter) - 1);
  lastFooter[sizeof(lastFooter) - 1] = '\0';

  cvFooter->fillScreen(0);
  cvFooter->drawFastHLine(8, 0, SCREEN_W - 16, 1);

  u8g2.begin(*cvFooter);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.setFontMode(1);                       // must come AFTER setFont()
  u8g2.setForegroundColor(1);
  u8g2.setCursor(TEXT_X, 13);
  u8g2.print(left);
  int rw = u8g2.getUTF8Width(right);
  u8g2.setCursor(SCREEN_W - 8 - rw, 13);
  u8g2.print(right);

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

static void drawFooter() {
  int32_t pages = (totalLines + MAX_LINES - 1) / MAX_LINES;
  int32_t page  = topLine / MAX_LINES + 1;
  int32_t end   = topLine + MAX_LINES;
  if (end > totalLines) end = totalLines;
  int pct = totalLines > 0 ? (int)((long)end * 100 / totalLines) : 0;
  int nw  = totalLines > 0 ? (int)((long)SCREEN_W * end / totalLines) : 0;

  char left[40];
  snprintf(left, sizeof(left), "%ld / %ld   %d%%", (long)page, (long)pages, pct);

  char right[16] = "";
  const BatteryState& b = batteryGet();
  if (b.valid) snprintf(right, sizeof(right), "%s%u%%", (b.charging || b.full) ? "+" : "", (unsigned)b.percent);

  footerText(left, right, nw);
}

// render one page (starting at 'top') into a 1-bit canvas
static void renderView(GFXcanvas1* cv, int32_t top) {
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
static void blitWindow(GFXcanvas1* cv, int w) {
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
static void blitDiff(GFXcanvas1* now, GFXcanvas1* prev) {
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
static void drawFlipFrame(GFXcanvas1* leaf, GFXcanvas1* base, int f, int winW) {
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

static float easeInOut(float t) { return t * t * (3.0f - 2.0f * t); }

static void swapCanvases() {
  GFXcanvas1* t = shown;
  shown = spare;
  spare = t;
}

static void showLinkLost() {
  rdOk = false;
  drawMessage("iPhone 연결 없음", "앱을 열고 OK를 누르세요", COLOR_ERR);
}

static void showView() {
  if (!ensureCache(topLine)) {
    showLinkLost();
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
static void flipPage(int dir, int32_t newTop, int newScroll) {
  if (!shownValid) {                               // make sure the old page is on screen
    renderView(shown, topLine);
    blitWindow(shown, SCREEN_W);
    shownValid = true;
  }

  if (!ensureCache(newTop)) {
    showLinkLost();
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
ReaderResult readerLoadLibrary() {
  bookCount = 0;
  if (!linkReady()) return RD_NO_LINK;
  if (!sendCommand("LIST", 4000) || !parseBooks()) return RD_NO_LINK;
  return bookCount > 0 ? RD_OK : RD_EMPTY;
}

int readerBookCount() { return bookCount; }

const char* readerBookTitle(int i) {
  if (i < 0 || i >= bookCount) return "";
  return bookTitle[i];
}

bool readerOpen(int index) {
  if (!ensureCanvases()) return false;
  buildShadeTables();

  char cmd[16];
  snprintf(cmd, sizeof(cmd), "OPEN %d", index);
  if (!sendCommand(cmd, 5000) || !fetchLines(-1, FETCH_LINES)) return false;

  tft.fillScreen(COLOR_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COLOR_BORDER);
  barW = 0;
  lastFooter[0] = '\0';
  shownValid = false;

  rdOk = true;
  topLine = cacheStart;
  scrollCount = 0;
  markedTop = topLine;
  showView();
  inputFlushEncoder();
  return true;
}

static void saveMark() {
  if (topLine == markedTop) return;
  linkSendf("MARK %ld", (long)topLine);
  markedTop = topLine;
}

void readerClose() {
  saveMark();
  u8g2.begin(tft);                                 // the reader had bound u8g2 to its canvases
  shownValid = false;
}

// ---------------- Navigation ----------------
static void pageTurn(int dir) {
  if (!rdOk) return;
  if (dir > 0) {
    if (topLine + MAX_LINES >= totalLines) return;
    flipPage(+1, topLine + MAX_LINES, 0);
  } else {
    if (topLine <= 0) return;
    int32_t t = topLine - MAX_LINES;
    flipPage(-1, t < 0 ? 0 : t, 0);
  }
}

static void jumpPages(int pages) {
  if (!rdOk) return;
  int32_t t = topLine + (int32_t)pages * MAX_LINES;
  if (t < 0) t = 0;
  int32_t last = totalLines > MAX_LINES ? totalLines - MAX_LINES : 0;
  if (t > last) t = last;
  if (t == topLine) return;
  topLine = t;
  scrollCount = 0;
  showView();
}

static void reloadView() {
  cacheCount = 0;                                  // force refetch
  rdOk = true;
  showView();                                      // clears rdOk on failure
}

void readerEvent(InputEvent e) {
  switch (e) {
    case EV_RIGHT: pageTurn(+1);    break;
    case EV_LEFT:  pageTurn(-1);    break;
    case EV_DOWN:  jumpPages(+10);  break;
    case EV_UP:    jumpPages(-10);  break;
    case EV_OK:    reloadView();    break;
    default: return;
  }
  inputFlushEncoder();
}

void readerEncoder(int delta) {
  if (delta == 0 || !rdOk) return;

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
          inputFlushEncoder();                     // discard queued turns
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
          inputFlushEncoder();
        }
        break;
      }
    }
  }

  if (changed) showView();
}

void readerTick() {
  if (!rdOk) return;

  // save the reading position shortly after the user stops moving
  if (topLine != markedTop && (uint32_t)(millis() - lastChangeMs) >= 800) saveMark();

  // battery text in the footer follows the real value
  if (shownValid) drawFooter();
}

void readerRefresh() {
  if (shown && shownValid) blitWindow(shown, SCREEN_W);
}

void readerRepaintAll() {
  if (!shown || !shownValid) return;
  tft.fillScreen(COLOR_BG);
  tft.fillRect(0, 0, SCREEN_W, 3, COLOR_BORDER);
  barW = 0;
  lastFooter[0] = '\0';
  blitWindow(shown, SCREEN_W);
  drawFooter();
}
