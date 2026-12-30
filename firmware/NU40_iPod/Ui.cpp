#include "Ui.h"
#include "Config.h"
#include "Gfx.h"
#include "StatusBar.h"
#include "Battery.h"
#include "Clock.h"
#include "Link.h"
#include "Reader.h"
#include "Notify.h"
#include "Icons.h"
#include "HomeData.h"
#include "Theme.h"
#include "VocabUi.h"
#include "Pet.h"
#include "PetUi.h"
#include "Media.h"
#include "Hid.h"
#include "MusicUi.h"
#include "RemoteUi.h"
#include "AppIcons.h"
#include "NavUi.h"

enum Screen : uint8_t { SCR_HOME, SCR_MENU, SCR_SETTINGS, SCR_STUB, SCR_BOOKS, SCR_READER,
                        SCR_NOTIFS, SCR_NOTIF_DETAIL, SCR_CALL, SCR_SETTINGS_MENU, SCR_WIDGETS, SCR_THEME, SCR_VOCAB, SCR_PET, SCR_MUSIC, SCR_NAV, SCR_REMOTE };

static Screen screen = SCR_HOME;
// The wallpaper photo belongs to the home screen only; every other screen uses the plain theme.
static void setScreen(Screen s) { screen = s; bgSetWallpaperEnabled(s == SCR_HOME); }
static int    menuSel = 0;
static const char* stubName = "";

enum MenuId : uint8_t { M_NOTIF, M_MUSIC, M_APPLE, M_REMOTE, M_MAP, M_VOCAB, M_PET, M_BOOK, M_SETTINGS };
struct MenuItem { MenuId id; const char* label; uint16_t color; const uint8_t* icon; const uint16_t* art; };   // art: a full app icon instead of tile + glyph
static const MenuItem MENU[] = {
  {M_NOTIF,    "알림",     C_RED,     ICON_NOTIF},
  {M_MUSIC,    "스포티파이", C_PINK,    ICON_MUSIC, APPICON_SPOTIFY},
  {M_APPLE,    "애플 뮤직", C_RED,    ICON_MUSIC, APPICON_APPLE},
  {M_REMOTE,   "뮤직 리모컨", C_PURPLE, ICON_MUSIC},
  {M_MAP,      "지도",     C_GREEN,   ICON_MAP},
  {M_VOCAB,    "단어장",   C_ORANGE,  ICON_VOCAB},
  {M_PET,      "다마고치", C_YELLOW,  ICON_PET},
  {M_BOOK,     "책",       C_BLUE,    ICON_BOOK},
  {M_SETTINGS, "설정",     C_SUBTEXT, ICON_SETTINGS},
};
static const int MENU_COUNT = sizeof(MENU) / sizeof(MENU[0]);

#define MENU_TOP   34
#define MENU_ROW   26
#define MENU_VIS   7               // rows on screen above the hint line
static int menuTop = 0;
#define ROW_BASE   18       // text baseline inside a row

static bool batteryDirty = false;

// ---------------------------------------------------------------- Home
static int  homeMinuteShown = -2;
static bool homeLinkShown = false;

static bool cardsShown() { return (homeWidgets() & (HW_WEATHER | HW_EVENT)) != 0; }

static void drawHomeClock() {
  const int off = cardsShown() ? 0 : 16;
  bgFill(0, 30, SCREEN_W, 106 + off);

  const char* wd[] = {"일", "월", "화", "수", "목", "금", "토"};
  const int baseline = 100 + off;

  const int cw = textWidth("0", FONT_CLOCK);
  const int colonW = 16;
  const int gap = 6;
  const int total = cw * 4 + colonW + gap * 4;
  int x = (SCREEN_W - total) / 2;

  if (clockValid()) {
    ClockTime t;
    clockNow(t);
    char d[4];
    int digits[4] = {t.hour / 10, t.hour % 10, t.minute / 10, t.minute % 10};
    for (int i = 0; i < 4; i++) {
      if (i == 2) {                                   // colon
        tft.fillRect(x + 4, baseline - 38, 7, 7, C_TEXT);
        tft.fillRect(x + 4, baseline - 16, 7, 7, C_TEXT);
        x += colonW + gap;
      }
      snprintf(d, sizeof(d), "%d", digits[i]);
      textDraw(x, baseline, d, C_TEXT, FONT_CLOCK);
      x += cw + gap;
    }
    char date[40];
    snprintf(date, sizeof(date), "%d월 %d일 %s요일", t.month, t.day, wd[t.weekday]);
    textCenter(SCREEN_W / 2, 126 + off, date, C_TEXT, FONT_KO);
    homeMinuteShown = t.hour * 60 + t.minute;
  } else {
    for (int i = 0; i < 4; i++) {
      if (i == 2) {
        tft.fillRect(x + 4, baseline - 38, 7, 7, C_FAINT);
        tft.fillRect(x + 4, baseline - 16, 7, 7, C_FAINT);
        x += colonW + gap;
      }
      tft.fillRect(x + cw / 5, baseline - 28, cw * 3 / 5, 6, C_FAINT);
      x += cw + gap;
    }
    textCenter(SCREEN_W / 2, 126 + off, "iPhone과 연결하면 시간이 맞춰져요", C_SUBTEXT, FONT_KO);
    homeMinuteShown = -1;
  }
}

static int homeUnreadShown = -1;

static const uint16_t CARD_BG = RGB565(10, 12, 26);      // glass tint
#define GLASS_A 150                                      // 0..255, how strong the tint is

static const uint8_t* weatherIcon(uint8_t i) {
  switch (i) {
    case WX_I_SUN:    return ICON_WX_SUN;
    case WX_I_MOON:   return ICON_WX_MOON;
    case WX_I_PARTLY: return ICON_WX_PARTLY;
    case WX_I_CLOUD:  return ICON_WX_CLOUD;
    case WX_I_FOG:    return ICON_WX_FOG;
    case WX_I_RAIN:   return ICON_WX_RAIN;
    case WX_I_SNOW:   return ICON_WX_SNOW;
    default:          return ICON_WX_STORM;
  }
}

