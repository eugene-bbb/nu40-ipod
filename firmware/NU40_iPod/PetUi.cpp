#include "PetUi.h"
#include "Pet.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include <math.h>

// Layout (320 x 240): status bar | scene 160x120 + gauges | info line | 6 action tiles | label
#define SC_X 8
#define SC_Y 30
#define SC_W 160
#define SC_H 120
#define FLOOR_Y 84
#define GX 176                    // gauge column
#define INFO_Y 154
#define TILE_Y 180
#define TILE_W 46
#define TILE_H 40
#define LABEL_BASE 236

static GFXcanvas16* cv = nullptr;
static uint32_t frame = 0, nextFrameMs = 0;
enum Eff : uint8_t { EF_NONE, EF_EAT, EF_SNACK, EF_CLEAN, EF_HEAL, EF_LOVE, EF_NO };
static Eff eff = EF_NONE;
static int effLeft = 0;
static int sel = 0;
enum Mode : uint8_t { PM_MAIN, PM_GAME, PM_GAME_END };
static Mode mode = PM_MAIN;

// mini game: guess which way the pet looks
#define G_ROUNDS 5
static int gRound = 0, gWins = 0, gTarget = 0, gGuess = 0;
static bool gReveal = false;
static uint32_t gRevealUntil = 0;
static uint8_t gResult[G_ROUNDS];

static char msg[48];
static uint32_t msgUntil = 0;
static uint8_t shownG[5] = {255, 255, 255, 255, 255};
static uint32_t shownKey = 0xFFFFFFFF;      // what the info line shows
static uint8_t shownStage = 255, shownSleep = 255;
static uint32_t infoKey() { const PetData& p = petGet(); return ((uint32_t)p.stage << 24) | ((uint32_t)petGrowthPercent() << 16) | ((uint32_t)p.candy << 8) | (p.form << 4) | (p.name[0] & 15); }

static inline uint16_t mix(uint16_t a, uint16_t b) {            // 50/50 blend of two RGB565 colours
  return (uint16_t)((((a & 0xF7DE) >> 1) + ((b & 0xF7DE) >> 1)));
}

// ------------------------------------------------------------ small shape helpers (on the scene canvas)
static void arc(int cx, int cy, int r, float a0, float a1, uint16_t col, int th) {
  for (float a = a0; a <= a1; a += 0.14f) {
    const int x = cx + (int)(cosf(a) * r), y = cy + (int)(sinf(a) * r);
    if (th > 1) cv->fillCircle(x, y, th / 2, col); else cv->drawPixel(x, y, col);
  }
}
static void heart(int x, int y, int s, uint16_t c) {            // x,y = centre
  cv->fillCircle(x - s / 2, y - s / 4, s / 2 + 1, c);
  cv->fillCircle(x + s / 2, y - s / 4, s / 2 + 1, c);
  cv->fillTriangle(x - s - 1, y - s / 6, x + s + 1, y - s / 6, x, y + s, c);
}
static void star5(int cx, int cy, int r, uint16_t c) {
  int px[10], py[10];
  for (int i = 0; i < 10; i++) {
    const float a = -1.5708f + i * 0.62832f;
    const float rr = (i % 2 == 0) ? r : r * 0.45f;
    px[i] = cx + (int)(cosf(a) * rr);
    py[i] = cy + (int)(sinf(a) * rr);
  }
  for (int i = 0; i < 10; i++) cv->fillTriangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], c);
}

static void palette(const PetData& p, uint16_t& m, uint16_t& l, uint16_t& d) {
  switch (p.stage) {
    case PET_BABY:  m = RGB565(150, 205, 255); l = RGB565(222, 241, 255); d = RGB565(96, 148, 222); break;
    case PET_CHILD: m = RGB565(160, 230, 170); l = RGB565(228, 250, 228); d = RGB565(92, 168, 108); break;
    case PET_TEEN:  m = RGB565(204, 172, 250); l = RGB565(240, 228, 255); d = RGB565(140, 108, 212); break;
    default:
      if (p.form == 0)      { m = RGB565(255, 205, 70);  l = RGB565(255, 240, 190); d = RGB565(232, 150, 30); }
      else if (p.form == 1) { m = RGB565(255, 150, 185); l = RGB565(255, 226, 236); d = RGB565(226, 96, 142); }
      else                  { m = RGB565(100, 205, 205); l = RGB565(206, 243, 241); d = RGB565(52, 150, 160); }
  }
  if (p.sick) { const uint16_t g = RGB565(150, 200, 110); m = mix(m, g); l = mix(l, g); d = mix(d, g); }
}

