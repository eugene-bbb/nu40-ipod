// Data the iPhone pushes for the home-screen widgets: weather, next event, phone battery.
#pragma once
#include <Arduino.h>

enum WxIcon : uint8_t { WX_I_SUN, WX_I_MOON, WX_I_PARTLY, WX_I_CLOUD, WX_I_FOG, WX_I_RAIN, WX_I_SNOW, WX_I_STORM };

struct HomeWeather { bool valid; int8_t temp, hi, lo; uint8_t icon; char desc[16]; char place[24]; char err[40]; };
struct HomeEvent   { bool known; bool any; char when[20]; char title[64]; char err[40]; };
struct HomePhone   { bool valid; uint8_t percent; bool charging; };

// Which home widgets are on (bit 0 weather, bit 1 next event, bit 2 iPhone battery).
// Changed here or in the iPhone app; kept in flash and synced both ways ("HW <mask>").
#define HW_WEATHER 1
#define HW_EVENT   2
#define HW_PHONE   4
uint8_t homeWidgets();
void    homeSetWidgets(uint8_t mask);      // from the device's own settings screen

void homeDataBegin();
const HomeWeather& homeWeather();
const HomeEvent&   homeEvent();
const HomePhone&   homePhone();
bool homeDataTakeChanged();
void homePoll();                  // asks the app for widget data that is still missing