static uint16_t weatherColor(uint8_t i) {
  switch (i) {
    case WX_I_SUN:    return C_YELLOW;
    case WX_I_MOON:   return RGB565(190, 190, 255);
    case WX_I_PARTLY: return C_ORANGE;
    case WX_I_RAIN:   return C_BLUE;
    case WX_I_SNOW:   return C_TEAL;
    case WX_I_STORM:  return C_PURPLE;
    default:          return C_SUBTEXT;
  }
}

#define CARD_Y 138
#define CARD_H 52

static void drawWeatherCard(int x, int w) {
  char buf[64], fit[64];
  fillRoundRectBlend(x, CARD_Y, w, CARD_H, 12, CARD_BG, GLASS_A);
  const HomeWeather& wx = homeWeather();
  if (wx.valid) {
    drawIconGlass(x + 10, CARD_Y + 9, weatherIcon(wx.icon), weatherColor(wx.icon), CARD_BG, GLASS_A);
    snprintf(buf, sizeof(buf), "%d°", (int)wx.temp);
    const int tw = textDraw(x + 34, CARD_Y + 26, buf, C_TEXT, FONT_BOLD_BIG);
    if (w > 200 && wx.place[0]) textRight(x + w - 12, CARD_Y + 23, wx.place, C_SUBTEXT, FONT_KO);
    snprintf(buf, sizeof(buf), "%s %d°/%d°", wx.desc, (int)wx.lo, (int)wx.hi);
    textFit(buf, w - 20, FONT_KO, fit, sizeof(fit));
    textDraw(x + 10, CARD_Y + 45, fit, C_SUBTEXT, FONT_KO);
    (void)tw;
  } else {
    textDraw(x + 12, CARD_Y + 22, "날씨", C_TEXT, FONT_KO);
    textFit(wx.err[0] ? wx.err : "불러오는 중...", w - 20, FONT_KO, fit, sizeof(fit));
    textDraw(x + 12, CARD_Y + 43, fit, wx.err[0] ? C_YELLOW : C_FAINT, FONT_KO);
  }
}

static void drawEventCard(int x, int w) {
  char fit[72];
  fillRoundRectBlend(x, CARD_Y, w, CARD_H, 12, CARD_BG, GLASS_A);
  const HomeEvent& ev = homeEvent();
  tft.fillRoundRect(x + 10, CARD_Y + 10, 4, 16, 2, C_ORANGE);
  if (ev.known && ev.any) {
    textFit(ev.when, w - 36, FONT_KO, fit, sizeof(fit));
    textDraw(x + 20, CARD_Y + 23, fit, C_ORANGE, FONT_KO);
    textFit(ev.title, w - 20, FONT_KO, fit, sizeof(fit));
    textDraw(x + 10, CARD_Y + 45, fit, C_TEXT, FONT_KO);
  } else if (ev.known) {
    textDraw(x + 20, CARD_Y + 23, "일정", C_ORANGE, FONT_KO);
    textDraw(x + 10, CARD_Y + 45, "다음 일정 없음", C_SUBTEXT, FONT_KO);
  } else {
    textDraw(x + 20, CARD_Y + 23, "일정", C_ORANGE, FONT_KO);
    textFit(ev.err[0] ? ev.err : "불러오는 중...", w - 20, FONT_KO, fit, sizeof(fit));
    textDraw(x + 10, CARD_Y + 45, fit, ev.err[0] ? C_YELLOW : C_FAINT, FONT_KO);
  }
}

// Only the widgets that are switched on are drawn; one alone gets the full width.
static void drawHomeCards() {
  if (!cardsShown()) return;                   // nothing to draw; do not wipe the date line above
  bgFill(0, CARD_Y - 2, SCREEN_W, CARD_H + 4);
  const uint8_t m = homeWidgets();
  const bool wx = m & HW_WEATHER, ev = m & HW_EVENT;
  if (wx && ev) { drawWeatherCard(10, 148); drawEventCard(162, 148); }
  else if (wx)  drawWeatherCard((SCREEN_W - 148) / 2, 148);      // a single widget keeps the same size, centred
  else if (ev)  drawEventCard((SCREEN_W - 148) / 2, 148);
}

static void drawHomePill() {
  bgFill(0, 192, SCREEN_W, 40);
  const int unread = notifyUnread();
  if (unread > 0) {
    fillRoundRectBlend((SCREEN_W - 150) / 2, 198, 150, 28, 14, C_RED, 215);
    char b[24];
    snprintf(b, sizeof(b), "알림 %d개", unread);
    textCenter(SCREEN_W / 2, 218, b, C_WHITE, FONT_KO);
  } else {
    fillRoundRectBlend((SCREEN_W - 110) / 2, 198, 110, 28, 14, CARD_BG, GLASS_A);
    textCenter(SCREEN_W / 2, 218, "OK  메뉴", C_TEXT, FONT_KO);
  }
  homeUnreadShown = unread;

  // iPhone battery (pushed by the app): phone glyph + percent, so it is not mistaken for the device's own battery
  const HomePhone& ph = homePhone();
  if (ph.valid && (homeWidgets() & HW_PHONE)) {
    fillRoundRectBlend(8, 198, 70, 28, 14, CARD_BG, GLASS_A);
    drawIconGlass(17, 204, ICON_PHONE, ph.charging ? C_GREEN : C_TEXT, CARD_BG, GLASS_A);
    char b[8];
    snprintf(b, sizeof(b), "%u%%", (unsigned)ph.percent);
    textDraw(37, 218, b, ph.charging ? C_GREEN : C_TEXT, FONT_KO);
  }
}

static void drawHome() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_LINK_TEXT);
  drawHomeClock();
  drawHomeCards();
  drawHomePill();
  homeLinkShown = linkConnected();
}

