#include "VocabUi.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include "Vocab.h"
#include "Link.h"
#include <Adafruit_GFX.h>
#include <math.h>
#include <stdlib.h>

// Study screens, modelled on Anki / Quizlet / Drops.
// Every screen only repaints what changed (no full-screen wipe on each key press) to avoid flicker.

enum VState : uint8_t {
  S_HOME, S_FRONT, S_BACK, S_QUIZ, S_QUIZ_RES, S_OX, S_OX_RES, S_MATCH, S_SUMMARY,
  S_LIST, S_DETAIL, S_STATS, S_SETTINGS, S_SCOPE, S_NOTE, S_NOTE_DETAIL, S_HELP
};
enum VMode : uint8_t { M_SRS, M_WRONG, M_STAR, M_QUIZ, M_OX, M_MATCH };

static VState st = S_HOME;
static VMode  mode = M_SRS;
static bool   extraRound = false;          // "더 학습하기": beyond the daily goal
static bool   sessHdr = false;             // status bar of a study session already painted

// ------------------------------------------------------------ session state
#define QMAX 48
static int16_t queue[QMAX];
static uint8_t qStep[QMAX], qRev[QMAX];
static int     qLen = 0, qPos = 0;
static int     tally[4];
static int     answers = 0, rightAnswers = 0;
static bool    sessionDirty = false;
static VocCounts cnt;
static uint32_t msgUntil = 0;

static inline int SC() { return vocabScope(); }

static const uint16_t STATE_COLOR[] = {C_BLUE, C_ORANGE, C_TEAL};
static const uint16_t GRADE_COLOR[] = {C_RED, C_ORANGE, C_GREEN, C_BLUE};
static const char* const LANG_FULL[] = {"영어", "일본어", "중국어", "스페인어", "프랑스어", "독일어", "한국어", "기타"};

static const uint8_t* fontFor(uint8_t lang) {
  switch (lang) {
    case VL_JA: return FONT_JA;
    case VL_ZH: return FONT_ZH;
    case VL_ES: case VL_FR: case VL_DE: return FONT_EXT;
    default:    return FONT_KO;
  }
}

static void fullBg() {                     // a screen that is not a study session
  sessHdr = false;
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
}

static void scopeLabel(int sc, char* out, size_t n) {
  if (sc < 0) snprintf(out, n, "전체 (섞어서)");
  else if (scopeIsLang(sc)) snprintf(out, n, "%s만", LANG_FULL[(sc & 0xFF) < 8 ? (sc & 0xFF) : 7]);
  else {
    int bits = 0, first = 0;
    for (int d = VOC_DECKS - 1; d >= 0; d--) if ((sc >> d) & 1) { bits++; first = d; }
    if (bits == 1) snprintf(out, n, "%s", vocabDeckName(first));
    else snprintf(out, n, "단어장 %d개 함께", bits);
  }
}

// ------------------------------------------------------------ drawing helpers
static GFXcanvas1* cv = nullptr;

static void drawBigWord(int cx, int y, const VocView& v) {
  if (vocabIsLatin(v.lang)) {
    if (textWidth(v.word, FONT_BOLD_BIG) <= SCREEN_W - 20) { textCenter(cx, y, v.word, C_TEXT, FONT_BOLD_BIG); return; }
  } else {
    const uint8_t* f = fontFor(v.lang);
    const int tw = textWidth(v.word, f);
    if (tw > 0 && tw <= 150) {
      if (!cv) cv = new GFXcanvas1(152, 22);
      cv->fillScreen(0);
      u8g2.begin(*cv);
      u8g2.setFont(f);
      u8g2.setFontMode(1);
      u8g2.setForegroundColor(1);
      u8g2.setBackgroundColor(0);
      u8g2.drawUTF8(0, 17, v.word);
      gfxBindTft();
      const int x0 = cx - tw, y0 = y - 34;
      for (int py = 0; py < 22; py++) {
        int run = -1;
        for (int px = 0; px <= tw + 1; px++) {
          const bool on = px <= tw && cv->getPixel(px, py);
          if (on && run < 0) run = px;
          if (!on && run >= 0) {
            tft.fillRect(x0 + run * 2, y0 + py * 2, (px - run) * 2, 2, C_TEXT);
            run = -1;
          }
        }
      }
      return;
    }
  }
  char fit[64];
  textFit(v.word, SCREEN_W - 20, fontFor(v.lang), fit, sizeof(fit));
  textCenter(cx, y, fit, C_TEXT, fontFor(v.lang));
}

static void drawStar(int cx, int cy, int r, uint16_t c) {
  int px[10], py[10];
  for (int i = 0; i < 10; i++) {
    const float a = -1.5708f + i * 0.62832f;
    const float rr = (i % 2 == 0) ? r : r * 0.45f;
    px[i] = cx + (int)(cosf(a) * rr);
    py[i] = cy + (int)(sinf(a) * rr);
  }
  for (int i = 0; i < 10; i++) tft.fillTriangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], c);
}

// A cute flame (drawn from shapes, the fonts have no emoji): orange outside, yellow core. Grey while the streak is 0.
static void drawFlame(int x, int y, int sz, bool on) {
  const uint16_t outer = on ? C_ORANGE : C_FAINT;
  const uint16_t inner = on ? C_YELLOW : C_SUBTEXT;
  const int r = sz * 38 / 100;
  const int cx = x + sz / 2, cy = y + sz - r - 1;
  tft.fillCircle(cx, cy, r, outer);
  tft.fillTriangle(cx - r + 1, cy - 1, cx + r - 1, cy - 1, cx + 1, y, outer);        // tip
  tft.fillTriangle(cx - r + 1, cy - 2, cx - 1, cy - r - 1, cx + 1, cy - 2, outer);   // small side lick
  const int ri = r * 55 / 100;
  tft.fillCircle(cx, cy + r / 4, ri, inner);
  tft.fillTriangle(cx - ri + 1, cy + r / 4 - 1, cx + ri - 1, cy + r / 4 - 1, cx, cy - r / 2, inner);
}

// flame + number, right edge at rx, text baseline at base
static int drawStreak(int rx, int base, int n) {
  char b[8];
  snprintf(b, sizeof(b), "%d", n);
  const int tw = textWidth(b, FONT_KO);
  textRight(rx, base, b, n > 0 ? C_YELLOW : C_FAINT, FONT_KO);
  drawFlame(rx - tw - 22, base - 17, 19, n > 0);
  return tw + 26;
}

static void drawStreakCenter(int cx, int base, int n) {
  char b[8];
  snprintf(b, sizeof(b), "%d", n);
  const int total = textWidth(b, FONT_KO) + 26;
  drawStreak(cx + total / 2, base, n);
}

static int langChip(uint8_t lang) {
  const char* n = vocabLangName(lang);
  const int w = textWidth(n, FONT_KO) + 14;
  const int x = SCREEN_W - 10 - w;
  tft.fillRoundRect(x, 34, w, 20, 10, C_SEL);
  textDraw(x + 7, 50, n, C_TEXT, FONT_KO);
  return x;
}

static void msg(const char* s) {
  const int w = textWidth(s, FONT_KO) + 28;
  tft.fillRoundRect((SCREEN_W - w) / 2, 84, w, 30, 15, C_SEL);
  textCenter(SCREEN_W / 2, 105, s, C_TEXT, FONT_KO);
  msgUntil = millis() + 1600;
}

static void saveNow() {
  vocabSaveProgress();
  if (sessionDirty && linkReady()) vocabReportToPhone();
  sessionDirty = false;
}

static void wrapCenter(const char* s, int y, int lineH, int maxLines, uint16_t color, const uint8_t* font) {
  char lines[4][96];
  const int n = textWrap(s, SCREEN_W - 28, font, &lines[0][0], sizeof(lines[0]), maxLines);
  for (int i = 0; i < n; i++) textCenter(SCREEN_W / 2, y + i * lineH, lines[i], color, font);
}

static void arrowGlyph(int x, int cy, int dir, uint16_t c) {       // 7 px wide triangle
  if (dir < 0) tft.fillTriangle(x + 6, cy - 5, x + 6, cy + 5, x, cy, c);
  else tft.fillTriangle(x, cy - 5, x, cy + 5, x + 6, cy, c);
}