// ------------------------------------------------------------ the pet
enum Mood : uint8_t { MD_NORMAL, MD_HAPPY, MD_SAD, MD_SLEEP, MD_SICK, MD_EAT };

static void drawEye(int ex, int ey, int r, Mood mood, bool blink, int look, bool right) {
  const uint16_t K = RGB565(40, 36, 50);
  if (mood == MD_SLEEP || blink) { cv->fillRect(ex - r, ey, 2 * r + 1, 2, K); return; }
  if (mood == MD_HAPPY) { arc(ex, ey + r / 2 + 1, r, 3.6f, 5.8f, K, 2); return; }
  if (mood == MD_SICK) {
    cv->drawLine(ex - r + 1, ey - r + 1, ex + r - 1, ey + r - 1, K); cv->drawLine(ex - r + 1, ey + r - 1, ex + r - 1, ey - r + 1, K);
    cv->drawLine(ex - r + 2, ey - r + 1, ex + r, ey + r - 1, K);     cv->drawLine(ex - r + 2, ey + r - 1, ex + r, ey - r + 1, K);
    return;
  }
  cv->fillCircle(ex + look, ey, r, K);
  cv->fillCircle(ex + look - r / 3, ey - r / 3, max(1, r / 3), 0xFFFF);
  if (mood == MD_SAD) {                                         // worried brows
    if (right) cv->drawLine(ex - r, ey - r - 3, ex + r, ey - r - 1, K); else cv->drawLine(ex - r, ey - r - 1, ex + r, ey - r - 3, K);
  }
}

static void drawMouth(int cx, int my, Mood mood, int scale) {
  const uint16_t K = RGB565(40, 36, 50), R = RGB565(230, 90, 100);
  switch (mood) {
    case MD_HAPPY:
      cv->fillRoundRect(cx - 5 * scale, my - 2, 10 * scale, 6 * scale, 3, K);
      cv->fillRoundRect(cx - 3 * scale, my + 2 * scale, 6 * scale, 2 * scale, 1, R);
      break;
    case MD_SAD:   arc(cx, my + 7 * scale, 5 * scale, 3.8f, 5.6f, K, 2); break;
    case MD_SLEEP: cv->fillCircle(cx, my + 1, 2, K); break;
    case MD_SICK:  cv->drawLine(cx - 5, my + 2, cx - 2, my, K); cv->drawLine(cx - 2, my, cx + 1, my + 3, K); cv->drawLine(cx + 1, my + 3, cx + 5, my + 1, K); break;
    case MD_EAT: {
      const int o = (frame % 2) ? 5 : 3;
      cv->fillCircle(cx, my + 2, o * scale / 1, K);
      cv->fillCircle(cx, my + 3 + o / 2, max(1, o - 2), R);
      break;
    }
    default: arc(cx, my - 1, 4 * scale, 0.5f, 2.64f, K, 2);
  }
}