// ---------------------------------------------------------------- Menu
static void drawAppIcon(int x, int y, const uint16_t* art) {
  tft.startWrite();
  for (int r = 0; r < APPICON_SIZE; r++)
    for (int c = 0; c < APPICON_SIZE; c++) {
      const uint16_t v = art[r * APPICON_SIZE + c];
      if (v != APPICON_CLEAR) tft.writePixel(x + c, y + r, v);
    }
  tft.endWrite();
}

static void drawMenuRow(int i) {
  if (i < menuTop || i >= menuTop + MENU_VIS) return;
  const int y = MENU_TOP + (i - menuTop) * MENU_ROW;
  const bool sel = (i == menuSel);
  bgFill(6, y, SCREEN_W - 12, MENU_ROW - 2);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, MENU_ROW - 2, 8, C_SEL);
  if (MENU[i].art) drawAppIcon(16, y + 1, MENU[i].art);
  else {
    tft.fillRoundRect(16, y + 1, 22, 22, 6, MENU[i].color);        // app-icon tile
    drawIcon(19, y + 4, MENU[i].icon, MENU[i].color);
  }
  textDraw(48, y + ROW_BASE, MENU[i].label, C_TEXT, FONT_KO);
  if (MENU[i].id == M_NOTIF && notifyUnread() > 0) {
    char b[8];
    snprintf(b, sizeof(b), "%d", notifyUnread());
    const int w = max(22, textWidth(b, FONT_KO) + 14);
    tft.fillRoundRect(SCREEN_W - 24 - w, y + 3, w, 18, 9, C_RED);
    textCenter(SCREEN_W - 24 - w / 2, y + ROW_BASE - 1, b, C_WHITE, FONT_KO);
  } else if (MENU[i].id == M_PET && petNeedsCare()) {
    tft.fillCircle(SCREEN_W - 30, y + 12, 6, C_RED);
  } else if (sel) {
    textRight(SCREEN_W - 20, y + ROW_BASE, ">", C_SUBTEXT, FONT_KO);
  }
}

static bool scrollMenu() {                                        // keep the selection in view
  const int old = menuTop;
  if (menuSel < menuTop) menuTop = menuSel;
  if (menuSel >= menuTop + MENU_VIS) menuTop = menuSel - MENU_VIS + 1;
  return old != menuTop;
}

static void drawMenuRows() {
  for (int i = 0; i < MENU_COUNT; i++) drawMenuRow(i);
  const int track = MENU_VIS * MENU_ROW - 2;                      // scroll bar at the right edge
  bgFill(315, MENU_TOP, 3, track);
  tft.fillRect(315, MENU_TOP + track * menuTop / MENU_COUNT, 3, track * MENU_VIS / MENU_COUNT, C_FAINT);
}

static void drawMenu() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  scrollMenu();
  drawMenuRows();
  textCenter(SCREEN_W / 2, 236, "왼쪽 홈   OK 선택", C_FAINT, FONT_KO);
}

static void moveMenu(int dir) {
  int old = menuSel;
  menuSel = (menuSel + dir + MENU_COUNT) % MENU_COUNT;
  if (scrollMenu()) { drawMenuRows(); return; }
  drawMenuRow(old);
  drawMenuRow(menuSel);
}

// ---------------------------------------------------------------- Settings (battery / link)
static void drawSettingsBody() {
  const BatteryState& b = batteryGet();
  bgFill(0, 34, SCREEN_W, SCREEN_H - 34);

  const int bw = 120, bh = 56;
  const int bx = (SCREEN_W - bw - 6) / 2;
  drawBatteryIcon(bx, 44, bw, bh, b.valid ? b.percent : 0, b.charging, b.full);

  char buf[48];
  if (b.valid) {
    snprintf(buf, sizeof(buf), "%u%%", (unsigned)b.percent);
    textCenter(SCREEN_W / 2, 140, buf, C_TEXT, FONT_BOLD_BIG);

    const char* st = b.full ? "충전 완료" : (b.charging ? "충전 중" : "배터리 사용 중");
    textCenter(SCREEN_W / 2, 164, st, (b.charging || b.full) ? C_GREEN : C_SUBTEXT, FONT_KO);

    snprintf(buf, sizeof(buf), "%u.%03u V%s", b.mv / 1000U, b.mv % 1000U, b.usb ? "  ·  USB 연결" : "");
    textCenter(SCREEN_W / 2, 186, buf, C_SUBTEXT, FONT_KO);
  } else {
    textCenter(SCREEN_W / 2, 150, "측정 중...", C_SUBTEXT, FONT_KO);
  }

  const bool linked = linkConnected();
  textCenter(SCREEN_W / 2, 210, linked ? "iPhone 연결됨" : "iPhone 연결 안 됨", linked ? C_BLUE : C_SUBTEXT, FONT_KO);
  snprintf(buf, sizeof(buf), "NU40 iPod  FW %s", FW_VERSION);
  textCenter(SCREEN_W / 2, 232, buf, C_FAINT, FONT_KO_SMALL);
  batteryDirty = false;
}

static void drawSettings() {
  bgFill(0, 0, SCREEN_W, STATUS_H);
  statusBarDraw(LEFT_CLOCK);
  drawSettingsBody();
}

// ---------------------------------------------------------------- Stub ("coming soon")
static void drawStub() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  textCenter(SCREEN_W / 2, 112, stubName, C_TEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 142, "곧 만들어질 기능이에요", C_SUBTEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 234, "왼쪽 뒤로", C_FAINT, FONT_KO);
}


// ---------------------------------------------------------------- Books (library list)
#define BOOK_ROWS 7
static int  bookSel = 0;
static int  bookTop = 0;
static const char* bookMsg1 = nullptr;     // non-null: show a message instead of the list
static const char* bookMsg2 = "";

static void drawBookRow(int r) {
  const int idx = bookTop + r;
  const int y = MENU_TOP + r * MENU_ROW;
  bgFill(6, y, SCREEN_W - 12, MENU_ROW - 2);
  if (idx >= readerBookCount()) return;
  const bool sel = (idx == bookSel);
  if (sel) tft.fillRoundRect(8, y, SCREEN_W - 16, MENU_ROW - 2, 8, C_SEL);
  textDraw(18, y + ROW_BASE, readerBookTitle(idx), C_TEXT, FONT_KO);
}