// A row of equal buttons at the bottom: label with a key glyph (<, OK, >) and a second line.
static void keyButton(int slot, int slots, uint16_t fill, int key, const char* label, const char* sub) {
  const int gap = 6, x0 = 8, y0 = 198, h = 40;
  const int bw = (SCREEN_W - 2 * x0 - gap * (slots - 1)) / slots;
  const int x = x0 + slot * (bw + gap);
  tft.fillRoundRect(x, y0, bw, h, 9, fill);
  const int tw = textWidth(label, FONT_KO);
  const int cx = x + bw / 2;
  if (key == 0) {                                   // left arrow
    const int sx = cx - (tw + 13) / 2;
    arrowGlyph(sx, y0 + 12, -1, C_BLACK);
    textDraw(sx + 13, y0 + 17, label, C_BLACK, FONT_KO);
  } else if (key == 2) {                            // right arrow
    const int sx = cx - (tw + 13) / 2;
    textDraw(sx, y0 + 17, label, C_BLACK, FONT_KO);
    arrowGlyph(sx + tw + 6, y0 + 12, +1, C_BLACK);
  } else if (key == 1) {                            // OK
    const int sx = cx - (tw + 20) / 2;
    textDraw(sx, y0 + 16, "OK", C_BLACK, FONT_KO_SMALL);
    textDraw(sx + 20, y0 + 17, label, C_BLACK, FONT_KO);
  } else {                                          // up arrow
    const int sx = cx - (tw + 14) / 2;
    tft.fillTriangle(sx + 5, y0 + 6, sx, y0 + 15, sx + 10, y0 + 15, C_BLACK);
    textDraw(sx + 14, y0 + 17, label, C_BLACK, FONT_KO);
  }
  if (sub && sub[0]) textCenter(cx, y0 + 35, sub, C_BLACK, FONT_KO);
}

// ============================================================ HOME
#define HOME_N 11
#define HOME_Y 130
#define HOME_ROW 26
#define HOME_VIS 4
static int homeSel = 0, homeTop = 0;
// 0 start, 1 scope, 2 notebook, 3 favourites, 4 quiz, 5 O/X, 6 match, 7 list, 8 stats, 9 settings, 10 help
static const char* const HOME_LABEL[HOME_N] = {"학습 시작", "공부 범위", "오답노트", "즐겨찾기", "객관식 퀴즈", "O/X 퀴즈",
                                               "짝 맞추기", "단어 목록", "통계", "설정", "사용법"};

static int remaining() { return cnt.revAvail + cnt.learn + cnt.newAvail; }

static void drawHomeRow(int slot) {
  const int i = homeTop + slot;
  const int y = HOME_Y + slot * HOME_ROW;
  bgFill(6, y, SCREEN_W - 14, HOME_ROW);
  if (i >= HOME_N) return;
  const bool sel = (i == homeSel);
  if (sel) tft.fillRoundRect(8, y + 1, SCREEN_W - 18, HOME_ROW - 2, 8, i == 0 ? C_BLUE : C_SEL);
  const char* label = HOME_LABEL[i];
  if (i == 0 && remaining() == 0) label = "더 학습하기";
  textDraw(20, y + 19, label, (i == 0 && !sel) ? C_GREEN : C_TEXT, FONT_KO);
  char b[48] = "";
  switch (i) {
    case 0: if (remaining() > 0) snprintf(b, sizeof(b), "%d", remaining()); else snprintf(b, sizeof(b), "오늘 목표 완료"); break;
    case 1: { char t[40]; scopeLabel(SC(), t, sizeof(t)); textFit(t, 150, FONT_KO, b, sizeof(b)); break; }
    case 2: snprintf(b, sizeof(b), "%d", cnt.wrong); break;
    case 3: snprintf(b, sizeof(b), "%d", cnt.star); break;
    case 7: snprintf(b, sizeof(b), "%d", cnt.total); break;
  }
  if (b[0]) textRight(SCREEN_W - 22, y + 19, b, sel ? C_TEXT : C_SUBTEXT, FONT_KO);
}

static void drawHomeScroll() {
  bgFill(SCREEN_W - 7, HOME_Y, 7, HOME_VIS * HOME_ROW);
  const int th = HOME_VIS * HOME_ROW - 8;
  const int kh = max(8, th * HOME_VIS / HOME_N);
  const int ky = HOME_Y + 4 + (th - kh) * homeTop / (HOME_N - HOME_VIS);
  tft.fillRoundRect(SCREEN_W - 5, ky, 3, kh, 1, C_FAINT);
}

static void drawTile(int x, int w, int value, const char* label, uint16_t color) {
  fillRoundRectBlend(x, 80, w, 34, 10, C_BLACK, 110);
  char b[12];
  if (value > 99) snprintf(b, sizeof(b), "99+"); else snprintf(b, sizeof(b), "%d", value);
  textDraw(x + 9, 106, b, color, FONT_BOLD_BIG);
  textRight(x + w - 7, 104, label, C_SUBTEXT, FONT_KO);
}

static void drawHome() {
  st = S_HOME;
  cnt = vocabCounts(SC());
  fullBg();
  if (vocabCount() == 0) {
    textCenter(SCREEN_W / 2, 100, "단어가 없어요", C_TEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 130, "iPhone 앱 > 단어장에서", C_SUBTEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 152, "단어를 추가하면", C_SUBTEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 174, "자동으로 기기에 들어와요", C_SUBTEXT, FONT_KO);
    return;
  }
  textDraw(14, 52, "단어장", C_TEXT, FONT_KO);
  const VocabStats& s = vocabStats();
  char b[48];
  drawStreak(SCREEN_W - 14, 52, s.streak);
  char lab[40], fit[40];
  scopeLabel(SC(), lab, sizeof(lab));
  textFit(lab, 170, FONT_KO, fit, sizeof(fit));
  const int dw = textDraw(14, 72, fit, C_SUBTEXT, FONT_KO);
  textDraw(14 + dw + 6, 72, ">", C_SUBTEXT, FONT_KO);
  const int done = s.newToday + s.revToday;
  const int goal = done + remaining();
  snprintf(b, sizeof(b), "오늘 %d/%d", done, goal);
  textRight(SCREEN_W - 14, 72, b, C_SUBTEXT, FONT_KO);
  drawTile(8, 98, cnt.revAvail, "복습", C_ORANGE);
  drawTile(111, 98, cnt.newAvail, "신규", C_BLUE);
  drawTile(214, 98, cnt.learn, "학습중", C_YELLOW);
  const int bw = SCREEN_W - 28;
  tft.fillRoundRect(14, 120, bw, 5, 2, C_FAINT);
  if (goal == 0 || remaining() == 0) tft.fillRoundRect(14, 120, bw, 5, 2, C_GREEN);
  else if (done > 0) tft.fillRoundRect(14, 120, max(5, bw * done / goal), 5, 2, C_GREEN);
  for (int r = 0; r < HOME_VIS; r++) drawHomeRow(r);
  drawHomeScroll();
}

static void moveHome(int dir) {
  const int old = homeSel, oldTop = homeTop;
  homeSel = (homeSel + dir + HOME_N) % HOME_N;
  if (homeSel < homeTop) homeTop = homeSel;
  if (homeSel >= homeTop + HOME_VIS) homeTop = homeSel - HOME_VIS + 1;
  if (homeTop != oldTop) { for (int r = 0; r < HOME_VIS; r++) drawHomeRow(r); drawHomeScroll(); }
  else { drawHomeRow(old - homeTop); drawHomeRow(homeSel - homeTop); }
}

// ============================================================ session frame
static void drawBand(int idx, bool full) {                          // progress, state, language, star
  bgFill(0, 32, SCREEN_W, 28);
  char b[16];
  snprintf(b, sizeof(b), "%d/%d", qPos + 1, qLen);
  textDraw(12, 50, b, C_SUBTEXT, FONT_KO);
  tft.fillRect(12, 57, 150, 3, C_FAINT);
  if (qLen) tft.fillRect(12, 57, 150 * qPos / qLen, 3, C_GREEN);
  if (idx < 0) return;
  const VocView v = vocabView(idx);
  const VocProg& p = vocabProg(idx);
  if (full) {
    static const char* const T[] = {"NEW", "LEARN", "REVIEW"};
    const int s = p.state > 2 ? 2 : p.state;
    textDraw(70, 49, T[s], STATE_COLOR[s], FONT_KO_SMALL);
  }
  const int x = langChip(v.lang);
  if (p.flags & VF_STAR) drawStar(x - 14, 44, 8, C_YELLOW);
}

static void sessionFrame(bool keepBand) {
  if (!sessHdr) { bgFill(0, 0, SCREEN_W, SCREEN_H); statusBarDraw(LEFT_CLOCK); sessHdr = true; }
  else if (keepBand) bgFill(0, 62, SCREEN_W, SCREEN_H - 62);
  else bgFill(0, 32, SCREEN_W, SCREEN_H - 32);
}