// cx = centre x, by = feet y. dx: pupils look left/right.
static void drawPet(int cx, int by, Mood mood, int look) {
  const PetData& p = petGet();
  uint16_t M, L, D;
  palette(p, M, L, D);
  const uint16_t K = RGB565(40, 36, 50);
  const bool blink = (frame % 22) == 0;

  if (p.stage == PET_EGG) {
    const int wob = (frame % 6 < 2) ? -2 : (frame % 6 < 4 ? 2 : 0);
    const int x = cx + (p.eggMin > 0 ? wob : 0);
    cv->fillRoundRect(x - 15, by - 44, 30, 30, 13, RGB565(250, 244, 228));
    cv->fillRoundRect(x - 17, by - 34, 34, 34, 17, RGB565(250, 244, 228));
    cv->fillCircle(x - 7, by - 14, 4, RGB565(150, 205, 255));
    cv->fillCircle(x + 6, by - 24, 3, RGB565(255, 190, 200));
    cv->fillCircle(x + 5, by - 9, 3, RGB565(190, 232, 190));
    cv->fillCircle(x - 6, by - 33, 2, RGB565(255, 220, 120));
    if (p.eggMin >= 1) {                                        // cracks
      cv->drawLine(x - 2, by - 40, x + 2, by - 33, D); cv->drawLine(x + 2, by - 33, x - 1, by - 28, D); cv->drawLine(x - 1, by - 28, x + 4, by - 22, D);
    }
    return;
  }
  if (p.stage == PET_GONE) { star5(cx, by - 40, 22, RGB565(255, 230, 140)); star5(cx, by - 40, 12, 0xFFFF); return; }

  static const int8_t W[] = {0, 44, 54, 62, 72};
  static const int8_t H[] = {0, 38, 48, 56, 64};
  const int bob = (p.sleeping || mood == MD_SICK) ? ((frame % 8 < 4) ? 1 : 0) : (int)(sinf(frame * 0.9f) * 2.0f);
  const int w = W[p.stage] - bob, h = H[p.stage] + bob;
  const int x = cx - w / 2, y = by - h;
  const int r = min(w, h) / 2 - 1;

  // things behind the body
  if (p.stage == PET_BABY) {
    cv->fillTriangle(cx - 3, y + 2, cx + 3, y + 2, cx, y - 6, D);
  } else if (p.stage == PET_CHILD) {
    cv->fillTriangle(x + 5, y + 8, x + 9, y - 7, x + 20, y + 3, M);  cv->fillTriangle(x + w - 5, y + 8, x + w - 9, y - 7, x + w - 20, y + 3, M);
    cv->fillTriangle(x + 8, y + 5, x + 10, y - 2, x + 15, y + 3, L);  cv->fillTriangle(x + w - 8, y + 5, x + w - 10, y - 2, x + w - 15, y + 3, L);
  } else if (p.stage == PET_TEEN) {
    cv->fillTriangle(x + 4, y + 10, x + 6, y - 13, x + 22, y + 3, M); cv->fillTriangle(x + w - 4, y + 10, x + w - 6, y - 13, x + w - 22, y + 3, M);
    cv->fillTriangle(x + 8, y + 6, x + 9, y - 5, x + 16, y + 2, D);   cv->fillTriangle(x + w - 8, y + 6, x + w - 9, y - 5, x + w - 16, y + 2, D);
    cv->fillCircle(x + w + 1, by - 14, 7, D);                          // tail
  } else if (p.stage == PET_ADULT) {
    if (p.form == 0) {
      cv->fillTriangle(x + 4, y + 12, x + 4, y - 16, x + 26, y + 3, M);  cv->fillTriangle(x + w - 4, y + 12, x + w - 4, y - 16, x + w - 26, y + 3, M);
      cv->fillTriangle(x + 9, y + 7, x + 9, y - 8, x + 19, y + 2, L);    cv->fillTriangle(x + w - 9, y + 7, x + w - 9, y - 8, x + w - 19, y + 2, L);
      arc(x + w + 3, by - 18, 12, -1.2f, 1.6f, D, 5);                    // tail
    } else if (p.form == 1) {
      cv->fillCircle(x + 11, y + 6, 11, M); cv->fillCircle(x + w - 11, y + 6, 11, M);
      cv->fillCircle(x + 11, y + 6, 6, D);  cv->fillCircle(x + w - 11, y + 6, 6, D);
    } else {
      cv->fillRoundRect(x - 6, y + 2, 14, 40, 7, D); cv->fillRoundRect(x + w - 8, y + 2, 14, 40, 7, D);
      cv->fillRoundRect(x - 3, y + 6, 8, 32, 4, M);  cv->fillRoundRect(x + w - 5, y + 6, 8, 32, 4, M);
    }
  }
  // feet
  cv->fillCircle(cx - w / 4, by - 2, 6, D);
  cv->fillCircle(cx + w / 4, by - 2, 6, D);
  // body + belly
  cv->fillRoundRect(x, y, w, h, r, M);
  cv->fillRoundRect(x + w / 5, y + h * 45 / 100, w * 3 / 5, h * 48 / 100, r / 2, L);
  if (p.stage >= PET_TEEN) { cv->fillCircle(x + 1, y + h * 6 / 10, 5, M); cv->fillCircle(x + w - 1, y + h * 6 / 10, 5, M); }   // arms
  if (p.stage == PET_ADULT && p.form == 0) star5(cx, y + 9, 6, RGB565(255, 245, 140));
  if (p.stage == PET_ADULT && p.form == 1) heart(cx, y + h * 70 / 100, 5, RGB565(255, 170, 190));

  // face
  const int ey = y + h * 38 / 100;
  const int er = p.stage == PET_BABY ? 4 : (p.stage == PET_CHILD ? 4 : 5);
  const int ed = w * 22 / 100;
  drawEye(cx - ed, ey, er, mood, blink, look, false);
  drawEye(cx + ed, ey, er, mood, blink, look, true);
  if (mood != MD_SICK && mood != MD_SLEEP && mood != MD_SAD) {                 // blush
    const uint16_t B = RGB565(255, 160, 170);
    cv->fillCircle(cx - ed - er - 3, ey + 8, 4, mix(B, M)); cv->fillCircle(cx + ed + er + 3, ey + 8, 4, mix(B, M));
  }
  drawMouth(cx + look, y + h * 58 / 100, mood, p.stage >= PET_TEEN ? 1 : 1);
  if (mood == MD_SICK) { cv->fillCircle(x + w - 6, y + 6 + (frame % 4), 3, RGB565(120, 190, 255)); }   // sweat
}