static void drawBooks() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  if (bookMsg1) {
    textCenter(SCREEN_W / 2, 108, bookMsg1, C_TEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 136, bookMsg2, C_SUBTEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 236, "OK 다시 시도   왼쪽 뒤로", C_FAINT, FONT_KO);
    return;
  }
  for (int r = 0; r < BOOK_ROWS; r++) drawBookRow(r);
  textCenter(SCREEN_W / 2, 236, "OK 읽기   왼쪽 뒤로", C_FAINT, FONT_KO);
}

static void loadBooks() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  textCenter(SCREEN_W / 2, 118, "책 목록을 불러오는 중...", C_SUBTEXT, FONT_KO);

  ReaderResult r = readerLoadLibrary();
  bookSel = 0;
  bookTop = 0;
  if (r == RD_OK) {
    bookMsg1 = nullptr;
  } else if (r == RD_EMPTY) {
    bookMsg1 = "책이 없어요";
    bookMsg2 = "iPhone 앱에서 TXT 책을 추가하세요";
  } else {
    bookMsg1 = "iPhone과 연결되지 않았어요";
    bookMsg2 = "앱을 열어 둔 채로 다시 시도하세요";
  }
  drawBooks();
}

static void moveBooks(int dir) {
  const int n = readerBookCount();
  if (n == 0) return;
  bookSel = (bookSel + dir + n) % n;
  if (bookSel < bookTop) bookTop = bookSel;
  if (bookSel >= bookTop + BOOK_ROWS) bookTop = bookSel - BOOK_ROWS + 1;
  if (bookSel == 0) bookTop = 0;
  if (bookSel == n - 1) bookTop = max(0, n - BOOK_ROWS);
  for (int r = 0; r < BOOK_ROWS; r++) drawBookRow(r);
}

static void openSelectedBook() {
  if (readerBookCount() == 0) { loadBooks(); return; }
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  textCenter(SCREEN_W / 2, 118, "책을 여는 중...", C_SUBTEXT, FONT_KO);
  if (readerOpen(bookSel)) {
    setScreen(SCR_READER);
  } else {
    bookMsg1 = "책을 열지 못했어요";
    bookMsg2 = "앱이 켜져 있는지 확인하세요";
    drawBooks();
  }
}


// ---------------------------------------------------------------- Notifications
#define NOTIF_ROWS 7
static int notifSel = 0;
static int notifTop = 0;

static uint16_t appColor(const char* appId) {
  if (strcmp(appId, "com.kakao.talk") == 0)        return C_YELLOW;
  if (strcmp(appId, "com.apple.MobileSMS") == 0)   return C_GREEN;
  if (strcmp(appId, "com.apple.mobilephone") == 0) return C_GREEN;
  if (strcmp(appId, "com.apple.facetime") == 0)    return C_GREEN;
  if (strcmp(appId, "com.burbn.instagram") == 0)   return C_PINK;
  if (strcmp(appId, "com.apple.mobilemail") == 0)  return C_BLUE;
  if (strcmp(appId, "com.google.Gmail") == 0)      return C_RED;
  return C_TEAL;
}

static void drawNotifRow(int r) {
  const int idx = notifTop + r;
  const int y = MENU_TOP + r * MENU_ROW;
  bgFill(6, y, SCREEN_W - 12, MENU_ROW - 2);
  if (idx >= notifyCount()) return;
  const NotifEntry& n = notifyAt(idx);
  if (idx == notifSel) tft.fillRoundRect(8, y, SCREEN_W - 16, MENU_ROW - 2, 8, C_SEL);
  if (n.unread) tft.fillCircle(17, y + 11, 3, C_BLUE);
  tft.fillRoundRect(26, y + 6, 4, 12, 2, appColor(n.appId));
  char line[140];
  snprintf(line, sizeof(line), "%s  %s", n.appName, n.title[0] ? n.title : n.message);
  char fit[140];
  textFit(line, SCREEN_W - 52, FONT_KO, fit, sizeof(fit));
  textDraw(38, y + ROW_BASE, fit, C_TEXT, FONT_KO);
}

static void drawNotifs() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  if (notifyCount() == 0) {
    textCenter(SCREEN_W / 2, 100, "받은 알림이 없어요", C_TEXT, FONT_KO);
    textCenter(SCREEN_W / 2, 128, "앱에서 허용한 알림만 표시돼요", C_SUBTEXT, FONT_KO);
    if (!notifyActive()) {
      textCenter(SCREEN_W / 2, 166, "알림 연결이 아직 안 됐어요", C_YELLOW, FONT_KO);
      textCenter(SCREEN_W / 2, 188, "설정 > Bluetooth > NU40 iPod", C_SUBTEXT, FONT_KO);
      textCenter(SCREEN_W / 2, 208, "> 시스템 알림 공유 켜기", C_SUBTEXT, FONT_KO);
    }
  } else {
    for (int r = 0; r < NOTIF_ROWS; r++) drawNotifRow(r);
  }
  textCenter(SCREEN_W / 2, 236, "OK 보기   왼쪽 뒤로", C_FAINT, FONT_KO);
}

static void moveNotifs(int dir) {
  const int n = notifyCount();
  if (n == 0) return;
  notifSel = (notifSel + dir + n) % n;
  if (notifSel < notifTop) notifTop = notifSel;
  if (notifSel >= notifTop + NOTIF_ROWS) notifTop = notifSel - NOTIF_ROWS + 1;
  if (notifSel == 0) notifTop = 0;
  for (int r = 0; r < NOTIF_ROWS; r++) drawNotifRow(r);
}