static void hintLine(const char* s) { textCenter(SCREEN_W / 2, 236, s, C_FAINT, FONT_KO); }

// ============================================================ card study
static void insertQueue(int16_t idx, uint8_t step, uint8_t rev, int after) {
  if (qLen >= QMAX) return;
  int pos = min(qPos + after, qLen);
  for (int i = qLen; i > pos; i--) { queue[i] = queue[i - 1]; qStep[i] = qStep[i - 1]; qRev[i] = qRev[i - 1]; }
  queue[pos] = idx; qStep[pos] = step; qRev[pos] = rev;
  qLen++;
}

static void drawFront() {
  st = S_FRONT;
  const int idx = queue[qPos];
  const VocView v = vocabView(idx);
  sessionFrame(false);
  drawBand(idx, true);
  if (!qRev[qPos]) {
    drawBigWord(SCREEN_W / 2, 126, v);
    if (v.reading[0]) textCenter(SCREEN_W / 2, 160, v.reading, C_SUBTEXT, fontFor(v.lang));
  } else {
    wrapCenter(v.meaning, 112, 26, 3, C_TEXT, FONT_KO);
  }
  hintLine("OK 뒤집기      위 ★ 즐겨찾기      왼쪽 그만");
}

static void drawBack() {
  st = S_BACK;
  const int idx = queue[qPos];
  const VocView v = vocabView(idx);
  sessionFrame(true);
  if (!qRev[qPos]) {
    char fit[64];
    textFit(v.word, SCREEN_W - 28, fontFor(v.lang), fit, sizeof(fit));
    textCenter(SCREEN_W / 2, 84, fit, C_SUBTEXT, fontFor(v.lang));
    if (v.reading[0]) textCenter(SCREEN_W / 2, 104, v.reading, C_SUBTEXT, fontFor(v.lang));
    tft.drawFastHLine(40, v.reading[0] ? 112 : 94, SCREEN_W - 80, C_FAINT);
    wrapCenter(v.meaning, v.reading[0] ? 134 : 124, 22, 2, C_TEXT, FONT_KO);
    if (v.example[0]) wrapCenter(v.example, 174, 18, 1, C_SUBTEXT, fontFor(v.lang));
  } else {
    drawBigWord(SCREEN_W / 2, 108, v);
    if (v.reading[0]) textCenter(SCREEN_W / 2, 136, v.reading, C_SUBTEXT, fontFor(v.lang));
    if (v.example[0]) wrapCenter(v.example, 166, 18, 1, C_SUBTEXT, fontFor(v.lang));
  }
  if (answers < 3) textCenter(SCREEN_W / 2, 191, "얼마나 알았는지 눌러 주세요", C_FAINT, FONT_KO);
  char iv[12];
  vocabPreview(idx, G_AGAIN, qStep[qPos], iv, sizeof(iv));
  keyButton(0, 3, C_RED, 0, "몰라요", iv);
  vocabPreview(idx, G_GOOD, qStep[qPos], iv, sizeof(iv));
  keyButton(1, 3, C_GREEN, 1, "알아요", iv);
  vocabPreview(idx, G_EASY, qStep[qPos], iv, sizeof(iv));
  keyButton(2, 3, C_BLUE, 2, "쉬워요", iv);
}

static void drawSummary();
static void showCurrent();

static void nextQuestion() {
  qPos++;
  if (qPos >= qLen) drawSummary(); else showCurrent();
}

static void gradeCard(int grade) {
  const int idx = queue[qPos];
  uint8_t step = qStep[qPos];
  const uint8_t rev = qRev[qPos];
  const bool again = vocabGrade(idx, grade, &step);
  sessionDirty = true;
  tally[grade]++;
  answers++;
  if (grade >= G_GOOD) rightAnswers++;
  if (again) insertQueue(idx, step, rev, grade == G_AGAIN ? 3 : 6);
  nextQuestion();
}

// ============================================================ quiz (multiple choice)
static int choice[4], choiceN = 0, choiceSel = 0, correctChoice = 0;
static int pickTmp[4];

static void pickChoices(int correctIdx, bool rev) {
  const VocView c0 = vocabView(correctIdx);
  const char* ctext = rev ? c0.word : c0.meaning;
  int n = 0;
  for (int tries = 0; tries < 160 && n < 3; tries++) {
    const int j = random(vocabCount());
    if (j == correctIdx) continue;
    if (!vocabInScope(j, SC()) && tries < 100) continue;
    const VocView jv = vocabView(j);
    const char* jt = rev ? jv.word : jv.meaning;
    if (strcmp(jt, ctext) == 0) continue;
    bool dup = false;
    for (int k = 0; k < n; k++) {
      const VocView kv = vocabView(pickTmp[k]);
      if (strcmp(rev ? kv.word : kv.meaning, jt) == 0) dup = true;
    }
    if (dup) continue;
    pickTmp[n++] = j;
  }
  choiceN = 0;
  choice[choiceN++] = correctIdx;
  for (int k = 0; k < n; k++) choice[choiceN++] = pickTmp[k];
  for (int i = choiceN - 1; i > 0; i--) { int j = random(i + 1); int t = choice[i]; choice[i] = choice[j]; choice[j] = t; }
  for (int i = 0; i < choiceN; i++) if (choice[i] == correctIdx) correctChoice = i;
  choiceSel = 0;
}

static void drawChoiceRow(int i, bool reveal) {
  const int y = 120 + i * 29;
  bgFill(6, y, SCREEN_W - 12, 27);
  bool filled = false;
  uint16_t fill = C_SEL;
  if (reveal) {
    if (i == correctChoice) { fill = C_GREEN; filled = true; }
    else if (i == choiceSel) { fill = C_RED; filled = true; }
  } else if (i == choiceSel) filled = true;
  if (filled) tft.fillRoundRect(8, y, SCREEN_W - 16, 27, 8, fill);
  const bool rev = qRev[qPos];
  const VocView v = vocabView(choice[i]);
  const uint8_t* f = rev ? fontFor(v.lang) : FONT_KO;
  char line[110], fit[110];
  snprintf(line, sizeof(line), "%d  %.90s", i + 1, rev ? v.word : v.meaning);
  textFit(line, SCREEN_W - 40, f, fit, sizeof(fit));
  textDraw(18, y + 19, fit, (reveal && filled) ? C_BLACK : C_TEXT, f);
}

static void drawQuiz() {
  st = S_QUIZ;
  const int idx = queue[qPos];
  const VocView v = vocabView(idx);
  sessionFrame(false);
  drawBand(idx, false);
  if (!qRev[qPos]) {
    drawBigWord(SCREEN_W / 2, 98, v);
    if (v.reading[0]) textCenter(SCREEN_W / 2, 114, v.reading, C_SUBTEXT, fontFor(v.lang));
  } else {
    wrapCenter(v.meaning, 92, 22, 2, C_TEXT, FONT_KO);
  }
  for (int i = 0; i < choiceN; i++) drawChoiceRow(i, false);
}

static void finishQuiz() {
  st = S_QUIZ_RES;
  const bool right = (choiceSel == correctChoice);
  vocabQuizResult(queue[qPos], right);
  sessionDirty = true;
  answers++;
  if (right) rightAnswers++;
  for (int i = 0; i < choiceN; i++) drawChoiceRow(i, true);
  bgFill(100, 100, 120, 20);
  textCenter(SCREEN_W / 2, 118, right ? "정답!" : "아쉬워요", right ? C_GREEN : C_RED, FONT_KO);
}

static void moveChoice(int dir) {
  const int old = choiceSel;
  choiceSel = (choiceSel + dir + choiceN) % choiceN;
  drawChoiceRow(old, false);
  drawChoiceRow(choiceSel, false);
}

// ============================================================ O/X
static bool oxShownIsRight = false;
static int  oxOther = 0;

static void drawOx() {
  st = S_OX;
  const int idx = queue[qPos];
  const VocView v = vocabView(idx);
  oxShownIsRight = (random(2) == 0) || vocabCount() < 2;
  oxOther = idx;
  if (!oxShownIsRight) {
    for (int t = 0; t < 30; t++) {
      const int j = random(vocabCount());
      if (j != idx && strcmp(vocabView(j).meaning, v.meaning) != 0) { oxOther = j; break; }
    }
    if (oxOther == idx) oxShownIsRight = true;
  }
  sessionFrame(false);
  drawBand(idx, false);
  drawBigWord(SCREEN_W / 2, 100, v);
  if (v.reading[0]) textCenter(SCREEN_W / 2, 118, v.reading, C_SUBTEXT, fontFor(v.lang));
  tft.drawFastHLine(30, 128, SCREEN_W - 60, C_FAINT);
  wrapCenter(vocabView(oxOther).meaning, 156, 24, 2, C_TEXT, FONT_KO);
  hintLine("맞으면 오른쪽 O          틀리면 왼쪽 X");
}