static void drawPoop(int x, int y) {
  const uint16_t B = RGB565(140, 90, 50), B2 = RGB565(180, 125, 75);
  cv->fillCircle(x, y, 7, B); cv->fillCircle(x, y - 6, 5, B); cv->fillCircle(x, y - 11, 3, B);
  cv->fillCircle(x - 2, y - 2, 2, B2);
  cv->fillCircle(x - 3, y - 2, 1, 0xFFFF); cv->fillCircle(x + 3, y - 2, 1, 0xFFFF);
  if (frame % 6 < 3) { cv->drawLine(x + 9, y - 14, x + 11, y - 8, RGB565(150, 190, 120)); } else { cv->drawLine(x + 11, y - 14, x + 9, y - 8, RGB565(150, 190, 120)); }
}

static void drawRoom() {
  const bool night = petGet().sleeping;
  const uint16_t wall = night ? RGB565(30, 34, 66) : RGB565(255, 238, 206);
  const uint16_t wall2 = night ? RGB565(36, 40, 74) : RGB565(250, 228, 192);
  const uint16_t floorC = night ? RGB565(62, 48, 66) : RGB565(222, 184, 138);
  const uint16_t floor2 = night ? RGB565(52, 40, 58) : RGB565(205, 164, 118);
  cv->fillRect(0, 0, SC_W, FLOOR_Y, wall);
  for (int x = 0; x < SC_W; x += 20) cv->fillRect(x, 0, 10, FLOOR_Y, wall2);
  cv->fillRect(0, FLOOR_Y, SC_W, SC_H - FLOOR_Y, floorC);
  for (int y = FLOOR_Y + 12; y < SC_H; y += 14) cv->drawFastHLine(0, y, SC_W, floor2);
  cv->fillRect(0, FLOOR_Y - 3, SC_W, 4, night ? RGB565(80, 72, 110) : RGB565(240, 214, 170));
  // window
  cv->fillRoundRect(10, 8, 40, 36, 4, night ? RGB565(90, 84, 120) : RGB565(250, 250, 250));
  cv->fillRect(14, 12, 32, 28, night ? RGB565(14, 18, 44) : RGB565(150, 205, 255));
  cv->drawFastVLine(30, 12, 28, night ? RGB565(90, 84, 120) : RGB565(250, 250, 250));
  cv->drawFastHLine(14, 26, 32, night ? RGB565(90, 84, 120) : RGB565(250, 250, 250));
  if (night) {
    cv->fillCircle(38, 20, 5, RGB565(255, 240, 170)); cv->fillCircle(41, 18, 4, RGB565(14, 18, 44));
    cv->drawPixel(20, 18, 0xFFFF); cv->drawPixel(24, 33, 0xFFFF); cv->drawPixel(34, 34, 0xFFFF);
  } else {
    cv->fillCircle(38, 19, 5, RGB565(255, 220, 80));
    cv->fillCircle(22, 33, 4, 0xFFFF); cv->fillCircle(27, 31, 5, 0xFFFF); cv->fillCircle(32, 33, 4, 0xFFFF);
  }
  // picture frame
  cv->fillRoundRect(112, 12, 32, 24, 3, night ? RGB565(70, 60, 90) : RGB565(190, 140, 90));
  cv->fillRect(115, 15, 26, 18, night ? RGB565(40, 40, 70) : RGB565(255, 250, 235));
  heart(128, 23, 5, night ? RGB565(120, 70, 100) : RGB565(250, 120, 140));
}

static void drawEffects(int cx, int by, int pw) {
  const int f = effLeft;                       // counts down
  const int t = 14 - f;                        // steps since start
  switch (eff) {
    case EF_EAT: case EF_SNACK: {
      const uint16_t c = eff == EF_EAT ? RGB565(250, 244, 230) : RGB565(255, 90, 150);
      const int y = by - 70 + t * 3;
      if (t < 8) {
        if (eff == EF_EAT) { cv->fillRoundRect(cx - 9, y, 18, 8, 4, RGB565(220, 140, 70)); cv->fillCircle(cx, y - 2, 7, c); }
        else { cv->fillCircle(cx, y, 6, c); cv->fillTriangle(cx - 6, y, cx - 12, y - 4, cx - 12, y + 4, c); cv->fillTriangle(cx + 6, y, cx + 12, y - 4, cx + 12, y + 4, c); }
      }
      break;
    }
    case EF_CLEAN:
      for (int i = 0; i < 6; i++) {
        const int bx = 14 + i * 25 + ((frame + i) % 3) * 2, bY = SC_H - 8 - ((t * 7 + i * 13) % 100);
        cv->drawCircle(bx, bY, 4 + i % 3, RGB565(120, 190, 255)); cv->drawPixel(bx - 1, bY - 2, 0xFFFF);
      }
      break;
    case EF_HEAL:
      for (int i = 0; i < 4; i++) {
        const int px = cx - 24 + i * 16, py = by - 20 - t * 3 - i * 4;
        cv->fillRect(px - 1, py - 4, 3, 9, RGB565(60, 200, 110)); cv->fillRect(px - 4, py - 1, 9, 3, RGB565(60, 200, 110));
      }
      break;
    case EF_LOVE:
      for (int i = 0; i < 3; i++) heart(cx - 18 + i * 18, by - pw - 10 - t * 3 + (i % 2) * 6, 4, RGB565(255, 90, 130));
      break;
    case EF_NO:
      cv->fillCircle(cx + pw / 2 + 6, by - pw - 8, 3, RGB565(120, 190, 255));
      break;
    default: break;
  }
}

