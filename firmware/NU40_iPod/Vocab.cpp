#include "Vocab.h"
#include "Config.h"
#include "Clock.h"
#include "Link.h"
#include <InternalFileSystem.h>
#include "flash/flash_nrf5x.h"

#define DATA_MAGIC 0x33564E55UL     // "UNV3"
#define PROG_MAGIC 0x33504E55UL     // "UNP3"
#define HDR_SIZE   1024
#define MASTER_IVL 21

struct DataHdr { uint32_t magic; uint16_t count; uint8_t ndecks, r0; uint32_t bytes, r1; char decks[VOC_DECKS][VOC_DECK_NAME]; };
struct ProgHdr {
  uint32_t magic;
  uint16_t count, streak, lastDay, statsDay, studied, correct, newToday, revToday;
  uint8_t  newPerDay, dir;
  uint16_t revCap;
  uint32_t r0, r1;
};
static_assert(sizeof(DataHdr) <= HDR_SIZE, "header too big");
static_assert(sizeof(ProgHdr) == 32, "progress header size");
static_assert(sizeof(ProgHdr) + VOC_MAX * sizeof(VocProg) <= VOCAB_PROG_SIZE, "progress does not fit");

static VocProg  prog[VOC_MAX];
static VocProg  oldProg[VOC_MAX];
static uint32_t off[VOC_MAX];
static int      count = 0, oldCount = 0;
static int      ndecks = 0;
static char     deckNames[VOC_DECKS][VOC_DECK_NAME];
static int      scopeSel = -1;
static VocabStats stats = {0, 0, 0, 0, 0};
static VocabCfg   cfg = {10, 0, 100};
static uint16_t lastDay = 0, statsDay = 0;
static bool     changed = false, progDirty = false;

// staging while the app sends a new library
static bool     staging = false;
static uint32_t wrOff = HDR_SIZE;

int vocabCount() { return count; }
VocProg& vocabProg(int i) { return prog[i]; }
const VocabStats& vocabStats() { return stats; }
VocabCfg& vocabCfg() { return cfg; }
bool vocabTakeChanged() { bool c = changed; changed = false; return c; }
int vocabDeckCount() { return ndecks; }
const char* vocabDeckName(int d) { return (d >= 0 && d < ndecks) ? deckNames[d] : ""; }
bool vocabIsMastered(const VocProg& p) { return p.state == VST_REVIEW && p.ivl >= MASTER_IVL; }

const char* vocabLangName(uint8_t lang) {
  static const char* const N[] = {"EN", "JA", "ZH", "ES", "FR", "DE", "KO", "기타"};
  return N[lang < 8 ? lang : 7];
}
bool vocabIsLatin(uint8_t lang) { return lang == VL_EN || lang == VL_ES || lang == VL_FR || lang == VL_DE; }

static const uint8_t* entryAt(int i) { return (const uint8_t*)(uintptr_t)(VOCAB_DATA_ADDR + off[i]); }

uint8_t vocabDeckOf(int i) { return entryAt(i)[5]; }
int vocabScope() { return scopeSel; }
void vocabSetScope(int sc) { if (sc != scopeSel) { scopeSel = sc; progDirty = true; } }
bool vocabInScope(int i, int sc) {
  if (sc < 0) return true;
  if (sc & SCOPE_LANG_FLAG) return entryAt(i)[4] == (sc & 0xFF);
  const uint8_t d = entryAt(i)[5];
  return d < VOC_DECKS && ((sc >> d) & 1);
}
static void fixScope() {
  if (scopeSel < 0) return;
  if (scopeSel & SCOPE_LANG_FLAG) { if ((scopeSel & 0xFF) > 7) scopeSel = -1; return; }
  const int valid = ndecks >= 31 ? 0x7FFFFFFF : ((1 << ndecks) - 1);
  scopeSel &= valid;
  if (scopeSel == 0) scopeSel = -1;
}