static void answerOx(bool saidTrue) {
  st = S_OX_RES;
  const bool right = (saidTrue == oxShownIsRight);
  vocabQuizResult(queue[qPos], right);
  sessionDirty = true;
  answers++;
  if (right) rightAnswers++;
  bgFill(0, 176, SCREEN_W, SCREEN_H - 176);
  tft.fillRoundRect(50, 196, SCREEN_W - 100, 34, 10, right ? C_GREEN : C_RED);
  char b[64];
  if (right) snprintf(b, sizeof(b), "정답!");
  else snprintf(b, sizeof(b), "정답은 %s", oxShownIsRight ? "O" : "X");
  textCenter(SCREEN_W / 2, 219, b, C_BLACK, FONT_KO);
  if (!right && !oxShownIsRight) {
    char fit[96];
    textFit(vocabView(queue[qPos]).meaning, SCREEN_W - 30, FONT_KO, fit, sizeof(fit));
    textCenter(SCREEN_W / 2, 190, fit, C_YELLOW, FONT_KO);
  }
}

// ============================================================ matching game
#define MP 5
static int16_t mIdx[MP];
static uint8_t mRight[MP];
static bool    mDone[MP], mTouched[MP];
static int     mN = 0, mLeft = 0, mRightSel = 0, mStage = 0, mMistakes = 0, mMatched = 0;
static uint32_t mStart = 0, mEnd = 0, mLastTick = 0;

static void drawMatchRow(int i) {
  const int y = 70 + i * 34;
  bgFill(4, y, SCREEN_W - 8, 32);
  {
    const VocView v = vocabView(mIdx[i]);
    uint16_t fill = 0; bool f = false;
    if (!mDone[i]) {
      if (mStage == 1 && i == mLeft) { fill = C_BLUE; f = true; }
      else if (mStage == 0 && i == mLeft) { fill = C_SEL; f = true; }
    }
    if (f) tft.fillRoundRect(6, y, 148, 30, 8, fill); else tft.drawRoundRect(6, y, 148, 30, 8, C_FAINT);
    char fit[48];
    textFit(v.word, 136, fontFor(v.lang), fit, sizeof(fit));
    textDraw(12, y + 21, fit, mDone[i] ? C_FAINT : C_TEXT, fontFor(v.lang));
  }
  {
    const int li = mRight[i];
    const VocView v = vocabView(mIdx[li]);
    if (!mDone[li] && mStage == 1 && i == mRightSel) tft.fillRoundRect(166, y, 148, 30, 8, C_SEL);
    else tft.drawRoundRect(166, y, 148, 30, 8, C_FAINT);
    char fit[64];
    textFit(v.meaning, 136, FONT_KO, fit, sizeof(fit));
    textDraw(172, y + 21, fit, mDone[li] ? C_FAINT : C_TEXT, FONT_KO);
  }
}

static void drawMatchTimer() {
  const uint32_t t = ((mEnd ? mEnd : millis()) - mStart) / 1000;
  char b[24];
  snprintf(b, sizeof(b), "%u:%02u", (unsigned)(t / 60), (unsigned)(t % 60));
  bgFill(12, 34, 100, 22);
  textDraw(12, 50, b, C_SUBTEXT, FONT_KO);
  snprintf(b, sizeof(b), "틀림 %d", mMistakes);
  bgFill(200, 34, 118, 22);
  textRight(SCREEN_W - 12, 50, b, mMistakes ? C_RED : C_SUBTEXT, FONT_KO);
}

static void drawMatch() {
  st = S_MATCH;
  fullBg();
  drawMatchTimer();
  for (int i = 0; i < mN; i++) drawMatchRow(i);
}

static bool startMatch() {
  int16_t pool[MP * 2];
  int n = vocabBuildPool(SC(), 0, pool, MP);
  if (n < 3) { msg("단어가 3개 이상 필요해요"); return false; }
  randomSeed(micros() ^ millis());
  mN = n;
  for (int i = 0; i < mN; i++) { mIdx[i] = pool[i]; mDone[i] = false; mTouched[i] = false; mRight[i] = i; }
  for (int i = mN - 1; i > 0; i--) { int j = random(i + 1); uint8_t t = mRight[i]; mRight[i] = mRight[j]; mRight[j] = t; }
  mLeft = 0; mRightSel = 0; mStage = 0; mMistakes = 0; mMatched = 0;
  mStart = millis(); mEnd = 0; mLastTick = 0;
  mode = M_MATCH;
  drawMatch();
  return true;
}

static int nextFree(int cur, int dir, bool leftSide) {
  for (int k = 1; k <= mN; k++) {
    const int c = (cur + dir * k + mN * 4) % mN;
    const int li = leftSide ? c : mRight[c];
    if (!mDone[li]) return c;
  }
  return cur;
}

static void matchMove(int dir) {
  if (mStage == 0) { const int o = mLeft; mLeft = nextFree(mLeft, dir, true); drawMatchRow(o); drawMatchRow(mLeft); }
  else { const int o = mRightSel; mRightSel = nextFree(mRightSel, dir, false); drawMatchRow(o); drawMatchRow(mRightSel); }
}

static void matchFinish() {
  mEnd = millis();
  rightAnswers = 0;
  for (int i = 0; i < mN; i++) { vocabQuizResult(mIdx[i], !mTouched[i]); if (!mTouched[i]) rightAnswers++; }
  sessionDirty = true;
  answers = mN;
  drawSummary();
}

static void matchSelect() {
  if (mStage == 0) {
    mStage = 1;
    mRightSel = nextFree(-1, 1, false);
    for (int i = 0; i < mN; i++) drawMatchRow(i);
    return;
  }
  const int li = mRight[mRightSel];
  if (li == mLeft) {
    mDone[li] = true;
    mMatched++;
    mStage = 0;
    if (mMatched >= mN) { matchFinish(); return; }
    mLeft = nextFree(mLeft, 1, true);
    for (int i = 0; i < mN; i++) drawMatchRow(i);
  } else {
    mMistakes++;
    mTouched[mLeft] = true;
    mTouched[li] = true;
    const int y = 70 + mRightSel * 34;
    tft.fillRoundRect(166, y, 148, 30, 8, C_RED);
    char fit[64];
    textFit(vocabView(mIdx[li]).meaning, 136, FONT_KO, fit, sizeof(fit));
    textDraw(172, y + 21, fit, C_BLACK, FONT_KO);
    delay(350);
    mStage = 0;
    for (int i = 0; i < mN; i++) drawMatchRow(i);
    drawMatchTimer();
  }
}

// ============================================================ session start / summary
static void showCurrent() {
  switch (mode) {
    case M_SRS: case M_WRONG: case M_STAR: drawFront(); break;
    case M_QUIZ: pickChoices(queue[qPos], qRev[qPos]); drawQuiz(); break;
    case M_OX:   drawOx(); break;
    default: break;
  }
}

static bool startSession(VMode m) {
  if (vocabCount() == 0) return false;
  randomSeed(micros() ^ millis());
  int16_t pool[24];
  int n = 0;
  extraRound = false;
  switch (m) {
    case M_SRS:
      n = vocabBuildSrsQueue(SC(), pool, 20);
      if (n == 0) { n = vocabBuildExtraQueue(SC(), pool, 20); extraRound = (n > 0); }     // daily goal done: keep going
      break;
    case M_WRONG: n = vocabBuildPool(SC(), 1, pool, 20); break;
    case M_STAR:  n = vocabBuildPool(SC(), 2, pool, 20); break;
    case M_QUIZ:  n = vocabBuildPool(SC(), 0, pool, 10); break;
    case M_OX:    n = vocabBuildPool(SC(), 0, pool, 12); break;
    default: break;
  }
  if (n == 0) {
    msg(m == M_SRS ? "더 공부할 단어가 없어요" : m == M_WRONG ? "오답노트가 비었어요" : m == M_STAR ? "즐겨찾기가 비었어요" : "이 범위에 단어가 없어요");
    return false;
  }
  if ((m == M_QUIZ || m == M_OX) && vocabCount() < 4) { msg("단어가 4개 이상 필요해요"); return false; }
  mode = m;
  qLen = 0;
  for (int i = 0; i < n && qLen < 24; i++) {
    queue[qLen] = pool[i];
    qStep[qLen] = 0;
    const uint8_t d = vocabCfg().dir;
    qRev[qLen] = (d == 1) ? 1 : (d == 2 ? (uint8_t)random(2) : 0);
    qLen++;
  }
  if (m == M_OX) for (int i = 0; i < qLen; i++) qRev[i] = 0;
  qPos = 0;
  memset(tally, 0, sizeof(tally));
  answers = rightAnswers = 0;
  sessHdr = false;
  showCurrent();
  return true;
}