static void renderScene() {
  if (!cv) return;
  const PetData& p = petGet();
  drawRoom();
  // poop on the floor
  static const int PX[3] = {20, 134, 112};
  for (int i = 0; i < p.poop && i < 3; i++) drawPoop(PX[i], FLOOR_Y + 22 + (i == 2 ? 6 : 0));

  Mood mood = MD_NORMAL;
  int look = 0, cx = SC_W / 2;
  const int by = FLOOR_Y + 24;
  if (mode == PM_GAME || mode == PM_GAME_END) {
    mood = MD_NORMAL;
    if (gReveal) { look = gTarget * 3; cx += gTarget * 14; mood = gGuess == gTarget ? MD_HAPPY : MD_SAD; }
  } else if (p.sick) mood = MD_SICK;
  else if (p.sleeping) mood = MD_SLEEP;
  else if (eff == EF_EAT || eff == EF_SNACK) mood = MD_EAT;
  else if (eff == EF_LOVE) mood = MD_HAPPY;
  else if (p.hunger < 25 || p.happy < 25 || p.poop >= 2) mood = MD_SAD;
  else if (p.happy > 75) mood = MD_HAPPY;
  if (p.stage >= PET_BABY && p.stage <= PET_ADULT && !p.sleeping && mode == PM_MAIN && eff == EF_NONE)
    cx += (int)(sinf(frame * 0.09f) * 26.0f);                     // strolls around the room
  if (eff == EF_NO) cx += (frame % 2) ? 3 : -3;

  drawPet(cx, by, mood, look);
  if (p.sleeping) {
    cv->setTextColor(0xFFFF); cv->setTextSize(2); cv->setCursor(cx + 24, by - 76 + (frame % 8 < 4 ? 0 : 2)); cv->print("Z");
    cv->setTextSize(1); cv->setCursor(cx + 40, by - 88 + (frame % 8 < 4 ? 2 : 0)); cv->print("z");
  }
  if (eff != EF_NONE) drawEffects(cx, by, p.stage == PET_ADULT ? 64 : 50);
  tft.drawRGBBitmap(SC_X, SC_Y, cv->getBuffer(), SC_W, SC_H);
}

// ------------------------------------------------------------ gauges, info, tiles, label
static void gaugeValues(uint8_t* v) {
  const PetData& p = petGet();
  v[0] = p.hunger; v[1] = p.happy; v[2] = p.energy;
  v[3] = (uint8_t)max(0, 100 - p.poop * 34);
  v[4] = p.health;
}

static void drawGauge(int i, uint8_t val) {
  static const char* const LAB[] = {"배부름", "기분", "기력", "청결", "건강"};
  static const uint16_t COL[] = {C_ORANGE, C_PINK, C_BLUE, C_TEAL, C_GREEN};
  const int y = SC_Y + 2 + i * 24;
  bgFill(GX, y, SCREEN_W - GX - 6, 22);
  textDraw(GX + 2, y + 15, LAB[i], C_TEXT, FONT_KO);
  const int bx = GX + 54, bw = SCREEN_W - bx - 10;
  tft.fillRoundRect(bx, y + 5, bw, 10, 5, C_TRACK);
  const int fw = (int)val * bw / 100;
  if (fw > 1) tft.fillRoundRect(bx, y + 5, max(fw, 8), 10, 5, val < 25 ? C_RED : COL[i]);
  shownG[i] = val;
}

static void drawGauges(bool force) {
  uint8_t v[5];
  gaugeValues(v);
  for (int i = 0; i < 5; i++) if (force || v[i] != shownG[i]) drawGauge(i, v[i]);
}

