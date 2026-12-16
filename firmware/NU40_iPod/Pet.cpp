#include "Pet.h"
#include "Clock.h"
#include "Link.h"
#include "Vocab.h"
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;

#define PET_FILE   "/pet.bin"
#define PET_MAGIC  0x3154504EUL        // "NPT1"
#define EGG_MIN    3                   // minutes until the egg hatches
#define AWAY_CAP   480                 // at most 8 h of "away" time is charged after the device was off
#define EXP_BABY   100                 // exp needed: baby -> child
#define EXP_CHILD  400
#define EXP_TEEN   1000

static PetData d;
static bool    gapDone = false, dirty = false, syncDirty = true;
static uint32_t lastTickMs = 0, lastSaveMs = 0, lastSyncMs = 0;
static uint8_t cH, cK, cE, cP, cS, cX, cC, cB, cHeal, awayToggle;
static uint16_t badMin;
static uint16_t lastCorrect = 0, studyAcc = 0;
static char     toastBuf[48];
static bool     toastNew = false;

static void toast(const char* s) { strncpy(toastBuf, s, sizeof(toastBuf) - 1); toastBuf[sizeof(toastBuf) - 1] = 0; toastNew = true; }
static void addv(uint8_t& v, int delta) { v = (uint8_t)constrain((int)v + delta, 0, 100); }

static void copyName(char* dst, const char* src, size_t cap) {
  size_t n = strlen(src);
  if (n >= cap) { n = cap - 1; while (n > 0 && (((uint8_t)src[n]) & 0xC0) == 0x80) n--; }
  memcpy(dst, src, n);
  dst[n] = 0;
}

static void freshEgg() {
  memset(&d, 0, sizeof(d));
  d.magic = PET_MAGIC;
  d.stage = PET_EGG;
  d.hunger = 80; d.happy = 80; d.energy = 90; d.health = 100;
  d.candy = 2;
  cH = cK = cE = cP = cS = cX = cC = cB = cHeal = 0;
  badMin = 0;
}

void petSave() {
  if (!dirty) return;
  if (clockValid()) d.lastEpoch = clockEpoch();
  InternalFS.remove(PET_FILE);
  File f(InternalFS);
  if (f.open(PET_FILE, FILE_O_WRITE)) { f.write((const uint8_t*)&d, sizeof(d)); f.close(); }
  dirty = false;
  lastSaveMs = millis();
}

static void touch() { dirty = true; syncDirty = true; }

const PetData& petGet() { return d; }

const char* petStageName() {
  static const char* const N[] = {"알", "아기", "어린이", "청소년", "어른", "별"};
  return N[d.stage < 6 ? d.stage : 5];
}
const char* petFormName() {
  static const char* const N[] = {"별빛형", "동글형", "쫑긋형"};
  return d.stage == PET_ADULT ? N[d.form % 3] : "";
}

int petGrowthPercent() {
  static const uint16_t LO[] = {0, 0, EXP_BABY, EXP_CHILD, EXP_TEEN};
  static const uint16_t HI[] = {1, EXP_BABY, EXP_CHILD, EXP_TEEN, EXP_TEEN};
  if (d.stage == PET_ADULT) return 100;
  if (d.stage > PET_ADULT) return 0;
  if (d.stage == PET_EGG) return d.eggMin * 100 / EGG_MIN;
  return constrain(((int)d.exp - LO[d.stage]) * 100 / (HI[d.stage] - LO[d.stage]), 0, 100);
}

bool petNeedsCare() {
  if (d.stage == PET_EGG || d.stage == PET_GONE) return false;
  return !d.sleeping && (d.hunger < 25 || d.poop >= 2 || d.sick || d.happy < 20);
}

bool petTakeToast(char* out, size_t cap) {
  if (!toastNew) return false;
  toastNew = false;
  strncpy(out, toastBuf, cap - 1);
  out[cap - 1] = 0;
  return true;
}

static void sendState() {
  if (!linkReady()) return;
  linkSendf("PS %u %u %u %u %u %u %u %u %u %u %u %d\x1f%s", d.stage, d.form, d.hunger, d.happy, d.energy, d.poop, d.health,
            d.sick, d.sleeping, d.candy, d.exp, petGrowthPercent(), d.name);
  syncDirty = false;
  lastSyncMs = millis();
}

// ---------------------------------------------------------------- growth
static void hatch() {
  d.stage = PET_BABY;
  if (!d.name[0]) {
    static const char* const NAMES[] = {"몽이", "보리", "콩이", "하루", "별이", "두리", "나비", "초코"};
    copyName(d.name, NAMES[(millis() / 7 + d.candy) % 8], sizeof(d.name));
  }
  toast("알이 깨어났어요!");
  touch();
}