static void drawSummary() {
  st = S_SUMMARY;
  saveNow();
  cnt = vocabCounts(SC());
  fullBg();
  char b[64];
  const bool srs = (mode == M_SRS || mode == M_WRONG || mode == M_STAR);
  const int pct = answers ? rightAnswers * 100 / answers : 0;
  textCenter(SCREEN_W / 2, 66, pct >= 80 ? "잘했어요!" : "수고했어요!", C_TEXT, FONT_KO);
  if (mode == M_MATCH) {
    const uint32_t t = (mEnd - mStart) / 1000;
    snprintf(b, sizeof(b), "%u:%02u", (unsigned)(t / 60), (unsigned)(t % 60));
    textCenter(SCREEN_W / 2, 118, b, C_TEXT, FONT_BOLD_BIG);
    snprintf(b, sizeof(b), "틀린 횟수 %d  ·  한번에 맞힌 단어 %d/%d", mMistakes, rightAnswers, answers);
    textCenter(SCREEN_W / 2, 148, b, C_SUBTEXT, FONT_KO);
  } else if (srs) {
    snprintf(b, sizeof(b), "%d장 학습", answers);
    textCenter(SCREEN_W / 2, 112, b, C_TEXT, FONT_BOLD_BIG);
    static const char* const L[3] = {"몰라요", "알아요", "쉬워요"};
    static const int G[3] = {G_AGAIN, G_GOOD, G_EASY};
    for (int k = 0; k < 3; k++) {
      const int x = 20 + k * 98;
      tft.fillRoundRect(x, 126, 92, 40, 8, C_SEL);
      snprintf(b, sizeof(b), "%d", tally[G[k]] + (G[k] == G_GOOD ? tally[G_HARD] : 0));
      textCenter(x + 46, 146, b, GRADE_COLOR[G[k]], FONT_KO);
      textCenter(x + 46, 162, L[k], C_SUBTEXT, FONT_KO);
    }
  } else {
    snprintf(b, sizeof(b), "%d / %d", rightAnswers, answers);
    textCenter(SCREEN_W / 2, 118, b, C_TEXT, FONT_BOLD_BIG);
    snprintf(b, sizeof(b), "정답률 %d%%", pct);
    textCenter(SCREEN_W / 2, 148, b, pct >= 80 ? C_GREEN : C_SUBTEXT, FONT_KO);
  }
  const VocabStats& s = vocabStats();
  const bool goalDone = (mode == M_SRS && remaining() == 0);
  if (mode == M_SRS) {
    if (!goalDone) snprintf(b, sizeof(b), "오늘 남은 학습 %d개", remaining());
    else snprintf(b, sizeof(b), "오늘 목표 완료!");
  } else {
    b[0] = '\0';
  }
  if (b[0]) textCenter(SCREEN_W / 2, 190, b, goalDone ? C_GREEN : C_SUBTEXT, FONT_KO);
  drawStreakCenter(SCREEN_W / 2, 216, s.streak);
  if (mode == M_SRS) textCenter(SCREEN_W / 2, 236, goalDone ? "OK 더 학습하기          왼쪽 메뉴" : "OK 계속          왼쪽 메뉴", C_FAINT, FONT_KO);
  else textCenter(SCREEN_W / 2, 236, (mode == M_MATCH || mode == M_QUIZ || mode == M_OX) ? "OK 한 번 더          왼쪽 메뉴" : "OK 메뉴", C_FAINT, FONT_KO);
}

// ============================================================ generic list rows
#define LIST_ROWS 7
#define LIST_Y 32
#define VLIST_H 28

static void rowBase(int y, bool sel) {
  bgFill(6, y, SCREEN_W - 12, VLIST_H - 1);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, VLIST_H - 2, 8, C_SEL);
}

static uint16_t dotColor(const VocProg& p) {
  if (p.state == VST_NEW) return C_FAINT;
  if (p.state == VST_LEARN) return C_ORANGE;
  return vocabIsMastered(p) ? C_GREEN : C_TEAL;
}

static void wordRow(int y, bool sel, int idx, const char* rightText) {
  rowBase(y, sel);
  const VocView v = vocabView(idx);
  const VocProg& p = vocabProg(idx);
  char fit[64];
  textFit(v.word, 112, fontFor(v.lang), fit, sizeof(fit));
  const int ww = textDraw(16, y + 19, fit, C_TEXT, fontFor(v.lang));
  const int rw = rightText ? textWidth(rightText, FONT_KO) + 8 : 52;
  textFit(v.meaning, SCREEN_W - 16 - 16 - ww - 10 - rw - 8, FONT_KO, fit, sizeof(fit));
  textDraw(16 + ww + 10, y + 19, fit, C_SUBTEXT, FONT_KO);
  if (rightText) textRight(SCREEN_W - 18, y + 19, rightText, C_ORANGE, FONT_KO);
  else {
    tft.fillCircle(SCREEN_W - 18, y + 12, 4, dotColor(p));
    if (p.flags & VF_STAR) drawStar(SCREEN_W - 34, y + 12, 6, C_YELLOW);
  }
}

// ---------------- word list
static int16_t listIdx[VOC_MAX];
static int listN = 0, listSel = 0, listTop = 0, detailPos = 0;

static void drawListRow(int r) {
  const int pos = listTop + r;
  const int y = LIST_Y + r * VLIST_H;
  if (pos >= listN) { bgFill(6, y, SCREEN_W - 12, VLIST_H - 1); return; }
  wordRow(y, pos == listSel, listIdx[pos], nullptr);
}

static void drawList() {
  st = S_LIST;
  listN = 0;
  for (int i = 0; i < vocabCount(); i++) if (vocabInScope(i, SC())) listIdx[listN++] = i;
  if (listSel >= listN) listSel = max(0, listN - 1);
  fullBg();
  if (listN == 0) textCenter(SCREEN_W / 2, 120, "이 범위에는 단어가 없어요", C_SUBTEXT, FONT_KO);
  for (int r = 0; r < LIST_ROWS; r++) drawListRow(r);
}

static void moveList(int dir) {
  if (listN == 0) return;
  const int old = listSel, oldTop = listTop;
  listSel = (listSel + dir + listN) % listN;
  if (listSel < listTop) listTop = listSel;
  if (listSel >= listTop + LIST_ROWS) listTop = listSel - LIST_ROWS + 1;
  if (listTop != oldTop) { for (int r = 0; r < LIST_ROWS; r++) drawListRow(r); }
  else { drawListRow(old - listTop); drawListRow(listSel - listTop); }
}

static void drawWordPage(int idx, const char* info, bool showStar) {
  const VocView v = vocabView(idx);
  const VocProg& p = vocabProg(idx);
  const int x = langChip(v.lang);
  if (showStar && (p.flags & VF_STAR)) drawStar(x - 14, 44, 8, C_YELLOW);
  drawBigWord(SCREEN_W / 2, 100, v);
  if (v.reading[0]) textCenter(SCREEN_W / 2, 124, v.reading, C_SUBTEXT, fontFor(v.lang));
  wrapCenter(v.meaning, 150, 22, 2, C_TEXT, FONT_KO);
  if (v.example[0]) wrapCenter(v.example, 190, 18, 1, C_SUBTEXT, fontFor(v.lang));
  textCenter(SCREEN_W / 2, 232, info, C_FAINT, FONT_KO);
}

static void drawDetail() {
  st = S_DETAIL;
  const int idx = listIdx[detailPos];
  const VocProg& p = vocabProg(idx);
  fullBg();
  char b[64];
  if (p.state == VST_NEW) snprintf(b, sizeof(b), "새 단어 · 아직 안 봤어요");
  else if (p.state == VST_LEARN) snprintf(b, sizeof(b), "학습 중 · 본 횟수 %u · 틀림 %u", p.seen, p.wrongCnt);
  else snprintf(b, sizeof(b), "복습 간격 %u일 · 틀림 %u", p.ivl, p.wrongCnt);
  drawWordPage(idx, b, true);
}