static void drawInfo() {
  const PetData& p = petGet();
  bgFill(6, INFO_Y, SCREEN_W - 12, 24);
  char b[64], fit[64];
  if (p.stage == PET_EGG) snprintf(b, sizeof(b), "알 · 곧 깨어나요");
  else if (p.stage == PET_GONE) snprintf(b, sizeof(b), "%s · 별이 되었어요", p.name);
  else if (p.stage == PET_ADULT) snprintf(b, sizeof(b), "%s · %s %s", p.name, petStageName(), petFormName());
  else snprintf(b, sizeof(b), "%s · %s · 성장 %d%%", p.name, petStageName(), petGrowthPercent());
  textFit(b, 210, FONT_KO, fit, sizeof(fit));
  textDraw(10, INFO_Y + 17, fit, C_TEXT, FONT_KO);
  // candy count
  char n[8];
  snprintf(n, sizeof(n), "x%u", p.candy);
  const int rx = SCREEN_W - 12;
  const int wN = textWidth(n, FONT_KO);
  textRight(rx, INFO_Y + 17, n, C_TEXT, FONT_KO);
  const int cx = rx - wN - 18, cy = INFO_Y + 11;
  tft.fillCircle(cx, cy, 5, C_PINK);
  tft.fillTriangle(cx - 5, cy, cx - 11, cy - 4, cx - 11, cy + 4, C_PINK);
  tft.fillTriangle(cx + 5, cy, cx + 11, cy - 4, cx + 11, cy + 4, C_PINK);
  shownKey = infoKey();
}

static const char* const ACT_LABEL[] = {"밥 주기", "간식 주기", "놀아주기", "청소하기", "재우기", "약 먹이기"};

static void drawTileIcon(int i, int cx, int cy, uint16_t bg) {
  switch (i) {
    case 0:   // meal: rice bowl
      tft.fillCircle(cx, cy - 4, 7, 0xFFFF);
      tft.fillRoundRect(cx - 11, cy - 3, 22, 12, 5, C_ORANGE);
      tft.fillRect(cx - 12, cy - 4, 24, 3, C_ORANGE);
      tft.drawFastHLine(cx - 4, cy - 11, 2, C_SUBTEXT); tft.drawFastHLine(cx + 3, cy - 12, 2, C_SUBTEXT);
      break;
    case 1:   // snack: wrapped candy
      tft.fillCircle(cx, cy, 7, C_PINK);
      tft.fillTriangle(cx - 6, cy, cx - 14, cy - 6, cx - 14, cy + 6, C_PINK);
      tft.fillTriangle(cx + 6, cy, cx + 14, cy - 6, cx + 14, cy + 6, C_PINK);
      tft.fillCircle(cx - 2, cy - 3, 2, 0xFFFF);
      break;
    case 2:   // play: ball
      tft.fillCircle(cx, cy, 11, C_RED);
      tft.fillRect(cx - 10, cy - 1, 21, 3, 0xFFFF);
      tft.fillCircle(cx, cy, 4, 0xFFFF); tft.drawCircle(cx, cy, 4, bg);
      break;
    case 3:   // clean: bubbles
      tft.drawCircle(cx - 4, cy + 3, 8, C_TEAL); tft.drawCircle(cx + 7, cy - 6, 5, C_TEAL); tft.drawCircle(cx + 9, cy + 7, 3, C_TEAL);
      tft.drawPixel(cx - 7, cy, 0xFFFF); tft.drawPixel(cx - 6, cy - 1, 0xFFFF);
      break;
    case 4:   // sleep: moon / wake: sun
      if (petGet().sleeping) {
        tft.fillCircle(cx, cy, 6, C_YELLOW);
        for (int a = 0; a < 8; a++) { const float r = a * 0.7854f; tft.drawLine(cx + (int)(cosf(r) * 9), cy + (int)(sinf(r) * 9), cx + (int)(cosf(r) * 12), cy + (int)(sinf(r) * 12), C_YELLOW); }
      } else {
        tft.fillCircle(cx - 2, cy, 10, C_YELLOW);
        tft.fillCircle(cx + 4, cy - 4, 9, bg);
      }
      break;
    case 5:   // medicine: red cross on white
      tft.fillRoundRect(cx - 11, cy - 11, 22, 22, 5, 0xFFFF);
      tft.fillRect(cx - 2, cy - 7, 5, 15, C_RED); tft.fillRect(cx - 7, cy - 2, 15, 5, C_RED);
      break;
  }
}