static void drawNotifDetail() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  if (notifSel >= notifyCount()) return;
  const NotifEntry& n = notifyAt(notifSel);

  tft.fillRoundRect(14, 38, 4, 18, 2, appColor(n.appId));
  textDraw(26, 53, n.appName, C_SUBTEXT, FONT_KO);
  if (n.minuteOfDay >= 0) {
    char t[10];
    snprintf(t, sizeof(t), "%d:%02d", n.minuteOfDay / 60, n.minuteOfDay % 60);
    textRight(SCREEN_W - 14, 53, t, C_SUBTEXT, FONT_KO);
  }

  char fit[100];
  int y = 82;
  if (n.title[0]) {
    textFit(n.title, SCREEN_W - 28, FONT_KO, fit, sizeof(fit));
    textDraw(14, y, fit, C_TEXT, FONT_KO);
    y += 22;
  }
  if (n.subtitle[0]) {
    textFit(n.subtitle, SCREEN_W - 28, FONT_KO, fit, sizeof(fit));
    textDraw(14, y, fit, C_SUBTEXT, FONT_KO);
    y += 22;
  }
  y += 8;
  char lines[5][104];
  int cnt = textWrap(n.message, SCREEN_W - 28, FONT_KO, &lines[0][0], sizeof(lines[0]), 5);
  for (int i = 0; i < cnt; i++) {
    textDraw(14, y, lines[i], C_TEXT, FONT_KO);
    y += 22;
  }
  textCenter(SCREEN_W / 2, 236, "왼쪽 뒤로", C_FAINT, FONT_KO);
}

// ---- Banner (drawn over whatever is on screen) ----
static bool     bannerOn = false;
static uint32_t bannerUntil = 0;
#define BANNER_MS 5000

static void drawBanner(const NotifEntry& n) {
  gfxBindTft();
  const int x = 6, y = 4, w = SCREEN_W - 12, h = 46;
  const uint16_t accent = appColor(n.appId);
  tft.fillRoundRect(x, y, w, h, 10, RGB565(34, 34, 40));
  tft.drawRoundRect(x, y, w, h, 10, C_FAINT);
  tft.fillRoundRect(x + 8, y + 9, 4, 28, 2, accent);

  char fit[110];
  int tx = x + 20;
  int aw = textDraw(tx, y + 19, n.appName, accent, FONT_KO);
  textFit(n.title[0] ? n.title : "", w - 28 - aw - 8, FONT_KO, fit, sizeof(fit));
  textDraw(tx + aw + 8, y + 19, fit, C_TEXT, FONT_KO);
  textFit(n.message[0] ? n.message : n.subtitle, w - 30, FONT_KO, fit, sizeof(fit));
  textDraw(tx, y + 39, fit, C_SUBTEXT, FONT_KO);
}

static void redrawCurrent();

static void dismissBanner() {
  if (!bannerOn) return;
  bannerOn = false;
  redrawCurrent();
}

// ---- Incoming call (full screen) ----
static NotifEntry callEntry;
static Screen     callReturn = SCR_HOME;

static void drawCall() {
  gfxBindTft();
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  textCenter(SCREEN_W / 2, 60, callEntry.appName[0] ? callEntry.appName : "전화", C_SUBTEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 92, "수신 전화", C_GREEN, FONT_KO);
  char fit[100];
  textFit(callEntry.title[0] ? callEntry.title : "알 수 없음", SCREEN_W - 28, FONT_KO, fit, sizeof(fit));
  // slightly bolder: draw twice, one pixel apart
  textCenter(SCREEN_W / 2, 140, fit, C_TEXT, FONT_KO);
  textCenter(SCREEN_W / 2 + 1, 140, fit, C_TEXT, FONT_KO);
  if (callEntry.subtitle[0]) {
    textFit(callEntry.subtitle, SCREEN_W - 28, FONT_KO, fit, sizeof(fit));
    textCenter(SCREEN_W / 2, 168, fit, C_SUBTEXT, FONT_KO);
  }
  tft.fillRoundRect(30, 196, SCREEN_W - 60, 30, 15, C_SEL);
  textCenter(SCREEN_W / 2, 217, "OK 길게 = 거절    다른 버튼 = 닫기", C_TEXT, FONT_KO);
}

static void enterCall(const NotifEntry& e) {
  if (screen == SCR_CALL) return;
  bannerOn = false;
  callEntry = e;
  callReturn = screen;
  setScreen(SCR_CALL);
  drawCall();
}

static void leaveCall() {
  if (screen != SCR_CALL) return;
  setScreen(callReturn);
  if (screen == SCR_READER) readerRepaintAll();
  else redrawCurrent();
}

static void showBanner(const NotifEntry& e) {
  if (screen == SCR_CALL) return;
  drawBanner(e);
  bannerOn = true;
  bannerUntil = millis() + BANNER_MS;
}


// ---------------------------------------------------------------- Settings menu + home widgets
static int setSel = 0;
static const char* const SET_ITEMS[] = {"기기 정보", "홈 위젯", "테마"};
#define SET_COUNT 3

static void drawSetRow(int i) {
  const int y = MENU_TOP + 6 + i * 36;
  bgFill(6, y, SCREEN_W - 12, 34);
  if (i == setSel) tft.fillRoundRect(8, y, SCREEN_W - 16, 34, 8, C_SEL);
  textDraw(20, y + 23, SET_ITEMS[i], C_TEXT, FONT_KO);
  textRight(SCREEN_W - 20, y + 23, ">", C_SUBTEXT, FONT_KO);
}

static void drawSettingsMenu() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  for (int i = 0; i < SET_COUNT; i++) drawSetRow(i);
  textCenter(SCREEN_W / 2, 236, "왼쪽 뒤로   OK 선택", C_FAINT, FONT_KO);
}

static int wgSel = 0;
struct WidgetRow { const char* label; uint8_t bit; uint16_t color; };
static const WidgetRow WROWS[] = {
  {"날씨",        HW_WEATHER, C_TEAL},
  {"다음 일정",   HW_EVENT,   C_ORANGE},
  {"iPhone 배터리", HW_PHONE, C_GREEN},
};
#define WROW_COUNT 3

static void drawToggle(int x, int y, bool on) {
  tft.fillRoundRect(x, y, 44, 24, 12, on ? C_GREEN : C_FAINT);
  tft.fillCircle(on ? x + 32 : x + 12, y + 12, 9, C_WHITE);
}