// ============================================================ scope picker
#define SC_HDR_LANG 900
#define SC_HDR_DECK 901
static int16_t scE[64];
static uint16_t scN[64];
static int scCnt = 0, scSel = 0, scTop = 0;

// is this row part of the current scope? (all / language rows are radio buttons, deck rows check boxes)
static bool scMark(int pos) {
  const int code = scE[pos];
  if (code >= 900) return false;
  if (code < 0) return SC() < 0;
  if (code >= 100) return scopeIsLang(SC()) && (SC() & 0xFF) == code - 100;
  return scopeIsDecks(SC()) && ((SC() >> code) & 1);
}

static void buildScope() {
  scCnt = 0;
  scE[scCnt] = -1; scN[scCnt++] = vocabCount();
  int lc[8] = {0}, dc[VOC_DECKS] = {0};
  for (int i = 0; i < vocabCount(); i++) { const int l = vocabView(i).lang; lc[l < 8 ? l : 7]++; dc[vocabDeckOf(i) % VOC_DECKS]++; }
  bool any = false;
  for (int l = 0; l < 8; l++) if (lc[l]) {
    if (!any) { scE[scCnt] = SC_HDR_LANG; scN[scCnt++] = 0; any = true; }
    scE[scCnt] = 100 + l; scN[scCnt++] = lc[l];
  }
  if (vocabDeckCount() > 0) {
    scE[scCnt] = SC_HDR_DECK; scN[scCnt++] = 0;
    for (int d = 0; d < vocabDeckCount() && scCnt < 63; d++) if (dc[d]) { scE[scCnt] = d; scN[scCnt++] = dc[d]; }
  }
  scSel = 0;
  for (int i = 0; i < scCnt; i++) if (scMark(i)) { scSel = i; break; }
  scTop = max(0, scSel - LIST_ROWS + 1);
}

static void drawScopeRow(int r) {
  const int pos = scTop + r;
  const int y = LIST_Y + r * VLIST_H;
  if (pos >= scCnt) { bgFill(6, y, SCREEN_W - 12, VLIST_H - 1); return; }
  const int code = scE[pos];
  if (code >= 900) {
    bgFill(6, y, SCREEN_W - 12, VLIST_H - 1);
    textDraw(14, y + 19, code == SC_HDR_LANG ? "언어별" : "단어장별 · 여러 개 체크 가능", C_ORANGE, FONT_KO);
    return;
  }
  rowBase(y, pos == scSel);
  char lab[40], fit[40], n[12];
  if (code < 0) snprintf(lab, sizeof(lab), "전체 (섞어서)");
  else if (code >= 100) snprintf(lab, sizeof(lab), "%s", LANG_FULL[code - 100 < 8 ? code - 100 : 7]);
  else snprintf(lab, sizeof(lab), "%s", vocabDeckName(code));
  textFit(lab, 200, FONT_KO, fit, sizeof(fit));
  if (code >= 0 && code < 100) {          // deck: check box
    tft.drawRoundRect(14, y + 7, 14, 14, 3, scMark(pos) ? C_GREEN : C_SUBTEXT);
    if (scMark(pos)) tft.fillRoundRect(16, y + 9, 10, 10, 2, C_GREEN);
  } else if (scMark(pos)) tft.fillCircle(21, y + 14, 4, C_GREEN);
  textDraw(34, y + 19, fit, C_TEXT, FONT_KO);
  snprintf(n, sizeof(n), "%u", scN[pos]);
  textRight(SCREEN_W - 20, y + 19, n, C_SUBTEXT, FONT_KO);
}

static void drawScope() {
  st = S_SCOPE;
  buildScope();
  fullBg();
  for (int r = 0; r < LIST_ROWS; r++) drawScopeRow(r);
}

static void moveScope(int dir) {
  const int old = scSel, oldTop = scTop;
  for (int k = 0; k < scCnt; k++) {
    scSel = (scSel + dir + scCnt) % scCnt;
    if (scE[scSel] < 900) break;
  }
  if (scSel < scTop) scTop = scSel;
  if (scSel >= scTop + LIST_ROWS) scTop = scSel - LIST_ROWS + 1;
  if (scSel == 0) scTop = 0;
  if (scTop != oldTop) { for (int r = 0; r < LIST_ROWS; r++) drawScopeRow(r); }
  else { drawScopeRow(old - scTop); drawScopeRow(scSel - scTop); }
}

// ============================================================ wrong-answer notebook
#define NB_ACTION 32767
#define NB_ROWS 6
#define NB_Y 60
static int16_t nbE[VOC_MAX * 2 + 4];
static int16_t nbTmp[VOC_MAX];
static int nbN = 0, nbSel = 0, nbTop = 0, nbView = 0, nbIdx = -1, nbCount = 0;
static bool nbConfirm = false;

static int cmpWord(const void* a, const void* b) {
  return strcmp(vocabView(*(const int16_t*)a).word, vocabView(*(const int16_t*)b).word);
}
static int cmpDate(const void* a, const void* b) {
  const int d = (int)vocabProg(*(const int16_t*)b).wrongDay - (int)vocabProg(*(const int16_t*)a).wrongDay;
  return d ? d : cmpWord(a, b);
}
static int cmpCountDesc(const void* a, const void* b) {
  const int d = (int)vocabProg(*(const int16_t*)b).wrongCnt - (int)vocabProg(*(const int16_t*)a).wrongCnt;
  return d ? d : cmpWord(a, b);
}

static void buildNote() {
  int m = 0;
  for (int i = 0; i < vocabCount(); i++) if (vocabInScope(i, SC()) && (vocabProg(i).flags & VF_NOTE)) nbTmp[m++] = i;
  nbCount = m;
  qsort(nbTmp, m, sizeof(int16_t), nbView == 0 ? cmpDate : nbView == 1 ? cmpWord : cmpCountDesc);
  nbN = 0;
  if (m > 0) nbE[nbN++] = NB_ACTION;
  int last = -1;
  for (int k = 0; k < m; k++) {
    if (nbView == 0) {
      const int day = vocabProg(nbTmp[k]).wrongDay;
      if (day != last) { nbE[nbN++] = (int16_t)(-day - 1); last = day; }
    }
    nbE[nbN++] = nbTmp[k];
  }
  if (nbSel >= nbN) nbSel = max(0, nbN - 1);
  if (nbSel < nbN && nbE[nbSel] < 0 && nbN > 0) nbSel = (nbSel + 1 < nbN) ? nbSel + 1 : 0;
}

static void drawNoteTabs() {
  bgFill(0, 32, SCREEN_W, 26);
  static const char* const T[3] = {"날짜별", "단어별", "많이 틀린 순"};
  int x = 8;
  for (int i = 0; i < 3; i++) {
    const int w = textWidth(T[i], FONT_KO) + 18;
    if (i == nbView) tft.fillRoundRect(x, 34, w, 22, 11, C_BLUE);
    else tft.drawRoundRect(x, 34, w, 22, 11, C_FAINT);
    textDraw(x + 9, 50, T[i], i == nbView ? C_TEXT : C_SUBTEXT, FONT_KO);
    x += w + 6;
  }
}

static void drawNoteRow(int r) {
  const int pos = nbTop + r;
  const int y = NB_Y + r * VLIST_H;
  if (pos >= nbN) { bgFill(6, y, SCREEN_W - 12, VLIST_H - 1); return; }
  const int e = nbE[pos];
  if (e == NB_ACTION) {
    rowBase(y, pos == nbSel);
    char b[40];
    snprintf(b, sizeof(b), "오답 %d개 복습하기", nbCount > 20 ? 20 : nbCount);
    textDraw(16, y + 19, b, C_GREEN, FONT_KO);
    return;
  }
  if (e < 0) {
    bgFill(6, y, SCREEN_W - 12, VLIST_H - 1);
    char b[32];
    vocabDayLabel((uint16_t)(-e - 1), b, sizeof(b));
    textDraw(14, y + 19, b, C_ORANGE, FONT_KO);
    return;
  }
  char b[16];
  snprintf(b, sizeof(b), "%u회", vocabProg(e).wrongCnt);
  wordRow(y, pos == nbSel, e, b);
}

static void drawNote() {
  st = S_NOTE;
  buildNote();
  fullBg();
  drawNoteTabs();
  if (nbN == 0) {
    textCenter(SCREEN_W / 2, 118, "오답노트가 비었어요", C_TEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 144, "틀린 단어가 여기에 쌓여요", C_SUBTEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 166, "직접 지우기 전에는 남아 있어요", C_SUBTEXT, FONT_KO);
    return;
  }
  for (int r = 0; r < NB_ROWS; r++) drawNoteRow(r);
  textCenter(SCREEN_W / 2, 236, "OK 열기    오른쪽 보기 바꾸기", C_FAINT, FONT_KO);
}

