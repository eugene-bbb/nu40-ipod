// Tamagotchi: pet state, growth over (wall clock) time, care actions, link to the iPhone app.
#pragma once
#include <Arduino.h>

enum PetStage : uint8_t { PET_EGG, PET_BABY, PET_CHILD, PET_TEEN, PET_ADULT, PET_GONE };
enum PetAct : uint8_t { PA_MEAL, PA_SNACK, PA_CLEAN, PA_SLEEP, PA_MEDICINE };

struct PetData {
  uint32_t magic;
  uint8_t  stage, form, sleeping, sick;
  uint8_t  hunger;            // fullness 0..100 (100 = full tummy)
  uint8_t  happy, energy, poop;
  uint8_t  health, candy, careN, eggMin;
  uint16_t exp;
  uint16_t pad;
  uint32_t careSum;
  uint32_t lastEpoch;         // local wall clock of the last save (0 = unknown)
  char     name[20];
};

void petBegin();
void petPoll();                          // every loop(): time passes, study rewards, app sync
const PetData& petGet();
bool petNeedsCare();                     // hungry / dirty / sick (menu badge)
bool petAct(PetAct a);                   // true = it worked (a toast says what happened either way)
bool petCanPlay();                       // enough energy etc. (toast on refusal)
void petPlayResult(int wins, int rounds);
void petWarmEgg();                       // OK on the egg: hatches sooner
void petNewEgg();
bool petTakeToast(char* out, size_t cap);
void petSave();                          // flush now (leaving the screen)
int  petGrowthPercent();
const char* petStageName();
const char* petFormName();
