// Vocabulary: the whole word library lives in flash (sent by the iPhone app, "VB/VD/VW/VE"),
// scheduling is Anki-style (new -> learning -> review with growing intervals) and runs on the device.
// Progress is reported back to the app ("VR/VS/VC").
#pragma once
#include <Arduino.h>

#define VOC_MAX    1000
#define VOC_DECKS  30
#define VOC_DECK_NAME 24

enum VocLang : uint8_t { VL_EN, VL_JA, VL_ZH, VL_ES, VL_FR, VL_DE, VL_KO, VL_OTHER };
enum VocState : uint8_t { VST_NEW = 0, VST_LEARN = 1, VST_REVIEW = 2 };
enum VocGrade : uint8_t { G_AGAIN = 0, G_HARD, G_GOOD, G_EASY };

#define VF_STAR   0x01     // favourite
#define VF_NOTE   0x02     // in the wrong-answer notebook (stays until the user deletes it)
#define VF_DIRTY  0x80     // changed since the last report to the phone

struct VocProg {           // 20 bytes per word
  uint32_t id;
  uint8_t  state, flags;
  uint16_t due;            // day number (days since 1970)
  uint16_t ivl;            // interval in days
  uint16_t ease;           // x1000, 1300..3000
  uint16_t seen, lapses;
  uint16_t wrongDay;       // day of the last wrong answer
  uint16_t wrongCnt;       // wrong answers in total
};

struct VocView {           // the text part lives in flash and is read in place
  uint32_t id;
  uint8_t  lang, deck;
  const char *word, *reading, *meaning, *example;
};

struct VocabStats { uint16_t streak, studiedToday, correctToday, newToday, revToday; };
struct VocabCfg   { uint8_t newPerDay, dir; uint16_t revCap; };   // dir: 0 word->meaning, 1 meaning->word, 2 mixed

struct VocCounts {
  int total, nNew, learn, young, mastered, dueRev, wrong, star, newAvail, revAvail;
};

void  vocabBegin();
int   vocabCount();
VocView vocabView(int i);
VocProg& vocabProg(int i);
uint8_t vocabDeckOf(int i);
int   vocabDeckCount();
const char* vocabDeckName(int d);
const char* vocabLangName(uint8_t lang);
bool  vocabIsLatin(uint8_t lang);

VocabCfg& vocabCfg();
void  vocabCfgChanged();                       // saved + reported
const VocabStats& vocabStats();
// scope: -1 = everything; SCOPE_LANG_FLAG|lang = one language; otherwise a bit mask of decks (bit d = deck d,
// several books / text titles can be studied together)
#define SCOPE_LANG_FLAG 0x40000000
static inline bool scopeIsLang(int sc) { return sc >= 0 && (sc & SCOPE_LANG_FLAG); }
static inline bool scopeIsDecks(int sc) { return sc > 0 && !(sc & SCOPE_LANG_FLAG); }
int   vocabScope();
void  vocabSetScope(int scope);
bool  vocabInScope(int i, int scope);
VocCounts vocabCounts(int scope);

// queues: indexes into the library
int   vocabBuildSrsQueue(int deck, int16_t* out, int cap);          // learning, due reviews, today's new words
int   vocabBuildExtraQueue(int scope, int16_t* out, int cap);       // after the daily goal: more new words + reviews ahead of time
int   vocabBuildPool(int deck, int kind, int16_t* out, int cap);    // kind 0 quiz mix, 1 wrong-answer notebook, 2 favourites

bool  vocabGrade(int idx, int grade, uint8_t* step);                // true = show it again in this session
void  vocabPreview(int idx, int grade, uint8_t step, char* out, size_t cap);
void  vocabQuizResult(int idx, bool correct);
void  vocabToggleStar(int idx);
void  vocabNoteClear(int idx);                 // user removes a word from the notebook
uint16_t vocabTodayDay();
void  vocabDayLabel(uint16_t day, char* out, size_t cap);   // today / yesterday / M월 D일
bool  vocabIsMastered(const VocProg& p);

void  vocabSaveProgress();
void  vocabReportToPhone();
void  vocabPoll();
bool  vocabTakeChanged();                      // the app replaced the library