static void moveNote(int dir) {
  if (nbN == 0) return;
  const int old = nbSel, oldTop = nbTop;
  for (int k = 0; k < nbN; k++) {
    nbSel = (nbSel + dir + nbN) % nbN;
    if (nbE[nbSel] >= 0) break;
  }
  if (nbSel < nbTop) nbTop = nbSel;
  if (nbSel >= nbTop + NB_ROWS) nbTop = nbSel - NB_ROWS + 1;
  if (nbTop > 0 && nbTop == nbSel && nbE[nbSel - 1] < 0) nbTop--;          // keep the date header with its first word
  if (nbSel <= 1) nbTop = 0;
  if (nbTop != oldTop) { for (int r = 0; r < NB_ROWS; r++) drawNoteRow(r); }
  else { drawNoteRow(old - nbTop); drawNoteRow(nbSel - nbTop); }
}

static void drawNoteButtons() {
  keyButton(0, 3, C_SEL, 0, nbConfirm ? "취소" : "뒤로", "");
  keyButton(1, 3, nbConfirm ? C_RED : C_ORANGE, 1, nbConfirm ? "한 번 더!" : "노트에서 삭제", "");
  keyButton(2, 3, C_SEL, 3, "★", "");
}

static void drawNoteDetail() {
  st = S_NOTE_DETAIL;
  fullBg();
  const VocProg& p = vocabProg(nbIdx);
  char d[32], b[72];
  vocabDayLabel(p.wrongDay, d, sizeof(d));
  snprintf(b, sizeof(b), "오답 %u회 · 마지막 %s", p.wrongCnt, d);
  drawWordPage(nbIdx, b, true);
  bgFill(0, 218, SCREEN_W, 20);
  drawNoteButtons();
}

// ============================================================ stats / settings / help
static void drawStats() {
  st = S_STATS;
  cnt = vocabCounts(SC());
  fullBg();
  const VocabStats& s = vocabStats();
  char b[40];
  int y = 56;
  auto row = [&](const char* l, const char* v, uint16_t c) {
    textDraw(18, y, l, C_SUBTEXT, FONT_KO);
    textRight(SCREEN_W - 18, y, v, c, FONT_KO);
    y += 23;
  };
  textDraw(18, y, "연속 학습", C_SUBTEXT, FONT_KO);
  drawStreak(SCREEN_W - 18, y, s.streak);
  y += 23;
  snprintf(b, sizeof(b), "%u개", s.studiedToday);            row("오늘 푼 문제", b, C_TEXT);
  const int acc = s.studiedToday ? s.correctToday * 100 / s.studiedToday : 0;
  snprintf(b, sizeof(b), "%d%%", acc);                       row("오늘 정답률", b, acc >= 80 ? C_GREEN : C_TEXT);
  snprintf(b, sizeof(b), "%d개", cnt.total);                 row("전체 단어", b, C_TEXT);
  snprintf(b, sizeof(b), "%d개", cnt.mastered);              row("외운 단어 (21일 이상)", b, C_GREEN);
  const int bx = 18, bw = SCREEN_W - 36, by = y + 2;
  const uint16_t col[4] = {C_BLUE, C_ORANGE, C_TEAL, C_GREEN};
  if (cnt.total > 0) {
    const int seg[4] = {cnt.nNew, cnt.learn, cnt.young, cnt.mastered};
    int x = bx;
    for (int i = 0; i < 4; i++) {
      int w = bw * seg[i] / cnt.total;
      if (i == 3) w = bx + bw - x;
      if (w > 0) tft.fillRect(x, by, w, 10, col[i]);
      x += w;
    }
  }
  const char* lab[4] = {"신규", "학습", "복습", "외움"};
  for (int i = 0; i < 4; i++) {
    tft.fillCircle(24 + i * 74, by + 26, 4, col[i]);
    textDraw(32 + i * 74, by + 32, lab[i], C_SUBTEXT, FONT_KO);
  }
}

static const uint8_t NEW_OPTS[] = {5, 10, 15, 20, 30, 50};
static const uint16_t REV_OPTS[] = {50, 100, 200, 500};
static const char* const DIR_NAMES[] = {"단어 → 뜻", "뜻 → 단어", "섞어서"};
static int setSel = 0;

static void drawSettingsRow(int i) {
  const int y = 66 + i * 36;
  bgFill(6, y, SCREEN_W - 12, 33);
  if (i == setSel) tft.fillRoundRect(8, y, SCREEN_W - 16, 32, 9, C_SEL);
  const VocabCfg& c = vocabCfg();
  char b[40];
  static const char* const lab[3] = {"하루 새 단어", "하루 복습 최대", "카드 방향"};
  if (i < 3) {
    textDraw(20, y + 22, lab[i], C_TEXT, FONT_KO);
    if (i == 0) snprintf(b, sizeof(b), "<  %u개  >", c.newPerDay);
    else if (i == 1) snprintf(b, sizeof(b), "<  %u개  >", c.revCap);
    else snprintf(b, sizeof(b), "<  %s  >", DIR_NAMES[c.dir > 2 ? 0 : c.dir]);
    textRight(SCREEN_W - 20, y + 22, b, i == setSel ? C_TEXT : C_SUBTEXT, FONT_KO);
  } else {
    textCenter(SCREEN_W / 2, y + 22, "돌아가기", C_TEXT, FONT_KO);
  }
}

static void drawSettings() {
  st = S_SETTINGS;
  fullBg();
  textDraw(14, 52, "학습 설정", C_TEXT, FONT_KO);
  for (int i = 0; i < 4; i++) drawSettingsRow(i);
  textCenter(SCREEN_W / 2, 236, "왼쪽/오른쪽으로 값 바꾸기", C_FAINT, FONT_KO);
}

static void setRow(int n) { const int o = setSel; setSel = n; drawSettingsRow(o); drawSettingsRow(setSel); }

static void changeSetting(int dir) {
  VocabCfg& c = vocabCfg();
  if (setSel == 0) {
    int i = 0;
    for (; i < 5 && NEW_OPTS[i] < c.newPerDay; i++) {}
    if (NEW_OPTS[i] != c.newPerDay && dir > 0) i = max(0, i - 1);
    c.newPerDay = NEW_OPTS[constrain(i + dir, 0, 5)];
  } else if (setSel == 1) {
    int i = 0;
    for (; i < 3 && REV_OPTS[i] < c.revCap; i++) {}
    c.revCap = REV_OPTS[constrain(i + dir, 0, 3)];
  } else if (setSel == 2) {
    c.dir = (c.dir + dir + 3) % 3;
  } else return;
  drawSettingsRow(setSel);
}

static void drawHelp() {
  st = S_HELP;
  fullBg();
  textDraw(14, 52, "사용법", C_TEXT, FONT_KO);
  static const char* const L[] = {
    "1. 카드를 보고 OK로 뒤집어요",
    "2. 얼마나 알았는지 눌러요",
    "    왼쪽  몰라요: 이번에 다시 나와요",
    "    OK  알아요: 며칠 뒤에 다시 나와요",
    "    오른쪽  쉬워요: 더 오래 뒤에 나와요",
    "3. 위 버튼은 즐겨찾기(별)예요",
    "4. 틀린 단어는 오답노트에 쌓여요",
  };
  for (int i = 0; i < 7; i++) textDraw(14, 76 + i * 22, L[i], i == 0 || i == 1 || i >= 5 ? C_TEXT : C_SUBTEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 236, "아무 버튼이나 누르면 돌아가요", C_FAINT, FONT_KO);
}

// ============================================================ entry points
void vocabUiEnter() {
  homeSel = homeTop = 0;
  listSel = listTop = 0;
  nbSel = nbTop = 0;
  nbView = 0;
  sessionDirty = false;
  drawHome();
}

void vocabUiRedraw() {
  switch (st) {
    case S_HOME:      drawHome(); break;
    case S_FRONT:     drawFront(); break;
    case S_BACK:      drawBack(); break;
    case S_QUIZ:      drawQuiz(); break;
    case S_QUIZ_RES:  drawQuiz(); for (int i = 0; i < choiceN; i++) drawChoiceRow(i, true); break;
    case S_OX:        drawOx(); break;
    case S_OX_RES:    break;
    case S_MATCH:     drawMatch(); break;
    case S_SUMMARY:   drawSummary(); break;
    case S_LIST:      drawList(); break;
    case S_DETAIL:    drawDetail(); break;
    case S_STATS:     drawStats(); break;
    case S_SETTINGS:  drawSettings(); break;
    case S_SCOPE:     drawScope(); break;
    case S_NOTE:      drawNote(); break;
    case S_NOTE_DETAIL: drawNoteDetail(); break;
    case S_HELP:      drawHelp(); break;
  }
}