VocView vocabView(int i) {
  const uint8_t* e = entryAt(i);
  VocView v;
  memcpy(&v.id, e, 4);
  v.lang = e[4];
  v.deck = e[5];
  const char* s = (const char*)e + 6;
  v.word = s;    s += strlen(s) + 1;
  v.reading = s; s += strlen(s) + 1;
  v.meaning = s; s += strlen(s) + 1;
  v.example = s;
  return v;
}

// ---------------------------------------------------------------- dates
static int32_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int)doe - 719468;
}

static void civilFromDays(int32_t z, int& y, unsigned& m, unsigned& d) {
  z += 719468;
  const int era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = (unsigned)(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  y = (int)yoe + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y += (m <= 2);
}

static uint16_t realToday() {
  if (!clockValid()) return 0;
  ClockTime t;
  clockNow(t);
  return (uint16_t)daysFromCivil(t.year, t.month, t.day);
}

static uint16_t curDay() {
  uint16_t t = realToday();
  if (t) return t;
  if (statsDay) return statsDay;
  return lastDay ? lastDay : 1;
}

uint16_t vocabTodayDay() { return curDay(); }

void vocabDayLabel(uint16_t day, char* out, size_t cap) {
  const uint16_t t = curDay();
  if (day == 0) snprintf(out, cap, "날짜 모름");
  else if (day == t) snprintf(out, cap, "오늘");
  else if (day + 1 == t) snprintf(out, cap, "어제");
  else {
    int y; unsigned m, d;
    civilFromDays(day, y, m, d);
    snprintf(out, cap, "%u월 %u일", m, d);
  }
}

static void rollDay() {
  const uint16_t today = realToday();
  if (!today) return;
  if (today != statsDay) {
    statsDay = today;
    stats.studiedToday = stats.correctToday = stats.newToday = stats.revToday = 0;
    progDirty = true;
  }
  if (lastDay && lastDay + 1 < today && stats.streak) { stats.streak = 0; progDirty = true; }
}

// ---------------------------------------------------------------- flash
static void newProg(int i, uint32_t id) { prog[i] = {id, VST_NEW, 0, 0, 0, 2500, 0, 0, 0, 0}; }

void vocabSaveProgress() {
  if (!progDirty) return;
  static uint8_t buf[sizeof(ProgHdr) + VOC_MAX * sizeof(VocProg)];
  ProgHdr h = {PROG_MAGIC, (uint16_t)count, stats.streak, lastDay, statsDay, stats.studiedToday, stats.correctToday,
               stats.newToday, stats.revToday, cfg.newPerDay, cfg.dir, cfg.revCap, 0, (uint32_t)(scopeSel + 1)};
  memcpy(buf, &h, sizeof(h));
  memcpy(buf + sizeof(h), prog, (size_t)count * sizeof(VocProg));
  const size_t len = (sizeof(h) + (size_t)count * sizeof(VocProg) + 3) & ~3u;
  flash_nrf5x_write(VOCAB_PROG_ADDR, buf, len);
  flash_nrf5x_flush();
  progDirty = false;
}

static void loadAll() {
  count = 0;
  ndecks = 0;
  const DataHdr* h = (const DataHdr*)(uintptr_t)VOCAB_DATA_ADDR;
  if (h->magic == DATA_MAGIC && h->count <= VOC_MAX && h->bytes <= VOCAB_DATA_SIZE - HDR_SIZE) {
    uint32_t o = HDR_SIZE;
    int n = 0;
    for (; n < h->count; n++) {
      if (o + 8 > VOCAB_DATA_SIZE) break;
      off[n] = o;
      const uint8_t* e = (const uint8_t*)(uintptr_t)(VOCAB_DATA_ADDR + o);
      const char* s = (const char*)e + 6;
      for (int k = 0; k < 4; k++) s += strlen(s) + 1;
      o += (((const uint8_t*)s - e) + 3) & ~3u;
      if (o > HDR_SIZE + h->bytes) break;
    }
    if (n == h->count) {
      count = n;
      ndecks = h->ndecks > VOC_DECKS ? VOC_DECKS : h->ndecks;
      memcpy(deckNames, h->decks, sizeof(deckNames));
    }
  }
  for (int i = 0; i < count; i++) { uint32_t id; memcpy(&id, entryAt(i), 4); newProg(i, id); }

  const ProgHdr* p = (const ProgHdr*)(uintptr_t)VOCAB_PROG_ADDR;
  if (p->magic == PROG_MAGIC && p->count <= VOC_MAX) {
    stats.streak = p->streak;
    lastDay = p->lastDay;
    statsDay = p->statsDay;
    stats.studiedToday = p->studied;
    stats.correctToday = p->correct;
    stats.newToday = p->newToday;
    stats.revToday = p->revToday;
    if (p->newPerDay >= 1 && p->newPerDay <= 100) cfg.newPerDay = p->newPerDay;
    if (p->dir <= 2) cfg.dir = p->dir;
    if (p->revCap >= 10 && p->revCap <= 1000) cfg.revCap = p->revCap;
    scopeSel = (int)p->r1 - 1;
    fixScope();
    const VocProg* e = (const VocProg*)(p + 1);
    for (int i = 0; i < p->count && i < count; i++) {
      if (e[i].id == prog[i].id) prog[i] = e[i];
    }
  }
}

// ---------------------------------------------------------------- scheduling (Anki-like, simplified SM-2)
struct Sched { VocProg p; uint8_t step; bool again; };

static Sched schedule(const VocProg& in, int grade, uint8_t step, uint16_t today) {
  Sched s = {in, step, false};
  VocProg& p = s.p;
  if (p.ease < 1300) p.ease = 2500;

  auto graduate = [&](uint16_t ivl) {
    p.state = VST_REVIEW;
    p.ivl = ivl;
    p.due = today + ivl;
    s.step = 0;
  };

  if (p.state != VST_REVIEW) {                       // new or (re)learning: two good answers in a row
    p.state = VST_LEARN;
    switch (grade) {
      case G_AGAIN: s.step = 0; s.again = true; p.due = today; break;
      case G_HARD:  s.again = true; p.due = today; break;
      case G_GOOD:
        if (step == 0) { s.step = 1; s.again = true; p.due = today; }
        else graduate(p.ivl ? p.ivl : 1);
        break;
      default: graduate(4); break;
    }
    return s;
  }

  const uint32_t ivl = p.ivl ? p.ivl : 1;
  uint32_t n = ivl;
  switch (grade) {
    case G_AGAIN:
      p.lapses++;
      p.ease = p.ease > 1500 ? p.ease - 200 : 1300;
      p.state = VST_LEARN;
      p.ivl = 1;
      p.due = today;
      s.step = 0;
      s.again = true;
      return s;
    case G_HARD:
      n = max(ivl + 1, ivl * 12 / 10);
      p.ease = p.ease > 1450 ? p.ease - 150 : 1300;
      break;
    case G_GOOD:
      n = max(ivl + 1, ivl * p.ease / 1000);
      break;
    default:
      n = max(ivl + 1, ivl * p.ease * 13 / 10000);
      p.ease = p.ease < 2850 ? p.ease + 150 : 3000;
      break;
  }
  if (n > 365) n = 365;
  p.ivl = (uint16_t)n;
  p.due = today + p.ivl;
  return s;
}

static void fmtDays(uint32_t d, char* out, size_t cap) {
  if (d < 30) snprintf(out, cap, "%u일 뒤", (unsigned)d);
  else if (d < 365) snprintf(out, cap, "%u달 뒤", (unsigned)(d / 30));
  else snprintf(out, cap, "1년 뒤");
}

void vocabPreview(int idx, int grade, uint8_t step, char* out, size_t cap) {
  const uint16_t today = curDay();
  Sched s = schedule(prog[idx], grade, step, today);
  if (s.again) snprintf(out, cap, grade == G_AGAIN ? "이번에 다시" : "조금 뒤");
  else fmtDays(s.p.due > today ? s.p.due - today : 1, out, cap);
}

static void noteWrong(VocProg& p, uint16_t today) {
  p.flags |= VF_NOTE;
  p.wrongDay = today;
  if (p.wrongCnt < 65535) p.wrongCnt++;
}

static void touchStreak(uint16_t today) {
  if (realToday() && lastDay != today) {
    stats.streak = (lastDay == today - 1) ? stats.streak + 1 : 1;
    lastDay = today;
  }
}

bool vocabGrade(int idx, int grade, uint8_t* step) {
  if (idx < 0 || idx >= count) return false;
  rollDay();
  const uint16_t today = curDay();
  VocProg& p = prog[idx];
  const bool wasNew = p.state == VST_NEW, wasRev = p.state == VST_REVIEW;
  Sched s = schedule(p, grade, *step, today);
  p = s.p;
  p.seen++;
  p.flags |= VF_DIRTY;
  *step = s.step;
  if (grade == G_AGAIN && !wasNew) noteWrong(p, today);
  stats.studiedToday++;
  if (grade >= G_GOOD) stats.correctToday++;
  if (wasNew) stats.newToday++;
  if (wasRev) stats.revToday++;
  touchStreak(today);
  progDirty = true;
  return s.again;
}

void vocabQuizResult(int idx, bool correct) {
  if (idx < 0 || idx >= count) return;
  rollDay();
  const uint16_t today = curDay();
  VocProg& p = prog[idx];
  p.seen++;
  p.flags |= VF_DIRTY;
  stats.studiedToday++;
  if (correct) {
    stats.correctToday++;
    const bool due = p.state == VST_NEW || p.state == VST_LEARN || p.due <= today;
    if (due) {
      const bool wasNew = p.state == VST_NEW;
      Sched s = schedule(p, G_GOOD, 1, today);   // skip the extra learning step
      p = s.p;
      if (wasNew) stats.newToday++;
    }
  } else {
    noteWrong(p, today);
    if (p.state == VST_REVIEW) {
      p.lapses++;
      p.ivl = max<uint16_t>(1, p.ivl / 2);
      p.due = today + 1;
      if (p.ease > 1500) p.ease -= 100;
    }
  }
  touchStreak(today);
  progDirty = true;
}

void vocabToggleStar(int idx) {
  if (idx < 0 || idx >= count) return;
  prog[idx].flags ^= VF_STAR;
  prog[idx].flags |= VF_DIRTY;
  progDirty = true;
}

void vocabNoteClear(int idx) {
  if (idx < 0 || idx >= count) return;
  prog[idx].flags &= ~VF_NOTE;
  prog[idx].flags |= VF_DIRTY;
  progDirty = true;
}

void vocabCfgChanged() {
  progDirty = true;
  vocabSaveProgress();
  if (linkReady()) linkSendf("VC %u %u %u", cfg.newPerDay, cfg.revCap, cfg.dir);
}

// ---------------------------------------------------------------- queues
VocCounts vocabCounts(int deck) {   // deck = scope
  rollDay();
  const uint16_t today = curDay();
  VocCounts c = {};
  for (int i = 0; i < count; i++) {
    if (!vocabInScope(i, deck)) continue;
    const VocProg& p = prog[i];
    c.total++;
    if (p.flags & VF_NOTE) c.wrong++;
    if (p.flags & VF_STAR) c.star++;
    if (p.state == VST_NEW) c.nNew++;
    else if (p.state == VST_LEARN) c.learn++;
    else {
      if (p.ivl >= MASTER_IVL) c.mastered++; else c.young++;
      if (p.due <= today) c.dueRev++;
    }
  }
  const int newLeft = max(0, (int)cfg.newPerDay - (int)stats.newToday);
  const int revLeft = max(0, (int)cfg.revCap - (int)stats.revToday);
  c.newAvail = min(c.nNew, newLeft);
  c.revAvail = min(c.dueRev, revLeft);
  return c;
}

static void shuffleIdx(int16_t* a, int n) {
  for (int i = n - 1; i > 0; i--) {
    const int j = random(i + 1);
    const int16_t t = a[i]; a[i] = a[j]; a[j] = t;
  }
}

static int16_t scratchA[VOC_MAX], scratchB[VOC_MAX], scratchC[VOC_MAX];

int vocabBuildSrsQueue(int deck, int16_t* out, int cap) {
  rollDay();
  const uint16_t today = curDay();
  int nl = 0, nr = 0, nn = 0;
  for (int i = 0; i < count; i++) {
    if (!vocabInScope(i, deck)) continue;
    const VocProg& p = prog[i];
    if (p.state == VST_LEARN) scratchA[nl++] = i;
    else if (p.state == VST_REVIEW && p.due <= today) scratchB[nr++] = i;
    else if (p.state == VST_NEW) scratchC[nn++] = i;
  }
  const int newLeft = max(0, (int)cfg.newPerDay - (int)stats.newToday);
  const int revLeft = max(0, (int)cfg.revCap - (int)stats.revToday);
  shuffleIdx(scratchA, nl);
  shuffleIdx(scratchB, nr);
  shuffleIdx(scratchC, nn);                  // random pick of today's new words
  nr = min(nr, revLeft);
  nn = min(nn, newLeft);
  for (int k = 0; k < nn; k++) scratchB[nr + k] = scratchC[k];
  shuffleIdx(scratchB, nr + nn);             // reviews and new words mixed
  int n = 0;
  for (int k = 0; k < nl && n < cap; k++) out[n++] = scratchA[k];
  for (int k = 0; k < nr + nn && n < cap; k++) out[n++] = scratchB[k];
  return n;
}

static int cmpDue(const void* a, const void* b) {
  return (int)prog[*(const int16_t*)a].due - (int)prog[*(const int16_t*)b].due;
}

// "더 학습하기": the daily limits are ignored. Reviews that are not due yet (soonest first) and fresh words.
int vocabBuildExtraQueue(int scope, int16_t* out, int cap) {
  const uint16_t today = curDay();
  int nr = 0, nn = 0;
  for (int i = 0; i < count; i++) {
    if (!vocabInScope(i, scope)) continue;
    const VocProg& p = prog[i];
    if (p.state == VST_REVIEW && p.due > today) scratchB[nr++] = i;
    else if (p.state == VST_NEW) scratchC[nn++] = i;
  }
  qsort(scratchB, nr, sizeof(int16_t), cmpDue);
  shuffleIdx(scratchC, nn);
  int takeNew = min(nn, cap / 2);
  int takeRev = min(nr, cap - takeNew);
  takeNew = min(nn, cap - takeRev);
  int n = 0;
  for (int k = 0; k < takeRev; k++) scratchA[n++] = scratchB[k];
  for (int k = 0; k < takeNew; k++) scratchA[n++] = scratchC[k];
  shuffleIdx(scratchA, n);
  for (int k = 0; k < n; k++) out[k] = scratchA[k];
  return n;
}

int vocabBuildPool(int deck, int kind, int16_t* out, int cap) {
  const uint16_t today = curDay();
  int m = 0;
  for (int i = 0; i < count; i++) {
    if (!vocabInScope(i, deck)) continue;
    if (kind == 1 && !(prog[i].flags & VF_NOTE)) continue;
    if (kind == 2 && !(prog[i].flags & VF_STAR)) continue;
    scratchA[m++] = i;
  }
  shuffleIdx(scratchA, m);
  int n = 0;
  if (kind != 0) {
    for (int k = 0; k < m && n < cap; k++) out[n++] = scratchA[k];
    return n;
  }
  for (int pr = 0; pr < 4 && n < cap; pr++) {             // wrong ones, due ones, the rest of the seen, then new words
    for (int k = 0; k < m && n < cap; k++) {
      const VocProg& p = prog[scratchA[k]];
      int q;
      if (p.flags & VF_NOTE) q = 0;
      else if (p.state == VST_LEARN || (p.state == VST_REVIEW && p.due <= today)) q = 1;
      else if (p.state == VST_REVIEW) q = 2;
      else q = 3;
      if (q == pr) out[n++] = scratchA[k];
    }
  }
  return n;
}

// ---------------------------------------------------------------- app messages
static int splitFields(char* s, char** out, int max) {
  int n = 0;
  out[n++] = s;
  for (char* p = s; *p && n < max; p++) {
    if (*p == '\x1F') { *p = '\0'; out[n++] = p + 1; }
  }
  return n;
}

static void copyUtf8(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (n >= cap) {
    n = cap - 1;
    while (n > 0 && (((uint8_t)src[n]) & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static bool appendWord(uint32_t id, uint8_t lang, uint8_t deck, const char* w, const char* r, const char* m, const char* x) {
  uint8_t buf[320];
  memcpy(buf, &id, 4);
  buf[4] = lang;
  buf[5] = deck;
  size_t len = 6;
  const char* parts[4] = {w, r, m, x};
  const size_t caps[4] = {48, 48, 96, 110};
  for (int k = 0; k < 4; k++) {
    size_t n = strlen(parts[k]);
    if (n > caps[k]) {
      n = caps[k];
      while (n > 0 && (((uint8_t)parts[k][n]) & 0xC0) == 0x80) n--;
    }
    memcpy(buf + len, parts[k], n);
    len += n;
    buf[len++] = '\0';
  }
  while (len & 3) buf[len++] = '\0';
  if (wrOff + len > VOCAB_DATA_SIZE) return false;
  off[count] = wrOff;
  flash_nrf5x_write(VOCAB_DATA_ADDR + wrOff, buf, (uint32_t)len);
  wrOff += len;
  prog[count] = {id, VST_NEW, 0, 0, 0, 2500, 0, 0, 0, 0};
  for (int i = 0; i < oldCount; i++) {                       // keep what the device already knows about this word
    if (oldProg[i].id == id) { prog[count] = oldProg[i]; break; }
  }
  count++;
  return true;
}

// VB <count> | VD idx US name | VW id US lang US deck US word US reading US meaning US example | VE | VC new rev dir | V PULL
static bool vocabHandler(const char* tag, char* args) {
  if (strcmp(tag, "VB") == 0) {
    if (count > 0) { oldCount = count; memcpy(oldProg, prog, (size_t)count * sizeof(VocProg)); }
    uint32_t zero = 0;                                        // invalidate the library until VE
    flash_nrf5x_write(VOCAB_DATA_ADDR, &zero, 4);
    flash_nrf5x_flush();
    staging = true;
    count = 0;
    ndecks = 0;
    wrOff = HDR_SIZE;
    memset(deckNames, 0, sizeof(deckNames));
    linkSendf("V READY");
    return true;
  }
  if (strcmp(tag, "VD") == 0) {
    if (!staging) return true;
    char* f[2];
    if (splitFields(args, f, 2) < 2) return true;
    const int d = atoi(f[0]);
    if (d >= 0 && d < VOC_DECKS) {
      copyUtf8(deckNames[d], f[1], sizeof(deckNames[d]));
      if (d + 1 > ndecks) ndecks = d + 1;
    }
    return true;
  }
  if (strcmp(tag, "VW") == 0) {
    if (!staging) return true;
    if (count >= VOC_MAX) { linkSendf("V ERR full"); return true; }
    char* f[8];
    const int n = splitFields(args, f, 8);
    if (n < 6) return true;
    const uint8_t deck = (uint8_t)constrain(atoi(f[2]), 0, VOC_DECKS - 1);
    if (!appendWord(strtoul(f[0], nullptr, 10), (uint8_t)constrain(atoi(f[1]), 0, 7), deck,
                    f[3], f[4], f[5], n >= 7 ? f[6] : "")) {
      linkSendf("V ERR full");
      return true;
    }
    if (count % 20 == 0) linkSendf("V ACK %d", count);
    return true;
  }
  if (strcmp(tag, "VE") == 0) {
    if (staging) {
      staging = false;
      DataHdr h = {};
      h.magic = DATA_MAGIC;
      h.count = (uint16_t)count;
      h.ndecks = (uint8_t)ndecks;
      h.bytes = wrOff - HDR_SIZE;
      memcpy(h.decks, deckNames, sizeof(deckNames));
      fixScope();
      flash_nrf5x_write(VOCAB_DATA_ADDR, &h, sizeof(h));
      flash_nrf5x_flush();
      progDirty = true;
      vocabSaveProgress();
      changed = true;
      linkSendf("V DONE %d", count);
    }
    return true;
  }
  if (strcmp(tag, "VN") == 0) {                               // VN id 0|1  (the app edits the notebook)
    unsigned long id = 0; unsigned on = 0;
    if (sscanf(args, "%lu %u", &id, &on) == 2) {
      for (int i = 0; i < count; i++) {
        if (prog[i].id != id) continue;
        if (on) prog[i].flags |= VF_NOTE; else prog[i].flags &= ~VF_NOTE;
        progDirty = true;
        vocabSaveProgress();
        break;
      }
    }
    return true;
  }
  if (strcmp(tag, "VC") == 0) {
    unsigned a = cfg.newPerDay, b = cfg.revCap, c = cfg.dir;
    if (sscanf(args, "%u %u %u", &a, &b, &c) == 3) {
      cfg.newPerDay = (uint8_t)constrain((int)a, 1, 100);
      cfg.revCap = (uint16_t)constrain((int)b, 10, 1000);
      cfg.dir = (uint8_t)constrain((int)c, 0, 2);
      progDirty = true;
      vocabSaveProgress();
      changed = true;
    }
    return true;
  }
  return false;
}

static int  reportIdx = -1;
static bool reportPull = false;

static bool pullHandler(const char* tag, char* args) {
  if (strcmp(tag, "V") != 0) return false;
  if (strncmp(args, "PULL", 4) == 0) {
    for (int i = 0; i < count; i++) prog[i].flags |= VF_DIRTY;
    reportPull = true;
    reportIdx = 0;
    linkSendf("VL %d", count);
    vocabCfgChanged();                                        // also tells the app our limits
  }
  return true;
}

void vocabReportToPhone() { reportIdx = 0; }

void vocabPoll() {
  if (reportIdx < 0 || !linkReady()) return;
  int sent = 0;
  while (reportIdx < count && sent < 8) {
    VocProg& p = prog[reportIdx++];
    if (!(p.flags & VF_DIRTY)) continue;
    linkSendf("VR %lu %u %u %u %u %u %u %u %u %u", (unsigned long)p.id, p.state, p.due, p.ivl, p.ease, p.seen, p.lapses, p.flags & 3, p.wrongDay, p.wrongCnt);
    p.flags &= ~VF_DIRTY;
    sent++;
  }
  if (reportIdx >= count) {
    linkSendf("VS %u %u %u %u %u", stats.streak, stats.studiedToday, stats.correctToday, stats.newToday, stats.revToday);
    if (reportPull) linkSendf("V PULLED");
    reportPull = false;
    reportIdx = -1;
  }
}

void vocabBegin() {
  InternalFS.begin();
  loadAll();
  rollDay();
  linkAddHandler(vocabHandler);
  linkAddHandler(pullHandler);
}