static void drawWidgetRow(int i) {
  const int y = MENU_TOP + 6 + i * 40;
  bgFill(6, y, SCREEN_W - 12, 38);
  if (i == wgSel) tft.fillRoundRect(8, y, SCREEN_W - 16, 38, 8, C_SEL);
  tft.fillRoundRect(18, y + 11, 16, 16, 4, WROWS[i].color);
  textDraw(44, y + 25, WROWS[i].label, C_TEXT, FONT_KO);
  drawToggle(SCREEN_W - 20 - 44, y + 7, homeWidgets() & WROWS[i].bit);
}

static void drawWidgets() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  for (int i = 0; i < WROW_COUNT; i++) drawWidgetRow(i);
  textCenter(SCREEN_W / 2, 196, "켠 위젯만 홈 화면에 나와요", C_SUBTEXT, FONT_KO);
  textCenter(SCREEN_W / 2, 216, "iPhone 앱의 설정과 같이 바뀌어요", C_FAINT, FONT_KO);
  textCenter(SCREEN_W / 2, 236, "OK 켜기/끄기   왼쪽 뒤로", C_FAINT, FONT_KO);
}

static void moveSettings(int dir) {
  int old = setSel;
  setSel = (setSel + dir + SET_COUNT) % SET_COUNT;
  drawSetRow(old);
  drawSetRow(setSel);
}

static void moveWidgets(int dir) {
  int old = wgSel;
  wgSel = (wgSel + dir + WROW_COUNT) % WROW_COUNT;
  drawWidgetRow(old);
  drawWidgetRow(wgSel);
}


// ---------------------------------------------------------------- Theme picker
static int themeSel = 0;
#define TH_TOP  34
#define TH_ROW  28

static void drawThemeRow(int i) {
  const int y = TH_TOP + i * TH_ROW;
  bgFill(6, y, SCREEN_W - 12, TH_ROW - 2);
  if (i == themeSel) tft.fillRoundRect(8, y, SCREEN_W - 16, TH_ROW - 2, 8, C_SEL);
  for (int r = 0; r < 20; r++) {                                   // swatch: the theme's gradient
    const uint16_t t = themeTop(i), b = themeBottom(i);
    const int tr = (t >> 11) & 31, tg = (t >> 5) & 63, tb = t & 31;
    const int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
    const uint16_t c = (((tr + (br - tr) * r / 19) << 11) | ((tg + (bg - tg) * r / 19) << 5) | (tb + (bb - tb) * r / 19));
    tft.fillRect(18, y + 3 + r, 44, 1, c);
  }
  tft.drawRoundRect(18, y + 3, 44, 20, 4, C_FAINT);
  textDraw(74, y + 19, themeName(i), C_TEXT, FONT_KO);
  if (i == themeIndex()) textRight(SCREEN_W - 22, y + 19, "사용 중", C_GREEN, FONT_KO);
}

static void drawThemeScreen() {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  statusBarDraw(LEFT_CLOCK);
  for (int i = 0; i < themeCount(); i++) drawThemeRow(i);
  textCenter(SCREEN_W / 2, 236, "위아래로 고르기   왼쪽 완료", C_FAINT, FONT_KO);
}

static void moveTheme(int dir) {
  themeSel = (themeSel + dir + themeCount()) % themeCount();
  themeSet(themeSel);                                              // live preview
  drawThemeScreen();
}

// ---------------------------------------------------------------- Navigation
static void goTo(Screen s) {
  setScreen(s);
  switch (s) {
    case SCR_HOME:     drawHome(); break;
    case SCR_MENU:     drawMenu(); break;
    case SCR_SETTINGS: drawSettings(); break;
    case SCR_STUB:     drawStub(); break;
    case SCR_BOOKS:    loadBooks(); break;
    case SCR_READER:   break;                       // entered through openSelectedBook()
    case SCR_NOTIFS:   notifSel = 0; notifTop = 0; drawNotifs(); break;
    case SCR_NOTIF_DETAIL: drawNotifDetail(); break;
    case SCR_CALL:     drawCall(); break;
    case SCR_SETTINGS_MENU: drawSettingsMenu(); break;
    case SCR_WIDGETS:  wgSel = 0; drawWidgets(); break;
    case SCR_THEME:    themeSel = themeIndex(); drawThemeScreen(); break;
    case SCR_VOCAB:    vocabUiEnter(); break;
    case SCR_PET:      petUiEnter(); break;
    case SCR_MUSIC:    musicUiEnter(); break;
    case SCR_REMOTE:   remoteUiEnter(); break;
    case SCR_NAV:      navUiEnter(); break;
  }
}

// Repaint what belongs on the current screen without any side effects
// (used after a banner or an overlay went away).
static void redrawCurrent() {
  switch (screen) {
    case SCR_HOME:     drawHome(); break;
    case SCR_MENU:     drawMenu(); break;
    case SCR_SETTINGS: drawSettings(); break;
    case SCR_STUB:     drawStub(); break;
    case SCR_BOOKS:    drawBooks(); break;
    case SCR_READER:   readerRefresh(); break;
    case SCR_NOTIFS:   drawNotifs(); break;
    case SCR_NOTIF_DETAIL: drawNotifDetail(); break;
    case SCR_CALL:     drawCall(); break;
    case SCR_SETTINGS_MENU: drawSettingsMenu(); break;
    case SCR_WIDGETS:  drawWidgets(); break;
    case SCR_THEME:    drawThemeScreen(); break;
    case SCR_VOCAB:    vocabUiRedraw(); break;
    case SCR_PET:      petUiRedraw(); break;
    case SCR_MUSIC:    musicUiRedraw(); break;
    case SCR_REMOTE:   remoteUiRedraw(); break;
    case SCR_NAV:      navUiRedraw(); break;
  }
}