void vocabUiLeave() {
  saveNow();
  st = S_HOME;
}

static void leaveToHome() { saveNow(); drawHome(); }

static void homeAction() {
  switch (homeSel) {
    case 0: startSession(M_SRS); break;
    case 1: drawScope(); break;
    case 2: nbSel = nbTop = 0; drawNote(); break;
    case 3: startSession(M_STAR); break;
    case 4: startSession(M_QUIZ); break;
    case 5: startSession(M_OX); break;
    case 6: startMatch(); break;
    case 7: listSel = listTop = 0; drawList(); break;
    case 8: drawStats(); break;
    case 9: setSel = 0; drawSettings(); break;
    case 10: drawHelp(); break;
  }
}

bool vocabUiEvent(InputEvent e) {
  switch (st) {
    case S_HOME:
      if (vocabCount() == 0) return e == EV_LEFT || e == EV_OK;
      if (e == EV_LEFT) return true;
      if (e == EV_DOWN) moveHome(+1);
      else if (e == EV_UP) moveHome(-1);
      else if (e == EV_RIGHT) drawScope();
      else if (e == EV_OK) homeAction();
      return false;

    case S_FRONT:
      if (e == EV_LEFT) leaveToHome();
      else if (e == EV_UP) { vocabToggleStar(queue[qPos]); sessionDirty = true; drawBand(queue[qPos], true); }
      else if (e == EV_OK || e == EV_RIGHT || e == EV_DOWN) drawBack();
      return false;
    case S_BACK:
      if (e == EV_LEFT) gradeCard(G_AGAIN);
      else if (e == EV_OK) gradeCard(G_GOOD);
      else if (e == EV_RIGHT) gradeCard(G_EASY);
      else if (e == EV_UP) { vocabToggleStar(queue[qPos]); sessionDirty = true; drawBand(queue[qPos], true); }
      return false;

    case S_QUIZ:
      if (e == EV_DOWN) moveChoice(+1);
      else if (e == EV_UP) moveChoice(-1);
      else if (e == EV_OK || e == EV_RIGHT) finishQuiz();
      else if (e == EV_LEFT) leaveToHome();
      return false;
    case S_QUIZ_RES:
      if (e == EV_OK || e == EV_RIGHT || e == EV_DOWN) nextQuestion();
      else if (e == EV_LEFT) leaveToHome();
      return false;

    case S_OX:
      if (e == EV_RIGHT) answerOx(true);
      else if (e == EV_LEFT) answerOx(false);
      else if (e == EV_OK_LONG || e == EV_UP) leaveToHome();
      return false;
    case S_OX_RES:
      if (e == EV_OK || e == EV_RIGHT || e == EV_DOWN || e == EV_LEFT) nextQuestion();
      return false;

    case S_MATCH:
      if (e == EV_DOWN) matchMove(+1);
      else if (e == EV_UP) matchMove(-1);
      else if (e == EV_OK || e == EV_RIGHT) matchSelect();
      else if (e == EV_LEFT) {
        if (mStage == 1) { mStage = 0; for (int i = 0; i < mN; i++) drawMatchRow(i); }
        else leaveToHome();
      }
      return false;

    case S_SUMMARY:
      if (e == EV_OK) {
        bool ok = false;
        if (mode == M_SRS) ok = startSession(M_SRS);                        // goal done? it keeps going with extra words
        else if (mode == M_MATCH) ok = startMatch();
        else if (mode == M_QUIZ || mode == M_OX) ok = startSession(mode);
        if (!ok && st == S_SUMMARY) { delay(900); drawHome(); }
      } else if (e == EV_LEFT) drawHome();
      return false;

    case S_LIST:
      if (e == EV_DOWN) moveList(+1);
      else if (e == EV_UP) moveList(-1);
      else if (e == EV_LEFT) drawHome();
      else if ((e == EV_OK || e == EV_RIGHT) && listN > 0) { detailPos = listSel; drawDetail(); }
      return false;
    case S_DETAIL:
      if (e == EV_UP) { vocabToggleStar(listIdx[detailPos]); sessionDirty = true; drawDetail(); }
      else if (e == EV_LEFT || e == EV_OK) { saveNow(); drawList(); }
      return false;

    case S_SCOPE:
      if (e == EV_DOWN) moveScope(+1);
      else if (e == EV_UP) moveScope(-1);
      else if (e == EV_LEFT || e == EV_RIGHT) { vocabSaveProgress(); drawHome(); }
      else if (e == EV_OK) {
        const int code = scE[scSel];
        if (code >= 900) return false;
        bool before[LIST_ROWS];
        for (int r = 0; r < LIST_ROWS; r++) before[r] = (scTop + r < scCnt) && scMark(scTop + r);
        if (code < 0) { vocabSetScope(-1); vocabSaveProgress(); drawHome(); return false; }
        if (code >= 100) { vocabSetScope(SCOPE_LANG_FLAG | (code - 100)); vocabSaveProgress(); drawHome(); return false; }
        int mask = scopeIsDecks(SC()) ? SC() : 0;      // deck row: tick / untick, several can be on
        mask ^= (1 << code);
        vocabSetScope(mask ? mask : -1);
        for (int r = 0; r < LIST_ROWS; r++)
          if (scTop + r < scCnt && (r == scSel - scTop || before[r] != scMark(scTop + r))) drawScopeRow(r);
      }
      return false;

    case S_NOTE:
      if (e == EV_DOWN) moveNote(+1);
      else if (e == EV_UP) moveNote(-1);
      else if (e == EV_LEFT) drawHome();
      else if (e == EV_RIGHT) { nbView = (nbView + 1) % 3; nbSel = nbTop = 0; drawNote(); }
      else if (e == EV_OK && nbN > 0) {
        const int en = nbE[nbSel];
        if (en == NB_ACTION) startSession(M_WRONG);
        else if (en >= 0) { nbIdx = en; nbConfirm = false; drawNoteDetail(); }
      }
      return false;
    case S_NOTE_DETAIL:
      if (e == EV_LEFT) {
        if (nbConfirm) { nbConfirm = false; drawNoteButtons(); } else { saveNow(); drawNote(); }
      } else if (e == EV_UP) {
        vocabToggleStar(nbIdx); sessionDirty = true; drawNoteDetail();
      } else if (e == EV_OK) {
        if (!nbConfirm) { nbConfirm = true; drawNoteButtons(); }
        else { vocabNoteClear(nbIdx); sessionDirty = true; nbConfirm = false; saveNow(); drawNote(); msg("오답노트에서 지웠어요"); }
      }
      return false;

    case S_STATS:
      if (e == EV_LEFT || e == EV_OK) drawHome();
      return false;
    case S_HELP:
      if (e != EV_NONE) drawHome();
      return false;

    case S_SETTINGS:
      if (e == EV_DOWN) setRow((setSel + 1) % 4);
      else if (e == EV_UP) setRow((setSel + 3) % 4);
      else if (e == EV_LEFT) changeSetting(-1);
      else if (e == EV_RIGHT) changeSetting(+1);
      else if (e == EV_OK && setSel == 3) { vocabCfgChanged(); drawHome(); }
      return false;
  }
  return false;
}

void vocabUiEncoder(int delta) {
  const int dir = delta > 0 ? +1 : -1;
  switch (st) {
    case S_HOME:     if (vocabCount() > 0) moveHome(dir); break;
    case S_QUIZ:     moveChoice(dir); break;
    case S_LIST:     moveList(dir); break;
    case S_SCOPE:    moveScope(dir); break;
    case S_NOTE:     moveNote(dir); break;
    case S_MATCH:    matchMove(dir); break;
    case S_FRONT:    drawBack(); break;
    case S_SETTINGS: setRow((setSel + dir + 4) % 4); break;
    default: break;
  }
}

void vocabUiUpdate() {
  if (msgUntil && (int32_t)(millis() - msgUntil) > 0) {
    msgUntil = 0;
    if (st == S_HOME) drawHome();
    else if (st == S_NOTE) drawNote();
  }
  if (vocabTakeChanged() && st == S_HOME) drawHome();
  if (st == S_MATCH && millis() - mLastTick > 1000) { mLastTick = millis(); drawMatchTimer(); }
}