static void evolveCheck() {
  uint8_t ns = d.stage;
  if (d.stage == PET_BABY && d.exp >= EXP_BABY) ns = PET_CHILD;
  else if (d.stage == PET_CHILD && d.exp >= EXP_CHILD) ns = PET_TEEN;
  else if (d.stage == PET_TEEN && d.exp >= EXP_TEEN) ns = PET_ADULT;
  if (ns == d.stage) return;
  d.stage = ns;
  if (ns == PET_ADULT) {
    const int avg = d.careN ? (int)(d.careSum / d.careN) : 60;
    d.form = avg >= 68 ? 0 : (avg >= 48 ? 1 : 2);
  }
  toast("무럭무럭 자랐어요!");
  touch();
}

static void addExp(int n) {
  if (d.stage < PET_BABY || d.stage > PET_TEEN) return;
  d.exp = (uint16_t)min(60000, (int)d.exp + n);
  evolveCheck();
}

static void minuteTick(bool away) {
  if (d.stage == PET_GONE) return;
  if (d.stage == PET_EGG) { if (++d.eggMin >= EGG_MIN) hatch(); touch(); return; }
  if (away) { awayToggle ^= 1; if (awayToggle) return; }

  if (d.sleeping) {
    if (++cH >= 30) { cH = 0; addv(d.hunger, -1); }
    if (++cE >= 3)  { cE = 0; addv(d.energy, +1); }
    if (d.energy >= 100) { d.sleeping = 0; toast("푹 자고 일어났어요!"); }
  } else {
    if (++cH >= 12) { cH = 0; addv(d.hunger, -1); }
    const int speed = (d.hunger < 20 || d.poop >= 2 || d.sick) ? 2 : 1;
    cK += speed;
    if (cK >= 15) { cK = 0; addv(d.happy, -1); }
    if (++cE >= 10) { cE = 0; addv(d.energy, -1); }
    if (d.energy == 0) { d.sleeping = 1; toast("너무 졸려서 잠들었어요"); }
    if (!away && ++cP >= 150) {
      cP = 0;
      if (d.hunger > 15 && d.poop < 3) { d.poop++; toast("응가를 했어요!"); }
    }
    if (++cX >= 15) { cX = 0; if (!d.sick) addExp(1); }
    if (++cC >= 60) {
      cC = 0;
      d.careSum += ((int)d.hunger + d.happy + d.energy + d.health) / 4;
      if (++d.careN >= 250) { d.careSum /= 2; d.careN /= 2; }
    }
    // getting sick: dirty or starving for too long
    const bool bad = d.poop >= 2 || d.hunger == 0;
    if (!away && bad) { if (++badMin >= 90 && !d.sick) { d.sick = 1; toast("몸이 안 좋아 보여요..."); } }
    else if (badMin > 0) badMin--;
  }
  if (d.sick) { if (++cS >= 10) { cS = 0; addv(d.health, -1); } }
  else if (d.hunger > 40 && d.happy > 30) { if (++cHeal >= 6) { cHeal = 0; addv(d.health, +1); } }
  if (d.hunger == 0 && ++cB >= 20) { cB = 0; addv(d.health, -1); }

  if (d.health == 0) {
    d.stage = PET_GONE;
    d.sleeping = 0;
    toast("별나라로 떠났어요...");
  }
  touch();
}

void petPoll() {
  const uint32_t now = millis();
  while (now - lastTickMs >= 60000UL) {
    lastTickMs += 60000UL;
    minuteTick(false);
    if (dirty && now - lastSaveMs > 30UL * 60000UL) petSave();
  }
  if (!gapDone && clockValid()) {                    // the device was off: some time passed meanwhile
    gapDone = true;
    if (d.lastEpoch > 0) {
      const uint32_t t = clockEpoch();
      if (t > d.lastEpoch) {
        uint32_t gap = (t - d.lastEpoch) / 60;
        if (gap > AWAY_CAP) gap = AWAY_CAP;
        for (uint32_t i = 0; i < gap && d.stage != PET_GONE; i++) minuteTick(true);
      }
    }
  }
  // studying on the device feeds the pet: 5 right answers = 1 candy, every right answer = 1 growth point
  const uint16_t corr = vocabStats().correctToday;
  if (corr < lastCorrect) lastCorrect = corr;
  if (corr > lastCorrect) {
    const int diff = corr - lastCorrect;
    lastCorrect = corr;
    if (d.stage != PET_EGG && d.stage != PET_GONE) {
      addExp(diff);
      studyAcc += diff;
      if (studyAcc >= 5) {
        const int n = studyAcc / 5;
        studyAcc %= 5;
        d.candy = (uint8_t)min(99, d.candy + n);
        toast("공부 보상! 간식을 받았어요");
      }
      touch();
    }
  }
  if (syncDirty && now - lastSyncMs > 4000) sendState();
}