void uiBegin(bool bondsCleared) {
  bgFill(0, 0, SCREEN_W, SCREEN_H);
  textCenter(SCREEN_W / 2, 112, "NU40 iPod", C_TEXT, FONT_BOLD_BIG);
  char v[24];
  snprintf(v, sizeof(v), "FW %s", FW_VERSION);
  textCenter(SCREEN_W / 2, 140, v, C_SUBTEXT, FONT_KO);
  if (bondsCleared) {
    textCenter(SCREEN_W / 2, 190, "페어링 정보를 지웠어요", C_YELLOW, FONT_KO);
    textCenter(SCREEN_W / 2, 212, "iPhone 블루투스에서도 삭제하세요", C_SUBTEXT, FONT_KO);
    delay(2500);
  } else {
    delay(900);
  }
  goTo(SCR_HOME);
}

void uiBatteryChanged() { batteryDirty = true; }

// The wallpaper changed: repaint what is on screen (the reader keeps its own picture).
void uiRedraw() {
  if (screen == SCR_READER || screen == SCR_CALL) return;
  bannerOn = false;
  redrawCurrent();
}

// Volume from any screen (OK held + knob): a small level bar in the middle of the status bar.
static uint32_t volBarUntil = 0;
static void drawVolOverlay() {
  bgFill(108, 0, 118, STATUS_H);
  const int y = 7;
  tft.fillRect(112, y + 5, 4, 6, C_TEXT);
  tft.fillTriangle(116, y + 5, 116, y + 10, 122, y + 14, C_TEXT);
  tft.fillTriangle(116, y + 5, 122, y + 1, 122, y + 14, C_TEXT);
  tft.fillRoundRect(128, y + 4, 62, 8, 4, C_TRACK);
  const float v = volLevel();
  if (v >= 0) {
    const int fw = (int)(62 * constrain(v, 0.0f, 100.0f) / 100.0f);
    if (fw > 1) tft.fillRoundRect(128, y + 4, max(fw, 8), 8, 4, C_TEXT);
    char n[8];
    snprintf(n, sizeof(n), "%d", (int)(v + 0.5f));
    textDraw(196, y + 14, n, C_TEXT, FONT_KO);
  }
}

void uiVolume(int delta) {
  if (delta == 0 || screen == SCR_CALL) return;
  if (screen == SCR_MUSIC) { musicUiVolume(delta); return; }
  if (screen == SCR_REMOTE) { remoteUiVolume(delta); return; }
  const int n = min(abs(delta), 4);
  for (int i = 0; i < n; i++) volStep(delta > 0 ? +1 : -1);
  if (screen == SCR_READER || bannerOn) return;                  // the reader owns the whole screen
  drawVolOverlay();
  volBarUntil = millis() + 1500;
}

void uiHandle(InputEvent e) {
  if (screen == SCR_CALL) {                          // incoming call overlay
    if (e == EV_OK_LONG) notifyDeclineCall(callEntry.uid);
    leaveCall();
    return;
  }
  if (bannerOn) { dismissBanner(); return; }         // any key just closes the banner

  if (e == EV_OK_LONG) {
    if (screen == SCR_READER) {                      // back to the library list
      readerClose();
      setScreen(SCR_BOOKS);
      drawBooks();
      return;
    }
    if (screen == SCR_NOTIFS || screen == SCR_NOTIF_DETAIL) notifyMarkAllRead();
    if (screen == SCR_THEME) themeCommit();
    if (screen == SCR_VOCAB) vocabUiLeave();
    if (screen == SCR_PET) petUiLeave();
    if (screen == SCR_MUSIC) musicUiLeave();
    if (screen == SCR_NAV) navUiLeave();
    if (screen != SCR_HOME) { goTo(SCR_HOME); return; }
  }

  switch (screen) {
    case SCR_HOME:
      if (e == EV_OK || e == EV_RIGHT || e == EV_DOWN) goTo(SCR_MENU);
      break;

    case SCR_MENU:
      if (e == EV_DOWN)      moveMenu(+1);
      else if (e == EV_UP)   moveMenu(-1);
      else if (e == EV_LEFT) goTo(SCR_HOME);
      else if (e == EV_OK || e == EV_RIGHT) {
        switch (MENU[menuSel].id) {
          case M_NOTIF:    goTo(SCR_NOTIFS); break;
          case M_BOOK:     goTo(SCR_BOOKS); break;
          case M_VOCAB:    goTo(SCR_VOCAB); break;
          case M_PET:      goTo(SCR_PET); break;
          case M_MUSIC:    musicUiSource(false); goTo(SCR_MUSIC); break;
          case M_APPLE:    musicUiSource(true); goTo(SCR_MUSIC); break;
          case M_REMOTE:   goTo(SCR_REMOTE); break;
          case M_MAP:      goTo(SCR_NAV); break;
          case M_SETTINGS: setSel = 0; goTo(SCR_SETTINGS_MENU); break;
          default: stubName = MENU[menuSel].label; goTo(SCR_STUB); break;
        }
      }
      break;

    case SCR_BOOKS:
      if (e == EV_DOWN)      moveBooks(+1);
      else if (e == EV_UP)   moveBooks(-1);
      else if (e == EV_LEFT) goTo(SCR_MENU);
      else if (e == EV_OK || e == EV_RIGHT) openSelectedBook();
      break;

    case SCR_READER:
      readerEvent(e);
      break;

    case SCR_NOTIFS:
      if (e == EV_DOWN)      moveNotifs(+1);
      else if (e == EV_UP)   moveNotifs(-1);
      else if (e == EV_LEFT) { notifyMarkAllRead(); goTo(SCR_MENU); }
      else if ((e == EV_OK || e == EV_RIGHT) && notifyCount() > 0) { setScreen(SCR_NOTIF_DETAIL); drawNotifDetail(); }
      break;

    case SCR_NOTIF_DETAIL:
      if (e == EV_LEFT || e == EV_OK) { setScreen(SCR_NOTIFS); drawNotifs(); }
      break;

    case SCR_SETTINGS_MENU:
      if (e == EV_DOWN)      moveSettings(+1);
      else if (e == EV_UP)   moveSettings(-1);
      else if (e == EV_LEFT) goTo(SCR_MENU);
      else if (e == EV_OK || e == EV_RIGHT) goTo(setSel == 0 ? SCR_SETTINGS : setSel == 1 ? SCR_WIDGETS : SCR_THEME);
      break;

    case SCR_WIDGETS:
      if (e == EV_DOWN)      moveWidgets(+1);
      else if (e == EV_UP)   moveWidgets(-1);
      else if (e == EV_LEFT) goTo(SCR_SETTINGS_MENU);
      else if (e == EV_OK || e == EV_RIGHT) {
        homeSetWidgets(homeWidgets() ^ WROWS[wgSel].bit);
        homeDataTakeChanged();                         // we are the ones who changed it: no extra repaint
        drawWidgetRow(wgSel);
      }
      break;

    case SCR_VOCAB:
      if (vocabUiEvent(e)) goTo(SCR_MENU);
      break;

    case SCR_REMOTE:
      if (remoteUiEvent(e)) goTo(SCR_MENU);
      break;
    case SCR_MUSIC:
      if (musicUiEvent(e)) { musicUiLeave(); goTo(SCR_MENU); }
      break;

    case SCR_PET:
      if (petUiEvent(e)) { petUiLeave(); goTo(SCR_MENU); }
      break;

    case SCR_NAV:
      if (navUiEvent(e)) { navUiLeave(); goTo(SCR_MENU); }
      break;

    case SCR_THEME:
      if (e == EV_DOWN)      moveTheme(+1);
      else if (e == EV_UP)   moveTheme(-1);
      else if (e == EV_LEFT || e == EV_OK) { themeCommit(); goTo(SCR_SETTINGS_MENU); }
      break;

    case SCR_SETTINGS:
      if (e == EV_LEFT || e == EV_OK) goTo(SCR_SETTINGS_MENU);
      break;

    case SCR_STUB:
      if (e == EV_LEFT || e == EV_OK) goTo(SCR_MENU);
      break;

    case SCR_CALL:
      break;
  }
}