static void drawTile(int i) {
  const int x = 8 + i * (TILE_W + 6);
  bgFill(x - 3, TILE_Y - 3, TILE_W + 6, TILE_H + 6);
  const bool s = (i == sel);
  const uint16_t bg = s ? C_SEL : RGB565(36, 36, 44);
  tft.fillRoundRect(x, TILE_Y, TILE_W, TILE_H, 9, bg);
  if (s) tft.drawRoundRect(x - 2, TILE_Y - 2, TILE_W + 4, TILE_H + 4, 11, C_YELLOW);
  drawTileIcon(i, x + TILE_W / 2, TILE_Y + TILE_H / 2, bg);
}

static void drawLabel() {
  bgFill(0, 224, SCREEN_W, 16);
  const PetData& p = petGet();
  char b[56];
  if (msgUntil && (int32_t)(millis() - msgUntil) < 0) { textCenter(SCREEN_W / 2, LABEL_BASE, msg, C_YELLOW, FONT_KO); return; }
  msgUntil = 0;
  if (mode == PM_GAME) { textCenter(SCREEN_W / 2, LABEL_BASE, gReveal ? (gGuess == gTarget ? "맞았어요!" : "아쉬워요!") : "어느 쪽을 볼까요?", C_TEXT, FONT_KO); return; }
  if (p.stage == PET_EGG) snprintf(b, sizeof(b), "OK 알을 따뜻하게 안아 주기");
  else if (p.stage == PET_GONE) snprintf(b, sizeof(b), "OK 새 알 받기");
  else if (sel == 1) snprintf(b, sizeof(b), "간식 주기 (남은 간식 %u)", p.candy);
  else if (sel == 4 && p.sleeping) snprintf(b, sizeof(b), "깨우기");
  else snprintf(b, sizeof(b), "%s", ACT_LABEL[sel]);
  textCenter(SCREEN_W / 2, LABEL_BASE, b, C_TEXT, FONT_KO);
}

static void setMsg(const char* s, uint32_t ms = 2600) {
  strncpy(msg, s, sizeof(msg) - 1);
  msg[sizeof(msg) - 1] = 0;
  msgUntil = millis() + ms;
  drawLabel();
}

static void drawActionArea() {
  const PetData& p = petGet();
  bgFill(0, TILE_Y - 4, SCREEN_W, 44);
  if (mode == PM_GAME || mode == PM_GAME_END) return;
  if (p.stage == PET_EGG || p.stage == PET_GONE) return;
  for (int i = 0; i < 6; i++) drawTile(i);
}

// ------------------------------------------------------------ game screen
static void drawGameArea() {
  bgFill(0, TILE_Y - 4, SCREEN_W, 44);
  const int y = TILE_Y + 4;
  // arrows
  tft.fillTriangle(44, y + 16, 74, y, 74, y + 32, C_BLUE);
  tft.fillTriangle(SCREEN_W - 44, y + 16, SCREEN_W - 74, y, SCREEN_W - 74, y + 32, C_BLUE);
  // round dots
  for (int i = 0; i < G_ROUNDS; i++) {
    const int x = SCREEN_W / 2 - (G_ROUNDS - 1) * 12 + i * 24;
    uint16_t c = C_TRACK;
    if (i < gRound || (i == gRound && gReveal)) c = gResult[i] ? C_GREEN : C_RED;
    tft.fillCircle(x, y + 16, 8, c);
    if (i == gRound && !gReveal) tft.drawCircle(x, y + 16, 10, C_YELLOW);
  }
}

static void startGame() {
  mode = PM_GAME;
  gRound = 0; gWins = 0; gReveal = false;
  memset(gResult, 0, sizeof(gResult));
  gTarget = random(2) ? 1 : -1;
  drawGameArea();
  drawLabel();
}

static void endGame() {
  petPlayResult(gWins, G_ROUNDS);
  mode = PM_GAME_END;
  bgFill(0, TILE_Y - 4, SCREEN_W, 60);
  char b[48];
  snprintf(b, sizeof(b), "%d / %d 맞혔어요!", gWins, G_ROUNDS);
  textCenter(SCREEN_W / 2, TILE_Y + 16, b, C_YELLOW, FONT_KO);
  textCenter(SCREEN_W / 2, TILE_Y + 38, gWins >= G_ROUNDS ? "대단해요! 간식 2개" : (gWins >= 3 ? "잘했어요! 간식 1개" : "다음엔 더 잘할 수 있어요"), C_TEXT, FONT_KO);
  textCenter(SCREEN_W / 2, LABEL_BASE, "OK 돌아가기", C_SUBTEXT, FONT_KO);
  eff = gWins >= 3 ? EF_LOVE : EF_NONE; effLeft = 14;
}

static void guess(int dir) {
  if (gReveal) return;
  gGuess = dir;
  gReveal = true;
  const bool ok = (gGuess == gTarget);
  gResult[gRound] = ok;
  if (ok) gWins++;
  gRevealUntil = millis() + 1300;
  eff = ok ? EF_LOVE : EF_NONE; effLeft = 14;
  drawGameArea();
  drawLabel();
}