// ---------------------------------------------------------------- actions
bool petAct(PetAct a) {
  if (d.stage == PET_EGG) { toast("아직 알이에요"); return false; }
  if (d.stage == PET_GONE) return false;
  if (d.sleeping && a != PA_SLEEP) { toast("쿨쿨 자는 중이에요"); return false; }
  switch (a) {
    case PA_MEAL:
      if (d.hunger >= 90) { toast("배가 불러서 안 먹어요"); return false; }
      addv(d.hunger, 30); addv(d.happy, 3); addExp(1);
      toast("냠냠! 맛있게 먹었어요");
      break;
    case PA_SNACK:
      if (d.candy == 0) { toast("간식이 없어요. 공부하면 받아요!"); return false; }
      d.candy--;
      addv(d.hunger, 8); addv(d.happy, 15);
      toast("달콤한 간식! 기분 최고");
      break;
    case PA_CLEAN:
      if (d.poop == 0) { toast("이미 깨끗해요"); return false; }
      addv(d.happy, 3 * d.poop);
      d.poop = 0;
      badMin = 0;
      toast("반짝반짝 깨끗해졌어요");
      break;
    case PA_SLEEP:
      if (d.sleeping) { d.sleeping = 0; toast("일어났어요"); }
      else if (d.energy > 85) { toast("아직 졸리지 않대요"); return false; }
      else { d.sleeping = 1; toast("불을 끄고 재워요. 잘 자요"); }
      break;
    case PA_MEDICINE:
      if (!d.sick) { toast("아프지 않아요"); return false; }
      d.sick = 0; badMin = 0;
      addv(d.health, 15); addv(d.happy, -5);
      toast("약 먹고 다 나았어요!");
      break;
  }
  touch();
  petSave();
  return true;
}

bool petCanPlay() {
  if (d.stage == PET_EGG) { toast("아직 알이에요"); return false; }
  if (d.stage == PET_GONE) return false;
  if (d.sleeping) { toast("쿨쿨 자는 중이에요"); return false; }
  if (d.sick) { toast("아파서 놀 수 없어요"); return false; }
  if (d.energy < 15) { toast("너무 피곤해요. 재워 주세요"); return false; }
  return true;
}

void petPlayResult(int wins, int rounds) {
  addv(d.energy, -12);
  addv(d.happy, wins * 8);
  addExp(wins * 2);
  int gain = wins >= rounds ? 2 : (wins >= 3 ? 1 : 0);
  d.candy = (uint8_t)min(99, d.candy + gain);
  touch();
  petSave();
}

void petWarmEgg() {
  if (d.stage != PET_EGG) return;
  if (++d.eggMin >= EGG_MIN) hatch();
  else toast("따뜻해요... 곧 깨어나요");
  touch();
  petSave();
}

void petNewEgg() {
  freshEgg();
  touch();
  petSave();
  toast("새로운 알을 받았어요");
}

// ---------------------------------------------------------------- link
static bool handler(const char* tag, char* args) {
  if (strcmp(tag, "PN") == 0) {                      // the phone names the pet
    while (*args == ' ') args++;
    if (*args && d.stage != PET_GONE) { copyName(d.name, args, sizeof(d.name)); touch(); petSave(); }
    return true;
  }
  if (strcmp(tag, "PG") == 0) { syncDirty = true; lastSyncMs = 0; return true; }
  return false;
}

void petBegin() {
  InternalFS.begin();
  bool ok = false;
  File f(InternalFS);
  if (f.open(PET_FILE, FILE_O_READ)) {
    if (f.size() == sizeof(d) && f.read((uint8_t*)&d, sizeof(d)) == (int)sizeof(d) && d.magic == PET_MAGIC && d.stage <= PET_GONE) ok = true;
    f.close();
  }
  if (!ok) { freshEgg(); dirty = true; }
  d.name[sizeof(d.name) - 1] = 0;
  lastTickMs = millis();
  lastSaveMs = lastTickMs;
  lastCorrect = vocabStats().correctToday;
  linkAddHandler(handler);
}