// Knob turns (clockwise = positive). Several detents arrive as one number.
void uiEncoder(int delta) {
  if (delta == 0) return;
  if (screen == SCR_CALL) return;
  if (bannerOn) { dismissBanner(); return; }
  switch (screen) {
    case SCR_HOME:    goTo(SCR_MENU); break;
    case SCR_MENU:    moveMenu(delta > 0 ? +1 : -1); break;
    case SCR_BOOKS:   moveBooks(delta > 0 ? +1 : -1); break;
    case SCR_NOTIFS:  moveNotifs(delta > 0 ? +1 : -1); break;
    case SCR_SETTINGS_MENU: moveSettings(delta > 0 ? +1 : -1); break;
    case SCR_WIDGETS: moveWidgets(delta > 0 ? +1 : -1); break;
    case SCR_THEME:   moveTheme(delta > 0 ? +1 : -1); break;
    case SCR_VOCAB:   vocabUiEncoder(delta); break;
    case SCR_PET:     petUiEncoder(delta); break;
    case SCR_MUSIC:   musicUiEncoder(delta); break;
    case SCR_REMOTE:  remoteUiVolume(delta); break;
    case SCR_NAV:     navUiEncoder(delta); break;
    case SCR_READER:  readerEncoder(delta); break;
    default: break;
  }
}

void uiUpdate() {
  // Notification events from the ANCS filter
  NotifEntry ne;
  for (NotifEvent t = notifyNextEvent(ne); t != NE_NONE; t = notifyNextEvent(ne)) {
    switch (t) {
      case NE_NEW:
        if (screen == SCR_MENU) drawMenuRow(0);                       // unread badge
        else if (screen == SCR_NOTIFS) { notifSel = 0; notifTop = 0; drawNotifs(); }
        else if (screen == SCR_HOME) drawHomePill();
        if (!ne.silent) showBanner(ne);
        break;
      case NE_CALL_START:
        enterCall(ne);
        break;
      case NE_CALL_END:
        if (screen == SCR_CALL && ne.uid == callEntry.uid) leaveCall();
        break;
      default: break;
    }
  }
  if (bannerOn && (int32_t)(millis() - bannerUntil) >= 0) dismissBanner();
  if (volBarUntil && (int32_t)(millis() - volBarUntil) >= 0) {   // volume bar done: restore the status bar
    volBarUntil = 0;
    if (screen != SCR_READER && screen != SCR_CALL && !bannerOn) statusBarDraw(screen == SCR_HOME ? LEFT_LINK_TEXT : LEFT_CLOCK);
  }

  if (screen == SCR_CALL) return;
  if (screen == SCR_READER) { readerTick(); return; }   // the reader owns the whole screen
  if (bannerOn) return;                                  // keep the banner on top of everything
  statusBarUpdate();
  if (screen == SCR_VOCAB) vocabUiUpdate();
  if (screen == SCR_PET) petUiUpdate();
  if (screen == SCR_MUSIC) musicUiUpdate();
  if (screen == SCR_REMOTE) remoteUiUpdate();
  if (screen == SCR_NAV) navUiUpdate();
  if (screen == SCR_MENU) {                        // care badge on the pet row
    static bool petBadge = false;
    const bool need = petNeedsCare();
    if (need != petBadge) { petBadge = need; for (int i = 0; i < MENU_COUNT; i++) if (MENU[i].id == M_PET) drawMenuRow(i); }
  }

  switch (screen) {
    case SCR_HOME: {
      int mk = -1;
      if (clockValid()) { ClockTime t; clockNow(t); mk = t.hour * 60 + t.minute; }
      if (mk != homeMinuteShown) drawHomeClock();
      if (notifyUnread() != homeUnreadShown) drawHomePill();
      if (homeDataTakeChanged()) drawHome();
      break;
    }
    case SCR_SETTINGS: {
      static bool linkShown = false;
      bool linked = linkConnected();
      if (batteryDirty || linked != linkShown) {
        linkShown = linked;
        drawSettingsBody();
      }
      break;
    }
    default: break;
  }
}