// ------------------------------------------------------------ full redraw / lifecycle
static void drawAll() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  renderScene();
  drawGauges(true);
  drawInfo();
  if (mode == PM_GAME) drawGameArea(); else if (mode == PM_MAIN) drawActionArea();
  if (mode != PM_GAME_END) drawLabel();
  else { textCenter(SCREEN_W / 2, LABEL_BASE, "OK 돌아가기", C_SUBTEXT, FONT_KO); }
}

void petUiEnter() {
  if (!cv) cv = new GFXcanvas16(SC_W, SC_H);
  mode = PM_MAIN;
  eff = EF_NONE; effLeft = 0;
  msgUntil = 0;
  shownStage = petGet().stage; shownSleep = petGet().sleeping;
  if (sel < 0 || sel > 5) sel = 0;
  frame = 0;
  nextFrameMs = millis();
  drawAll();
}

void petUiRedraw() { if (cv) drawAll(); }

void petUiLeave() {
  petSave();
  delete cv;
  cv = nullptr;
}

static void moveSel(int dir) {
  const PetData& p = petGet();
  if (mode != PM_MAIN || p.stage == PET_EGG || p.stage == PET_GONE) return;
  const int old = sel;
  sel = (sel + dir + 6) % 6;
  drawTile(old);
  drawTile(sel);
  msgUntil = 0;
  drawLabel();
}

void petUiEncoder(int delta) { moveSel(delta > 0 ? +1 : -1); }

static void doAction() {
  const PetData& p = petGet();
  if (p.stage == PET_EGG) { petWarmEgg(); eff = EF_LOVE; effLeft = 10; return; }
  if (p.stage == PET_GONE) { petNewEgg(); drawAll(); return; }
  bool ok = false;
  switch (sel) {
    case 0: ok = petAct(PA_MEAL);  if (ok) { eff = EF_EAT; effLeft = 14; } break;
    case 1: ok = petAct(PA_SNACK); if (ok) { eff = EF_SNACK; effLeft = 14; } break;
    case 2: if (petCanPlay()) startGame(); return;
    case 3: ok = petAct(PA_CLEAN); if (ok) { eff = EF_CLEAN; effLeft = 14; } break;
    case 4: ok = petAct(PA_SLEEP); if (ok) { drawTile(4); } break;
    case 5: ok = petAct(PA_MEDICINE); if (ok) { eff = EF_HEAL; effLeft = 14; } break;
  }
  if (!ok) { if (eff == EF_NONE && p.stage != PET_EGG) { eff = EF_NO; effLeft = 5; } }
}

bool petUiEvent(InputEvent e) {
  if (mode == PM_GAME) {
    if (e == EV_LEFT) guess(-1);
    else if (e == EV_RIGHT) guess(+1);
    else if (e == EV_UP) { mode = PM_MAIN; drawAll(); }
    return false;
  }
  if (mode == PM_GAME_END) {
    if (e == EV_OK || e == EV_LEFT || e == EV_RIGHT || e == EV_UP) { mode = PM_MAIN; eff = EF_NONE; drawAll(); }
    return false;
  }
  if (e == EV_UP) return true;
  if (e == EV_LEFT) moveSel(-1);
  else if (e == EV_RIGHT) moveSel(+1);
  else if (e == EV_OK) doAction();
  return false;
}

void petUiUpdate() {
  if (!cv) return;
  const uint32_t now = millis();

  char t[48];
  if (petTakeToast(t, sizeof(t))) { setMsg(t); }
  if (msgUntil && (int32_t)(now - msgUntil) >= 0) { msgUntil = 0; drawLabel(); }

  if (mode == PM_GAME && gReveal && (int32_t)(now - gRevealUntil) >= 0) {
    gReveal = false;
    gRound++;
    eff = EF_NONE;
    if (gRound >= G_ROUNDS) { endGame(); }
    else { gTarget = random(2) ? 1 : -1; drawGameArea(); drawLabel(); }
  }

  if ((int32_t)(now - nextFrameMs) >= 0) {
    nextFrameMs = now + 250;
    frame++;
    if (effLeft > 0 && --effLeft == 0) eff = EF_NONE;
    renderScene();
    if (mode == PM_MAIN) {
      drawGauges(false);
      if (infoKey() != shownKey) drawInfo();
      if (petGet().stage != shownStage || petGet().sleeping != shownSleep) {     // hatched, fell asleep, woke up ...
        shownStage = petGet().stage; shownSleep = petGet().sleeping;
        drawActionArea();
        drawLabel();
      }
    }
  }
}
