// ============================================================================
//  SverTEF MOD extras (DP-666 and other TEF6686 + ESP32 receivers) — see extras.h
//
//  * Sleep timer   : 15…120 min, volume fades out during the last minute,
//                    then the radio goes to standby (deep sleep).
//  * Radio alarm   : removed in 1.6.0 because its wake behaviour was unreliable.
//  * Night mode    : warm yellow palette + dimmed backlight, manual or 22:00-07:00.
//  * Russian clock : 24 h clock and "Вс 25.10" style date in the top bar.
//  * Band spectrum : live bandscope of the current band (FM/OIRT/LW/MW/SW)
//                    with bars / line views and its own settings.
//  * Mod menu      : "Мод v1.2" hub with the pages Extras, Spectrum, Sound &
//                    screen, own theme, Keys, mod information and credits.
//  * Keys          : MODE short/long and the long press of BW, BAND, the
//                    encoder and key 0 can be given other actions.
//  * Quick menu    : long touch or long press of key 0, two pages.
//  * Big clock     : full screen clock (also after N minutes idle).
//  * Key lock, mute, previous station, sound profiles (Pop/Rock/Jazz...).
//  * Own theme     : 8 colours picked from a palette; all menus are drawn in
//                    the colours of the current theme.
//
//  Author of the mod: SverRadio Lesnoy, co-author: Fromkist. This is a modification of the
//  TEF6686_ESP32 firmware, not a firmware of its own.
//  Part of SverTEF MOD, a modification of TEF6686_ESP32 (PE5PVB et al.), GPL-3.0.
// ============================================================================
#include "extras.h"
#include "frequency_input.h"
#include "constants.h"
#include "TEF668X.h"
#include "Tuner_Drv_Lithio.h"
#include "rtc_rx8010.h"
#include <EEPROM.h>
#include <SPIFFS.h>
#include <Wire.h>
#include <ESP32Time.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <sys/time.h>

#define X_BACKLIGHT_PIN 2

// ---------------------------------------------------------------------------
//  Globals living in TEF6686_ESP32.ino / other modules
// ---------------------------------------------------------------------------
extern TFT_eSPI tft;
extern TEF6686 radio;
extern ESP32Time rtc;
extern TFT_eSprite FullLineSprite;
extern TFT_eSprite PSSprite;
extern TFT_eSprite OneBigLineSprite;
extern TFT_eSprite FrequencySprite;          // v1.4: main-screen spectrum

extern bool menu, menuopen, screenmute, screensavertriggered, rtcset, NTPupdated;
extern bool autoDST, leave, store, advancedRDS, afscreen, rdsstatscreen;
extern bool freqkeypadtune, freqBandPicker, fullsearchrds, touchrepeat;
extern bool lwmwstepsize, seek, scandxmode;
extern byte submenu, menuitem, menupage, language, band, ContrastSet, hardwaremodel, CurrentTheme;
extern byte TEF;
extern int menuoption;
extern int8_t VolSet, NTPoffset;
extern unsigned int frequency, frequency_OIRT, frequency_AM, frequency_LW, frequency_MW, frequency_SW;
extern unsigned int LowEdgeSet, HighEdgeSet, LowEdgeOIRTSet, HighEdgeOIRTSet;
extern unsigned int MWLowEdgeSet, MWHighEdgeSet, LWLowEdgeSet, LWHighEdgeSet, SWLowEdgeSet, SWHighEdgeSet;
extern unsigned long tottimer, tuningtimer, screensavertimer;
extern String rds_clockold;

extern int PrimaryColor, PrimaryColorSmooth, SecondaryColor, SecondaryColorSmooth;
extern int FrameColor, GreyoutColor, BackgroundColor, ActiveColor, ActiveColorSmooth;
extern int FreqColor, FreqColorSmooth, SignificantColor, SignificantColorSmooth;
extern int InsignificantColor, InsignificantColorSmooth, StereoColor, StereoColorSmooth;
extern int RDSColor, RDSColorSmooth, RDSDropoutColor, RDSDropoutColorSmooth;
extern int BarSignificantColor, BarInsignificantColor, ModBarSignificantColor, ModBarInsignificantColor;
extern int BWAutoColor, BWAutoColorSmooth, BatteryValueColor, BatteryValueColorSmooth;
extern int WifiColorLow, WifiColorHigh;

void BuildDisplay();
void BuildMenu();
void BuildAdvancedRDS();
void BuildAFScreen();
void BuildRDSStatScreen();
void SelectBand();
void endMenu();
void EdgeBeeper();
void TuneUp();
void TuneDown();
void deepSleep();
void WakeToSleep(bool yes);
void doTheme();
void ShowFreq(int mode);
void Infoboxprint(const char* input);
void showAboutBox();
void doTuneMode();
void doStereoToggle();
void MuteScreen(bool setting);
void openMainMenu();
void doBandToggle();
void BuildBWSelector();
void BWSelectorOpen();
void doTouchEvent(uint16_t x, uint16_t y);
void UpdateFonts(byte mode);
extern int rotary;
extern uint16_t TouchCalData[5];
extern const size_t language_totalnumber;
extern bool invertdisplay;
extern byte displayflip, rotarymode;
void drawBigFrequency(const String &txt, int16_t x, int16_t y, int color, int smoothcolor);
const char* textUI(uint16_t number);
extern bool touch_detect, firstTouchHandled, StereoToggle, usesquelch, autosquelch, BWtune;
extern bool fixedsquelch;
extern byte squelchlevel;
extern bool SQ;
byte SquelchMode();
void SetSquelchMode(byte mode);
int SquelchLevelValue();
void drawIcon(int x, int y, const uint8_t *mask, int w, int h, int color);
extern int OStatusold;
extern mem presets[];
extern byte memorypos, memoryposprevious, tunemode;
extern bool memorystore;                    // v1.4
void ShowTuneMode();
void ShowNum(int val, int color, int colorSmooth);
void DoMemoryPosTune();
void ShowMemoryPos();
void showFreqKeypad();
void OpenFreqInput(int value);
extern int16_t SStatus;
extern int16_t OStatus;
extern uint16_t USN, WAM;
extern byte fmscansens, scanhold;
extern byte showrdserrors, BWset;
extern byte fmdeemphasis, HighCutLevel, HighCutOffset, StereoLevel;
extern byte poweroptions;
static void popupNote(const char* line1, const char* line2, int color, int smooth);
static bool clockValid();
static String localTimeText();
static bool clockSetEdit();
extern byte bandFM;
void StoreFrequency();
void StoreMemoryPos(uint8_t _pos);
void showMenuOpenTouchButtons();
extern int freq_in;
void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize);
String shortLine(String text);
bool isDST(time_t t);

// ---------------------------------------------------------------------------
//  State
// ---------------------------------------------------------------------------
bool spectrumActive = false;
bool nightActive = false;

static byte x_alarmOn, x_alarmHour, x_alarmMin, x_alarmDays, x_alarmBand;
static unsigned int x_alarmFreq;
static byte x_nightMode, x_ruClock, x_nightLevel;
static byte x_clockSync = 0;                 // 1.5.1: 0 RDS and Wi-Fi set the clock, 1 Wi-Fi only, 2 by hand only
static byte x_alarmAutoOff;                // minutes, 0 = never
static byte x_spView, x_spStep, x_spZoom, x_spScale, x_spPeaks, x_spGrid, x_spPause, x_spAudio;
static byte x_amBand = 0, x_swSpan = 0, x_swStep = 0, x_amSpeed = 1, x_amView = 0, x_amScale = 1, x_amAuto = 0;   // AM spectrum
static byte x_amMarks = 2;                  // AM spectrum: compare scans (x_spPeaks is the FM one: 0 off, 1 maxima, 2 colour by change)
static bool spectrumOpenFM();
static bool spectrumOpenAM();
static byte spAMTarget();
static void recentPush(byte b, unsigned int f);
static void recentNamePS();
static void recentOpen();
static void dxhOpen(bool fromMenu = false);  // v1.4.1: DX hunter (1.5: also from its settings page)
static String dxhCountText();
static void dxhStep(unsigned long now);
static void dxhManualSave();
static void keyTestDraw(bool force);
static void keyTestStep(unsigned long now);
static byte spMarks();
static const char* marksName(byte m);
static void marksHint(byte m);
static const char* stereoName(byte s);
static byte x_keys[KEYSLOT_COUNT];          // assigned actions, see KEYSLOT_*
static byte x_sound = 0;                    // sound profile, 0 = the user's own settings
static byte x_uiFont = 0;                   // interface font, 0 = standard
static byte x_stereoIcon = 1;               // stereo indicator: 0 rings, 1 headphones, 2 ST
static byte x_rdsIcon = 0;                  // build 20: RDS indicator: 0 logo, 1 the letters RDS
static byte x_eqBass = 0;                   // build 20: equalizer, low cut step 0..4
static byte x_eqTreble = 4;                 // build 20: equalizer, treble 0..5 = -4..+1
static byte x_memFrom = 0, x_memTo = EE_PRESETS_CNT - 1;   // build 22: memory tools range (0-based)
static bool memKP = false;                  // build 22: keypad open for a memory cell number
static byte x_askName = 1;                  // v1.3.5: name editor after storing a station
static byte x_showName = 1;                 // cell name in the PS field: 0 no, 1 only stations without RDS (1.5), 2 always (v1.4)
static byte x_sqLevel = 20;                 // v1.4: DP-666 manual squelch level, dBuV
static byte x_mainSpec = 0;                 // v1.4: main-screen spectrum: 0 off, 1 on a tap, 2 30 s, 3 1 min, 4 5 min
static byte x_msStep = 0, x_msScale = 1, x_msAudio = 0, x_msColor = 0, x_msGrid = 0, x_msFreqT = 1, x_msLabel = 0, x_msKnob = 0;
// 1.5: DX hunter settings (EEPROM) and the state the settings page needs
static byte x_dxhOn = 1, x_dxhBeep = 0, x_dxhHold = 1, x_dxhMin = 0, x_dxhScan = 0, x_dxhShow = 1;
static byte x_dxhNoRds = 2;                 // 1.5.1: stations without RDS: 0 not logged, 1..3 after 5 / 10 / 20 s
static byte dxhN = 0;
static bool dxhLoaded = false, dxhClearArm = false;
static byte dxhNotify = 1, dxhSort = 0;      // in the journal file: notice of new stations, sorting 0 recent, 1 frequency, 2 signal
static byte dxhNoRdsSec();
static void dxhLoad();
static bool dxhSave();
static void dxhSaveSoon(unsigned long ms);
static void dxhClear();
static const char *dxhSortName();
static void dxhLoadSettings();
static void dxhSaveSettings();
static void dxhDefaultsWrite();
static int msLevelUnits(int lev);
extern byte unit;
static void msStep();
static const char *mainSpecName(byte v);
static void msLoadSettings();
static void msSaveSettings();
static void msDefaultsWrite();
static const char *msColorName();
static void msColorHint();
static int msScaleDb();
static byte x_encSens = 0;                  // encoder: 0 normal, 1 high (half a detent cycle), 2 very high (every transition)
static byte x_keyBeep = 0;                  // v1.3.1: click on actions: 0 off, 1 keys and touch, 2 + knob
static byte x_encAcc = 1;                   // encoder: acceleration on fast turns
extern byte encStepTrans;
extern bool rotaryaccelerate;
#define UIFONT_COUNT 8
static byte x_clockIdle = 5;                // big clock after N minutes without input, 0 = off
static byte x_clockSec = 1;                 // seconds bar on the big clock
static bool x_screenOffByHand = false;      // screen switched off by a key / the quick menu, not by the screensaver
static byte x_custom[8];                    // own theme: palette index per colour role
static bool x_customLoaded = false;

// quick menu (long touch) state, used by several sections
static bool qmActive = false;
static bool qmFromSpectrum = false;
static void qmClose(bool redraw);
static void qmOpen();

// big clock, key lock, mute
static bool bigClockActive = false;
static void bigClockOpen();
static void bigClockClose(bool redraw);
static bool monActive = false;               // build 21: signal monitor
static void monOpen();
static void monClose(bool redraw);
static void monDrawAll();
static void monStep();
// 1.5.5: service screens (free FM frequency, display/touch test, diagnostics)
static void serviceOpen(byte kind);
static void serviceClose(bool redraw, bool tune = false);
static void serviceAction();
static void serviceStep();
static void serviceTouch(uint16_t x, uint16_t y);
static bool serviceActive = false;
static byte serviceKind = 0;
static unsigned int svScanFreq = 0, svBestFreq = 0;
static int16_t svBestLevel = 32767, svCurrentLevel = 0;
static bool svScanning = false, svAudioMuted = false, svWasMuted = false;
static byte svTestPage = 0;
static unsigned long svInfoTick = 0;
static bool memCellEmpty(byte i);
static void quickStoreStation();
static byte memCount();                      // build 22: memory tools
static byte memGaps();
static void memRun(bool sort);
static int memPickCell();
static bool memNameEdit(byte pos);
static String stationDisplayName();          // v1.4: cell names
// v1.4: endMenu() without clearing the RDS (the station did not change)
static bool x_keepRDS = false;
bool extrasEndMenuKeepsRDS() {
  bool k = x_keepRDS;
  x_keepRDS = false;
  return k;
}
static void endMenuKeepRDS() {
  x_keepRDS = true;
  endMenu();
}
static String cellNameRaw(const char *p);
static bool alarmTimeEdit();                 // v1.4: time editors
static bool clockSetEdit();
static String localTimeText();
static bool x_keyLocked = false;
static bool x_userMute = false;

// first setup wizard
#define X_WIZARD_DONE 0x5A
static int x_pinMode = -1, x_pinBand = -1, x_pinBW = -1, x_pinRot = -1;
static void firstSetup(bool afterReset);
static void confirmReset();
void DefaultSettings();

// actions a key can be given (values 0..9 are stored by v1.2, keep their order)
enum { KA_TUNEMODE = 0, KA_MENU, KA_SPECTRUM, KA_SLEEP30, KA_NIGHT, KA_STEREO, KA_SCREENOFF, KA_STANDBY, KA_RDS, KA_NONE,
       KA_QUICK, KA_MUTE, KA_PREV, KA_LOCK, KA_SOUND, KA_THEME, KA_CLOCK, KA_BW, KA_BAND, KA_BRIGHT, KA_RECENT, KA_MONITOR, KA_DXHUNT, KA_STORE, KA_COUNT
     };
#define KA_DEFAULT 0xFE                     // long press of BW / BAND / encoder: original function

// sleep timer
static const byte sleepOptions[] = {0, 15, 30, 45, 60, 90, 120};
static byte sleepSel = 0;                 // value being edited in the popup
static byte sleepActiveMin = 0;           // value the running timer was started with
static bool sleepEdited = false;          // value changed in the open popup
static unsigned long sleepEnd = 0;        // 0 = not running
static int8_t sleepLastVol = 127;

// alarm
static long lastAlarmMinute = -1;
static bool alarmRamp = false;
static unsigned long alarmRampStart = 0;
static int8_t alarmLastVol = 127;
static bool alarmSession = false;
static unsigned long alarmSessionStart = 0;
static unsigned long alarmTotSnap = 0;
static unsigned long noticeUntil = 0;       // short message on the frequency area

// periodic work
static unsigned long x_tick500 = 0;
static unsigned long x_tickNight = 0;
static bool bellDirty = true;
static bool bellShown = false;

// survives deep sleep
#define X_MAGIC 0x52553636UL              // "RU66"
RTC_DATA_ATTR static uint32_t x_magic = 0;
RTC_DATA_ATTR static uint32_t x_alarmTarget = 0;   // UTC epoch of the alarm
RTC_DATA_ATTR static bool x_timeKnown = false;      // clock was valid when going to sleep
static bool x_alarmBoot = false;
static uint32_t x_bootTarget = 0;

// ---------------------------------------------------------------------------
//  Small helpers
// ---------------------------------------------------------------------------
static inline bool RU() {
  return language == LANGUAGE_RUS;
}
#define TR(ru, en) (RU() ? (ru) : (en))

static const char* txtOff() {
  return TR("Выкл.", "Off");
}
static const char* txtOn() {
  return TR("Вкл.", "On");
}

static String two(int v) {
  return (v < 10 ? "0" : "") + String(v);
}

// 1.5.1: may the RDS time (CT) / NTP over Wi-Fi set the clock ("Подводить часы")
bool extrasCtAllowed() {
  return x_clockSync == 0;
}

bool extrasNtpAllowed() {
  return x_clockSync <= 1;
}

static bool clockValid() {
  return (rtcset || NTPupdated || (radio.rds.hasCT && extrasCtAllowed())) && rtc.getYear() >= 2024;
}

// Offset (seconds) between UTC and the local time shown on screen.
// Mirrors the rules used by showCT() in rds.cpp.
static long localOffset(time_t utc) {
  if (radio.rds.hasCT && extrasCtAllowed() && !NTPupdated) return radio.rds.offset;
  long off = (long)NTPoffset * 3600L;
  if (autoDST && isDST(utc + off)) off += 3600;
  return off;
}

static bool dayMatches(int wday) {       // wday: 0 = Sunday
  switch (x_alarmDays) {
    case 1: return wday >= 1 && wday <= 5;  // Mon-Fri
    case 2: return wday == 0 || wday == 6;  // Sat-Sun
    default: return true;
  }
}

// UTC epoch of the next alarm strictly later than now + 30 s
static uint32_t nextAlarmUTC(time_t nowUTC, long off) {
  long long nowL = (long long)nowUTC + off;
  long long midnight = nowL - (((nowL % 86400) + 86400) % 86400);
  for (int d = 0; d < 9; d++) {
    long long cand = midnight + (long long)d * 86400 + x_alarmHour * 3600L + x_alarmMin * 60L;
    if (cand <= nowL + 30) continue;
    int wday = (int)((((cand / 86400) + 4) % 7 + 7) % 7);   // 1970-01-01 was Thursday
    if (!dayMatches(wday)) continue;
    return (uint32_t)(cand - off);
  }
  return 0;
}

static unsigned int bandFrequency(byte b) {
  if (b == band && b > BAND_GAP) return frequency_AM;   // live value of the current AM band
  switch (b) {
    case BAND_FM: return frequency;
    case BAND_OIRT: return frequency_OIRT;
    case BAND_LW: return frequency_LW;
    case BAND_MW: return frequency_MW;
    case BAND_SW: return frequency_SW;
  }
  return 0;
}

static String freqText(byte b, unsigned int f, bool withUnit) {
  String s;
  if (b == BAND_FM || b == BAND_OIRT) {
    s = String(f / 100) + "." + two(f % 100);
    if (withUnit) s += TR(" МГц", " MHz");
  } else {
    s = String(f);
    if (withUnit) s += TR(" кГц", " kHz");
  }
  return s;
}

static String stationText(byte b, unsigned int f) {
  const char* name;
  switch (b) {
    case BAND_FM: name = "FM"; break;
    case BAND_OIRT: name = TR("УКВ", "OIRT"); break;
    case BAND_LW: name = TR("ДВ", "LW"); break;
    case BAND_MW: name = TR("СВ", "MW"); break;
    case BAND_SW: name = TR("КВ", "SW"); break;
    default: return TR("Текущая", "Current");
  }
  return String(name) + " " + freqText(b, f, false);
}

static bool frequencyValidForBand(byte b, unsigned int f) {
  switch (b) {
    case BAND_FM: return f >= LowEdgeSet * 10 && f <= HighEdgeSet * 10;
    case BAND_OIRT: return f >= LowEdgeOIRTSet && f <= HighEdgeOIRTSet;
    case BAND_LW: return f >= LWLowEdgeSet && f <= LWHighEdgeSet;
    case BAND_MW: return f >= MWLowEdgeSet && f <= MWHighEdgeSet;
    case BAND_SW: return f >= SWLowEdgeSet && f <= SWHighEdgeSet;
  }
  return false;
}

static bool alarmStationValid() {
  return frequencyValidForBand(x_alarmBand, x_alarmFreq);
}

static int backlightFull() {
  return map(ContrastSet, 0, 100, 15, 255);
}

// ---------------------------------------------------------------------------
//  Backlight
// ---------------------------------------------------------------------------
void setBacklightPWM(int pwm) {
  if (nightActive && pwm > 0) {
    int p = pwm * x_nightLevel / 100;
    if (p < 6) p = 6;
    pwm = p;
  }
  analogWrite(X_BACKLIGHT_PIN, pwm);
}

// ---------------------------------------------------------------------------
//  Night mode
// ---------------------------------------------------------------------------
// warm yellow / amber on black: no blue light, easy on the eyes at night
#define NR_FULL   0xFE40   // 255,200,0
#define NR_HIGH   0xE540   // 225,170,0
#define NR_MID    0xA3C0   // 165,122,0
#define NR_LOW    0x6A60   // 105,78,0
#define NR_DIM    0x3960   // 62,46,0
#define NR_FAINT  0x18A0   // 30,22,0
#define NR_AMBER  0xFBC0   // 255,120,0 (orange accent for strong signals)

static void uiComputeColors();

void extrasApplyNightPalette() {
  if (!nightActive) {
    uiComputeColors();
    return;
  }
  PrimaryColor = NR_FULL;            PrimaryColorSmooth = NR_FAINT;
  SecondaryColor = NR_MID;           SecondaryColorSmooth = NR_FAINT;
  FrameColor = NR_DIM;
  GreyoutColor = NR_FAINT;
  BackgroundColor = 0x0000;
  ActiveColor = NR_HIGH;             ActiveColorSmooth = NR_FAINT;
  FreqColor = NR_FULL;               FreqColorSmooth = NR_FAINT;
  SignificantColor = NR_AMBER;       SignificantColorSmooth = NR_FAINT;
  InsignificantColor = NR_MID;       InsignificantColorSmooth = NR_FAINT;
  StereoColor = NR_FULL;             StereoColorSmooth = NR_FAINT;
  RDSColor = NR_HIGH;                RDSColorSmooth = NR_FAINT;
  RDSDropoutColor = NR_LOW;          RDSDropoutColorSmooth = NR_FAINT;
  BarSignificantColor = NR_AMBER;    BarInsignificantColor = NR_MID;
  ModBarSignificantColor = NR_AMBER; ModBarInsignificantColor = NR_MID;
  BWAutoColor = NR_LOW;              BWAutoColorSmooth = NR_FAINT;
  BatteryValueColor = NR_MID;        BatteryValueColorSmooth = 0x0000;
  WifiColorLow = NR_LOW;             WifiColorHigh = NR_FULL;
  uiComputeColors();
}

static bool nightWanted() {
  if (x_nightMode == 1) return true;
  if (x_nightMode == 2 && clockValid()) {
    time_t utc = rtc.getEpoch();
    time_t lt = utc + localOffset(utc);
    struct tm tmv;
    localtime_r(&lt, &tmv);
    return tmv.tm_hour >= 22 || tmv.tm_hour < 7;
  }
  return false;
}

static void bigClockDraw(bool full);

static void redrawCurrentScreen() {
  if (spectrumActive) return;           // spectrum redraws itself
  if (bigClockActive) {
    bigClockDraw(true);
  } else if (monActive) {
    monDrawAll();
  } else if (menu) {
    BuildMenu();
  } else if (screenmute) {
    return;
  } else if (advancedRDS) {
    BuildAdvancedRDS();
  } else if (afscreen) {
    BuildAFScreen();
  } else if (rdsstatscreen) {
    BuildRDSStatScreen();
  } else if (!BWtune && !freqkeypadtune && !freqBandPicker) {
    leave = true;
    BuildDisplay();
    SelectBand();
  }
}

// redraw == false: only palette + backlight (the caller redraws)
static void nightEvaluate(bool force, bool redraw) {
  bool want = nightWanted();
  if (want == nightActive && !force) return;
  // automatic switching waits until the user is back on a radio screen
  if (!force && ((menu && !bigClockActive && !monActive) || spectrumActive || BWtune || freqkeypadtune || freqBandPicker || scandxmode)) return;
  nightActive = want;
  doTheme();
  if (!screenmute && !screensavertriggered) setBacklightPWM(backlightFull());
  bellDirty = true;
  if (redraw) redrawCurrentScreen();
}

// ---------------------------------------------------------------------------
//  Colour helpers
// ---------------------------------------------------------------------------
static uint16_t c565(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

static uint8_t luma565(uint16_t c) {
  uint32_t r = ((c >> 11) & 31) * 255 / 31;
  uint32_t g = ((c >> 5) & 63) * 255 / 63;
  uint32_t b = (c & 31) * 255 / 31;
  return (uint8_t)((r * 77 + g * 150 + b * 29) >> 8);
}

// t = 0 gives a, t = 255 gives b
static uint16_t mix565(uint16_t a, uint16_t b, uint8_t t) {
  int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
  int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  int r = ar + (br - ar) * t / 255;
  int g = ag + (bg - ag) * t / 255;
  int bl = ab + (bb - ab) * t / 255;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

// ---------------------------------------------------------------------------
//  Menu graphics in the colours of the current theme
//  (the original firmware pushes fixed blue / white bitmaps)
// ---------------------------------------------------------------------------
static uint16_t ui_pTop, ui_pMid, ui_pBot, ui_hTop, ui_hMid, ui_hBot, ui_border;   // settings page
static uint16_t ui_qTop, ui_qMid, ui_qBot, ui_qBorder;                             // value popup
static uint16_t ui_sTop, ui_sMid, ui_sBot, ui_sBorder;                             // selected line
static uint16_t ui_bTop, ui_bMid, ui_bBot, ui_bBorder;                             // touch button

static int lumaDiff(uint16_t a, uint16_t b) {
  return abs((int)luma565(a) - (int)luma565(b));
}

// v1.4: how far a panel may be tinted towards colour c (k of 255) so that the
// text colours on it stay readable - with the own theme a light frame or
// first colour could make panels as bright as the text on them
static byte fitTint(uint16_t bg, uint16_t c, byte k) {
  while (k > 24 && (lumaDiff(ActiveColor, mix565(bg, c, k)) < 80 || lumaDiff(PrimaryColor, mix565(bg, c, k)) < 60)) k -= 8;
  return k;
}

static void uiComputeColors() {
  uint16_t bg = BackgroundColor, fr = FrameColor, pr = PrimaryColor, ac = ActiveColor;
  byte h = fitTint(bg, fr, 120), p = fitTint(bg, fr, 75), q = fitTint(bg, fr, 105), t = fitTint(bg, pr, 120), b = fitTint(bg, fr, 160);
  ui_hTop = mix565(bg, fr, h);    ui_hMid = mix565(bg, fr, h * 3 / 8);  ui_hBot = mix565(bg, fr, h * 5 / 8);
  ui_pTop = mix565(bg, fr, p);    ui_pMid = mix565(bg, fr, p / 9);      ui_pBot = mix565(bg, fr, p * 7 / 15);
  ui_border = mix565(fr, ac, 60);
  ui_qTop = mix565(bg, fr, q);    ui_qMid = mix565(bg, fr, q * 5 / 21); ui_qBot = mix565(bg, fr, q * 4 / 7);
  ui_qBorder = mix565(fr, pr, 150);
  ui_sTop = mix565(bg, pr, t);    ui_sMid = mix565(bg, pr, t / 2);      ui_sBot = mix565(bg, pr, t * 3 / 4);
  ui_sBorder = pr;
  ui_bTop = mix565(bg, fr, b);    ui_bMid = mix565(bg, fr, b * 17 / 32); ui_bBot = mix565(bg, fr, b * 3 / 4);
  ui_bBorder = mix565(fr, ac, 80);
}

// rounded panel with a vertical gradient: top -> mid (first 55 %) -> bottom.
// ry0 / ry1 limit the drawing to a band of rows (partial redraw, no corners)
static void uiPanelRows(TFT_eSPI &g, int x, int y, int w, int h, uint16_t top, uint16_t mid, uint16_t bot, int ry0, int ry1) {
  static const uint8_t inset[4] = {2, 1, 0, 0};
  int split = h * 11 / 20;
  if (split < 1) split = 1;
  int rest = h - split - 1;
  if (rest < 1) rest = 1;
  int y0 = max(max(y, 0), ry0), y1 = min(min(y + h, (int)g.height()), ry1);
  for (int yy = y0; yy < y1; yy++) {
    int d = yy - y;
    uint16_t c = (d < split) ? mix565(top, mid, (uint8_t)(d * 255 / split))
                 : mix565(mid, bot, (uint8_t)(min(d - split, rest) * 255 / rest));
    int e = min(d, h - 1 - d);
    int in = (e < 4) ? inset[e] : 0;
    g.drawFastHLine(x + in, yy, w - 2 * in, c);
  }
}

static void uiPanel(TFT_eSPI &g, int x, int y, int w, int h, uint16_t top, uint16_t mid, uint16_t bot, uint16_t border, byte thick) {
  uiPanelRows(g, x, y, w, h, top, mid, bot, -32768, 32767);
  g.drawRoundRect(x, y, w, h, 4, border);
  if (thick > 1) g.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 3, border);
}

void uiMenuBg(TFT_eSPI &g, int ox, int oy) {
  g.fillRect(ox, oy, 320, 240, BackgroundColor);
  uiPanel(g, ox + 3, oy + 2, 314, 24, ui_hTop, ui_hMid, ui_hBot, ui_border, 1);
  uiPanel(g, ox + 3, oy + 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, ui_border, 1);
}

void uiPopupBg(TFT_eSPI &g, int ox, int oy) {
  uiPanel(g, ox, oy, 292, 170, ui_qTop, ui_qMid, ui_qBot, ui_qBorder, 2);
}

void uiSelector(TFT_eSPI &g, int x, int y) {
  uiPanel(g, x, y, 304, 19, ui_sTop, ui_sMid, ui_sBot, ui_sBorder, 1);
}

void uiButton(TFT_eSPI &g, int x, int y, int w, int h) {
  g.fillRect(x, y, w, h, ui_pMid);
  uiPanel(g, x, y, w, h, ui_bTop, ui_bMid, ui_bBot, ui_bBorder, 1);
}

// v1.4: the popup of Menu - Display - frequency font shows the title small
// and a sample frequency in the chosen font above the name
const uint8_t* freqFontData();
void extrasFreqFontPreview() {
  uiPanelRows(tft, 13, 30, 292, 170, ui_qTop, ui_qMid, ui_qBot, 34, 116);
  tft.fillRect(13, 34, 2, 82, ui_qBorder);   // the popup border (2 px) on these rows
  tft.fillRect(303, 34, 2, 82, ui_qBorder);
  tftPrint(ACENTER, TR("Шрифт частоты", "Frequency font"), 159, 38, ActiveColor, ActiveColorSmooth, 16);
  tft.loadFont(freqFontData());
  tft.setTextDatum(TC_DATUM);
  tft.setTextColor(FreqColor, ui_qMid, false);
  tft.drawString("101.70", 159, 56);
  tft.unloadFont();
}

int uiOnFrameColor() {
  if (nightActive) return ActiveColor;
  if (luma565(FrameColor) > 140) return 0x0000;
  return luma565(ActiveColor) > 110 ? ActiveColor : 0xFFFF;
}

// ---------------------------------------------------------------------------
//  v1.4: squelch. The original "manual" squelch reads a potentiometer on
//  GPIO35 (PE5PVB board). The DP-666 has none: the pin floats, and the manual
//  squelch (the default) muted the audio at random - the speaker icon lit up
//  now and then. On the DP-666 the manual squelch is a level chosen in the
//  menu (Off, Auto, 5...50 dBuV), off by default. Both: 1 dB hysteresis.
// ---------------------------------------------------------------------------
static const byte sqLevels[] = {5, 10, 15, 20, 25, 30, 40, 50};
static const byte sqModeCount = 104; // Off, On, Auto, fixed -10…89 dBuV and fixed ST

String extrasSquelchText() {
  if (autosquelch) return textUI(86);
  if (!usesquelch) return textUI(30);
#ifndef DEEPELEC_DP_66X
  if (fixedsquelch) {
    if (squelchlevel == 100) return String(textUI(357)) + " ST";
    int value = SquelchLevelValue();
    int shown;
    if (unit == 1) shown = ((value * 100) + 10875) / 1000;
    else if (unit == 2) shown = round((float(value) / 10.0 - 10.0 * log10(75) - 90.0) * 10.0) / 10;
    else shown = value / 10;
    return String(textUI(357)) + " " + String(shown) + " " + unitString[unit];
  }
  return textUI(31);
#else
  return String(x_sqLevel) + TR(" дБмкВ", " dBuV");
#endif
}

void extrasSquelchStep(bool up) {
#ifdef DEEPELEC_DP_66X
  fixedsquelch = false;                     // DP-666 uses its calibrated wheel level instead
  const int n = 2 + sizeof(sqLevels);
  int pos = autosquelch ? 1 : 0;
  if (usesquelch && !autosquelch) {
    pos = 2;
    for (byte k = 0; k < sizeof(sqLevels); k++) if (sqLevels[k] <= x_sqLevel) pos = 2 + k;
  }
  pos = (pos + (up ? 1 : n - 1)) % n;
  usesquelch = pos >= 2;
  autosquelch = pos == 1;
  if (pos >= 2) {
    x_sqLevel = sqLevels[pos - 2];
    EEPROM.writeByte(EE_BYTE_X_SQLEVEL, x_sqLevel);
  }
#else
  SetSquelchMode((SquelchMode() + (up ? 1 : sqModeCount - 1)) % sqModeCount);
#endif
  if (!usesquelch && !autosquelch) {
    radio.setUnMute();
    SQ = false;
  }
  EEPROM.writeByte(EE_BYTE_USESQUELCH, usesquelch);
  EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, autosquelch);
  EEPROM.writeByte(EE_BYTE_FIXEDSQUELCH, fixedsquelch);
  EEPROM.writeByte(EE_BYTE_SQUELCHLEVEL, squelchlevel);
  EEPROM.commit();
}

// level of the manual squelch in 0.1 dBuV (like SStatus)
int extrasManualSquelch() {
#ifdef DEEPELEC_DP_66X
  return x_sqLevel * 10;
#else
  static int avg = -10000;                   // the potentiometer, smoothed
  int v = map(analogRead(35), 0, 4095, -100, 920);
  avg = (avg < -1000) ? v : (avg * 7 + v) / 8;
  return avg;
#endif
}

// ---------------------------------------------------------------------------
//  Own theme (theme 14 "Своя"): 8 colours picked from a palette
// ---------------------------------------------------------------------------
struct XColor {
  const char* ru;
  const char* en;
  uint8_t r, g, b;
};

static const XColor xPalette[] = {
  {"Чёрный", "Black", 0, 0, 0},
  {"Тёмно-синий", "Navy", 0, 12, 40},
  {"Тёмно-зелёный", "Dark green", 0, 30, 14},
  {"Тёмно-красный", "Dark red", 42, 0, 8},
  {"Тёмно-лиловый", "Dark purple", 30, 6, 48},
  {"Тёмно-серый", "Dark grey", 40, 42, 48},
  {"Серый", "Grey", 110, 115, 125},
  {"Светло-серый", "Light grey", 200, 204, 212},
  {"Белый", "White", 255, 255, 255},
  {"Кремовый", "Cream", 250, 240, 215},
  {"Красный", "Red", 255, 50, 50},
  {"Оранжевый", "Orange", 255, 140, 20},
  {"Янтарный", "Amber", 255, 190, 40},
  {"Жёлтый", "Yellow", 255, 240, 60},
  {"Лайм", "Lime", 170, 255, 60},
  {"Зелёный", "Green", 40, 220, 80},
  {"Изумрудный", "Emerald", 0, 200, 140},
  {"Бирюзовый", "Turquoise", 0, 220, 210},
  {"Голубой", "Sky blue", 90, 190, 255},
  {"Синий", "Blue", 40, 90, 255},
  {"Фиолетовый", "Violet", 150, 90, 255},
  {"Пурпурный", "Magenta", 230, 60, 230},
  {"Розовый", "Pink", 255, 110, 170},
  {"Коралловый", "Coral", 255, 120, 90},
  {"Песочный", "Sand", 230, 200, 140},
  {"Коричневый", "Brown", 120, 70, 30},
  {"Бордовый", "Maroon", 110, 15, 35},
  {"Тёмно-бирюзовый", "Teal", 0, 80, 90},
};
#define X_PAL_N ((byte)(sizeof(xPalette) / sizeof(xPalette[0])))

enum { CR_BG = 0, CR_FREQ, CR_PRI, CR_SEC, CR_TEXT, CR_FRAME, CR_RDS, CR_SCALE, CR_COUNT };
//                                       bg freq pri sec text frame rds scale
static const byte xCustomDefaults[CR_COUNT] = {4, 12, 22, 18, 8, 26, 12, 16};
#define THEME_CUSTOM 14
#define THEME_COUNT ((byte)(sizeof(Theme) / sizeof(Theme[0])))

static void customLoad() {
  for (byte k = 0; k < CR_COUNT; k++) {
    x_custom[k] = EEPROM.readByte(EE_BYTE_X_CUSTOM0 + k);
    if (x_custom[k] >= X_PAL_N) x_custom[k] = xCustomDefaults[k];
  }
  x_customLoaded = true;
}

static void customSave() {
  for (byte k = 0; k < CR_COUNT; k++) EEPROM.writeByte(EE_BYTE_X_CUSTOM0 + k, x_custom[k]);
  EEPROM.commit();
}

static uint16_t palColor(byte idx) {
  const XColor &c = xPalette[idx % X_PAL_N];
  return c565(c.r, c.g, c.b);
}

static const char* palName(byte idx) {
  const XColor &c = xPalette[idx % X_PAL_N];
  return TR(c.ru, c.en);
}

// v1.4: a colour too close to the background (it "merged" with it, wish of
// a tester) is moved away from it - lighter on a dark background, darker
// on a light one - until it stands out by at least `need`
static uint16_t standOut(uint16_t c, uint16_t bg, int need) {
  if (lumaDiff(c, bg) >= need) return c;
  uint16_t to = luma565(bg) > 140 ? 0x0000 : 0xFFFF;
  for (int t = 16; t < 256; t += 16) {
    uint16_t m = mix565(c, to, (uint8_t)t);
    if (lumaDiff(m, bg) >= need) return m;
  }
  return to;
}

void extrasCustomTheme() {
  if (!x_customLoaded) customLoad();
  uint16_t bg = palColor(x_custom[CR_BG]);
  uint16_t fq = standOut(palColor(x_custom[CR_FREQ]), bg, 100);
  uint16_t pr = standOut(palColor(x_custom[CR_PRI]), bg, 90);
  uint16_t se = standOut(palColor(x_custom[CR_SEC]), bg, 90);
  uint16_t ac = standOut(palColor(x_custom[CR_TEXT]), bg, 120);
  uint16_t fr = standOut(palColor(x_custom[CR_FRAME]), bg, 36);
  uint16_t rd = standOut(palColor(x_custom[CR_RDS]), bg, 90);
  uint16_t sc = standOut(palColor(x_custom[CR_SCALE]), bg, 70);
  bool light = luma565(bg) > 140;
  // "smooth" colours are the anti-aliasing partners of the text colours
#define SM(c) (light ? bg : mix565(bg, (c), 33))
  uint16_t sig = light ? c565(210, 30, 30) : c565(255, 60, 60);
  uint16_t drop = mix565(bg, rd, 115);
  if (lumaDiff(drop, bg) < 45) drop = mix565(bg, rd, 160);
  PrimaryColor = pr;            PrimaryColorSmooth = SM(pr);
  SecondaryColor = se;          SecondaryColorSmooth = SM(se);
  FrameColor = fr;
  GreyoutColor = mix565(bg, ac, light ? 90 : 61);
  if (lumaDiff(GreyoutColor, bg) < 48) GreyoutColor = mix565(bg, ac, light ? 120 : 90);
  BackgroundColor = bg;
  ActiveColor = ac;             ActiveColorSmooth = SM(ac);
  FreqColor = fq;               FreqColorSmooth = SM(fq);
  SignificantColor = sig;       SignificantColorSmooth = SM(sig);
  InsignificantColor = sc;      InsignificantColorSmooth = SM(sc);
  StereoColor = pr;             StereoColorSmooth = SM(pr);
  RDSColor = rd;                RDSColorSmooth = SM(rd);
  RDSDropoutColor = drop;       RDSDropoutColorSmooth = SM(drop);
  BarSignificantColor = sig;    BarInsignificantColor = sc;
  ModBarSignificantColor = sig; ModBarInsignificantColor = sc;
  BWAutoColor = se;             BWAutoColorSmooth = SM(se);
  // battery voltage: the second colour, unless it is hard to see on this background
  // (it simply vanished with a dark second colour on a dark background)
  uint16_t bat = se;
  if (abs((int)luma565(se) - (int)luma565(bg)) < 80) bat = ac;
  if (abs((int)luma565(bat) - (int)luma565(bg)) < 80) bat = light ? 0x0000 : 0xFFFF;
  BatteryValueColor = bat;      BatteryValueColorSmooth = bg;
  WifiColorLow = pr;            WifiColorHigh = se;
#undef SM
}

// ---------------------------------------------------------------------------
//  Sound profiles (FM). The TEF6686 has no bass / treble control, so the
//  profiles work with what the tuner offers: de-emphasis (treble), the
//  signal dependent high cut (hiss) and stereo / mono.
// ---------------------------------------------------------------------------
#define SOUND_COUNT 6

static const char* soundName(byte s) {
  switch (s) {
    case 1: return TR("Поп", "Pop");
    case 2: return TR("Рок", "Rock");
    case 3: return TR("Джаз", "Jazz");
    case 4: return TR("Классика", "Classic");
    case 5: return TR("Речь", "Speech");
    default: return TR("Обычный", "Normal");
  }
}

static const char* soundHint(byte s) {
  switch (s) {
    case 1: return TR("чисто, все верха, без срезания", "clean, full treble");
    case 2: return TR("ярче всех, звонкие верха", "brightest, crisp treble");
    case 3: return TR("мягко и тепло, меньше верхов", "soft and warm");
    case 4: return TR("естественно, меньше шипения", "natural, less hiss");
    case 5: return TR("моно, мягко, без шипения", "mono, soft, no hiss");
    default: return TR("ваши настройки из меню Звук", "your own audio settings");
  }
}

// ---------------------------------------------------------------------------
//  Equalizer (build 20), FM. The TEF6686 has no tone control in its audio
//  part, so the two bands use the fixed filters of the FM demodulator:
//  "low" = the fixed low cut (FM cmd 58, 60...200 Hz) - bass can only be
//  taken away; "high" = the fixed high cut (FM cmd 56, 12...4 kHz) and, for
//  +1, no de-emphasis (brighter, more hiss). Applied on top of the profile.
// ---------------------------------------------------------------------------
static const uint16_t eqLowHz[] = {0, 60, 100, 150, 200};
static const uint16_t eqHighHz[] = {4000, 6000, 9000, 12000};   // treble -4 .. -1

static int8_t eqTreble() {
  return (int8_t)x_eqTreble - 4;
}

static void eqApply() {
  byte b = x_eqBass % 5;
  devTEF_Set_Cmd(TEF_FM, 58, 7, b ? 1 : 0, b ? eqLowHz[b] : 20);
  int8_t t = eqTreble();
  devTEF_Set_Cmd(TEF_FM, 56, 7, t < 0 ? 1 : 0, t < 0 ? eqHighHz[t + 4] : 10000);
  if (t > 0) radio.setDeemphasis(DEEMPHASIS_NONE);
}

static String eqBassText(byte b) {
  if (b == 0) return TR("0 (без среза)", "0 (flat)");
  return String("-") + String(b) + TR(" (срез ", " (cut ") + String(eqLowHz[b]) + TR(" Гц)", " Hz)");
}

static String eqTrebleText(int8_t t) {
  if (t > 0) return TR("+1 (без де-эмфазиса)", "+1 (no de-emphasis)");
  if (t == 0) return TR("0 (как есть)", "0 (flat)");
  return String(t) + TR(" (срез ", " (cut ") + String(eqHighHz[t + 4] / 1000) + TR(" кГц)", " kHz)");
}

static String eqSummary() {
  int8_t t = eqTreble();
  if (x_eqBass == 0 && t == 0) return TR("выкл.", "off");
  String s = TR("низ ", "low ");
  s += x_eqBass ? String("-") + String(x_eqBass) : String("0");
  s += TR(", верх ", ", high ");
  s += (t > 0 ? "+" : "") + String(t);
  return s;
}

static void soundApply() {
  byte de = fmdeemphasis, hcLev = HighCutLevel, hcOff = HighCutOffset, st = StereoLevel;
  bool mono = !StereoToggle;
  switch (x_sound) {
    case 1: de = DEEMPHASIS_50;   hcOff = 0;                break;   // Pop
    case 2: de = DEEMPHASIS_NONE; hcOff = 30; hcLev = 70;   break;   // Rock
    case 3: de = DEEMPHASIS_75;   hcOff = 40; hcLev = 50;   break;   // Jazz
    case 4: de = DEEMPHASIS_50;   hcOff = 45; hcLev = 60;   break;   // Classic
    case 5: de = DEEMPHASIS_75;   hcOff = 60; hcLev = 30; st = 60; mono = true; break;   // Speech
  }
  radio.setDeemphasis(de);
  radio.setHighCutLevel(hcLev);
  radio.setHighCutOffset(hcOff);
  radio.setStereoLevel(st);
  radio.setMono(mono);
  eqApply();                                 // build 20: equalizer on top of the profile
}

// ---------------------------------------------------------------------------
//  EEPROM
// ---------------------------------------------------------------------------
#define X_BLOCKVER 0x13

// encoder: a step after more than 3 transitions (a full detent cycle) or more than 1 (half)
static void encApply() {
  static const byte trans[] = {3, 1, 0};
  encStepTrans = trans[x_encSens % 3];
  rotaryaccelerate = x_encAcc;
}

// settings added with update 3 (v1.2): written once, older settings are kept
static void blockDefaults() {
  EEPROM.writeByte(EE_BYTE_X_SOUND, 0);
  EEPROM.writeByte(EE_BYTE_X_KEYBWLONG, KA_DEFAULT);
  EEPROM.writeByte(EE_BYTE_X_KEYBANDLONG, KA_DEFAULT);
#ifdef MOD_GENERIC
  EEPROM.writeByte(EE_BYTE_X_KEYROTLONG, KA_QUICK);    // no keypad / touch on many boards: knob long = quick menu
#else
  EEPROM.writeByte(EE_BYTE_X_KEYROTLONG, KA_DEFAULT);
#endif
  EEPROM.writeByte(EE_BYTE_X_KEYZEROLONG, KA_QUICK);
  EEPROM.writeByte(EE_BYTE_X_CLOCKIDLE, 5);
  EEPROM.writeByte(EE_BYTE_X_CLOCKSEC, 1);
  for (byte k = 0; k < CR_COUNT; k++) EEPROM.writeByte(EE_BYTE_X_CUSTOM0 + k, xCustomDefaults[k]);
  EEPROM.writeByte(EE_BYTE_X_SPPAUSE, 0);           // manual refresh: no audio gaps
  EEPROM.writeByte(EE_BYTE_X_BLOCKVER, X_BLOCKVER);
}

// SverTEF MOD 1.5.1: v2.20.12 took the bytes 2300..2435 for its own settings, the
// SverTEF block moved 130 bytes up. First start after the update from 1.5: the
// block is copied to its new place and the new v2.20.12 bytes get their defaults,
// so settings and stations stay. A fresh install or another firmware: only the
// marker is set, DefaultSettings() writes everything right after.
#define X_LAYOUT_MAGIC 0xA5
void extrasMigrateEeprom() {
  if (EEPROM.readByte(EE_BYTE_X_LAYOUT) == X_LAYOUT_MAGIC) return;
  uint16_t ob = EEPROM.readUShort(X_EE_OLD_BUILD);
  if (EEPROM.readByte(EE_BYTE_CHECKBYTE) == EE_CHECKBYTE_VALUE && ob >= 20 && ob <= MOD_BUILD) {   // a SverTEF block of 1.3 .. 1.5
    for (int a = X_EE_OLD_FIRST; a <= X_EE_OLD_LAST; a++) EEPROM.writeByte(a + X_EE_SHIFT, EEPROM.readByte(a));
    EEPROM.writeByte(EE_BYTE_FREQ_KEYPAD, 1);
    EEPROM.writeByte(EE_BYTE_ARS_DISPLAY, 0);
    EEPROM.writeByte(EE_BYTE_NTPOFFSET_MIN, 0);
    for (byte i = 0; i < 30; i++) {          // empty halls of fame of the games
      EEPROM.writeByte(EE_SNAKE_SCORES + i, 0xFF);
      EEPROM.writeByte(EE_TETRIS_SCORES + i, 0xFF);
      EEPROM.writeByte(EE_TEFMAN_SCORES + i, 0xFF);
      EEPROM.writeByte(EE_INVADERS_SCORES + i, 0xFF);
    }
  }
  EEPROM.writeByte(EE_BYTE_X_LAYOUT, X_LAYOUT_MAGIC);
  EEPROM.commit();
}

void extrasDefaults() {
  EEPROM.writeByte(EE_BYTE_X_CLOCKSYNC, 0);       // 1.5.1: RDS and Wi-Fi set the clock
  EEPROM.writeByte(EE_BYTE_X_ALARMON, 0);
  EEPROM.writeByte(EE_BYTE_X_ALARMHOUR, 7);
  EEPROM.writeByte(EE_BYTE_X_ALARMMIN, 0);
  EEPROM.writeByte(EE_BYTE_X_ALARMDAYS, 0);
  EEPROM.writeByte(EE_BYTE_X_ALARMBAND, 0xFF);     // 0xFF = current station
  EEPROM.writeUInt(EE_UINT16_X_ALARMFREQ, 0);
  EEPROM.writeByte(EE_BYTE_X_NIGHTMODE, 0);
  EEPROM.writeByte(EE_BYTE_X_RUCLOCK, 1);
  EEPROM.writeByte(EE_BYTE_X_NIGHTLEVEL, 15);
  EEPROM.writeByte(EE_BYTE_X_ALARMAUTOOFF, 60);
  EEPROM.writeByte(EE_BYTE_X_SPVIEW, 3);           // gradient, like FM-DX Webserver
  EEPROM.writeByte(EE_BYTE_X_SPSTEP, 1);
  EEPROM.writeByte(EE_BYTE_X_SPZOOM, 0);
  EEPROM.writeByte(EE_BYTE_X_SPSCALE, 1);
  EEPROM.writeByte(EE_BYTE_X_SPPEAKS, 2);           // compare with the previous scan
  EEPROM.writeByte(EE_BYTE_X_SPGRID, 1);
  EEPROM.writeByte(EE_BYTE_X_SPPAUSE, 0);           // manual: refresh by button, no audio gaps
  EEPROM.writeByte(EE_BYTE_X_SPAUDIO, 0);
  EEPROM.writeByte(EE_BYTE_X_AMBAND, 0);
  EEPROM.writeByte(EE_BYTE_X_SWSPAN, 0);
  EEPROM.writeByte(EE_BYTE_X_SWSTEP, 0);
  EEPROM.writeByte(EE_BYTE_X_AMSPEED, 1);
  EEPROM.writeByte(EE_BYTE_X_AMVIEW, 3);
  EEPROM.writeByte(EE_BYTE_X_AMSCALE, 1);
  EEPROM.writeByte(EE_BYTE_X_AMAUTO, 0);
  EEPROM.writeByte(EE_BYTE_X_AMMARKS, 2);
  EEPROM.writeByte(EE_BYTE_X_KEYMODESHORT, KA_TUNEMODE);
  EEPROM.writeByte(EE_BYTE_X_KEYMODELONG, KA_MENU);
  blockDefaults();
  EEPROM.writeByte(EE_BYTE_X_UIFONT, 0);
  EEPROM.writeByte(EE_BYTE_X_STEREOICON, 1);
  EEPROM.writeByte(EE_BYTE_X_ENCSENS, 0);
  EEPROM.writeByte(EE_BYTE_X_ENCACC, 1);
  EEPROM.writeByte(EE_BYTE_X_KEYBEEP, 0);
  EEPROM.writeByte(EE_BYTE_X_RECENTN, 0);
  EEPROM.writeByte(EE_BYTE_X_RDSICON, 0);
  EEPROM.writeByte(EE_BYTE_X_EQBASS, 0);
  EEPROM.writeByte(EE_BYTE_X_EQTREBLE, 4);
  EEPROM.writeByte(EE_BYTE_X_MEMFROM, 0);
  EEPROM.writeByte(EE_BYTE_X_MEMTO, EE_PRESETS_CNT - 1);
  EEPROM.writeByte(EE_BYTE_X_ASKNAME, 1);
  EEPROM.writeByte(EE_BYTE_X_KEYDX, KA_DEFAULT);
  EEPROM.writeByte(EE_BYTE_X_KEYENTER, KA_NONE);
  EEPROM.writeByte(EE_BYTE_X_SHOWNAME, 1);
  EEPROM.writeByte(EE_BYTE_X_SQLEVEL, 20);
  EEPROM.writeByte(EE_BYTE_X_MAINSPEC, 0);
  msDefaultsWrite();
  dxhDefaultsWrite();
#ifdef DEEPELEC_DP_66X
  EEPROM.writeByte(EE_BYTE_USESQUELCH, 0);         // v1.4: squelch off (no potentiometer on the DP-666)
  EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, 0);
#endif
  EEPROM.writeByte(EE_BYTE_X_WIZARD, 0);           // after a reset the first setup runs again
  EEPROM.writeUShort(EE_UINT16_X_BUILD, MOD_BUILD);
}

static void saveAlarm() {
  EEPROM.writeByte(EE_BYTE_X_ALARMON, x_alarmOn);
  EEPROM.writeByte(EE_BYTE_X_ALARMHOUR, x_alarmHour);
  EEPROM.writeByte(EE_BYTE_X_ALARMMIN, x_alarmMin);
  EEPROM.writeByte(EE_BYTE_X_ALARMDAYS, x_alarmDays);
  EEPROM.writeByte(EE_BYTE_X_ALARMBAND, x_alarmBand);
  EEPROM.writeUInt(EE_UINT16_X_ALARMFREQ, x_alarmFreq);
  EEPROM.commit();
}

void extrasInit() {
  x_alarmOn = 0;                              // alarm removed: never fire or wake the receiver
  x_alarmHour = EEPROM.readByte(EE_BYTE_X_ALARMHOUR) % 24;
  x_alarmMin = EEPROM.readByte(EE_BYTE_X_ALARMMIN) % 60;
  x_alarmDays = EEPROM.readByte(EE_BYTE_X_ALARMDAYS) % 3;
  x_alarmBand = EEPROM.readByte(EE_BYTE_X_ALARMBAND);
  x_alarmFreq = EEPROM.readUInt(EE_UINT16_X_ALARMFREQ);
  x_nightMode = EEPROM.readByte(EE_BYTE_X_NIGHTMODE) % 3;
  x_ruClock = EEPROM.readByte(EE_BYTE_X_RUCLOCK) ? 1 : 0;
  x_clockSync = EEPROM.readByte(EE_BYTE_X_CLOCKSYNC);
  if (x_clockSync > 2) x_clockSync = 0;       // 1.5.1: a new byte reads 0xFF
  x_nightLevel = EEPROM.readByte(EE_BYTE_X_NIGHTLEVEL);
  if (x_nightLevel < 5 || x_nightLevel > 50 || x_nightLevel % 5) x_nightLevel = 15;
  x_alarmAutoOff = EEPROM.readByte(EE_BYTE_X_ALARMAUTOOFF);
  if (x_alarmAutoOff > 120 || x_alarmAutoOff % 30) x_alarmAutoOff = 60;
  byte savedSpView = EEPROM.readByte(EE_BYTE_X_SPVIEW);
  if (savedSpView == 2) {                       // removed waterfall -> filled view, not bars
    savedSpView = 3;
    EEPROM.writeByte(EE_BYTE_X_SPVIEW, savedSpView);
  }
  x_spView = (savedSpView == 1 || savedSpView == 3) ? savedSpView : 0;
  x_spStep = EEPROM.readByte(EE_BYTE_X_SPSTEP) % 3;
  x_spZoom = EEPROM.readByte(EE_BYTE_X_SPZOOM) % 4;
  x_spScale = EEPROM.readByte(EE_BYTE_X_SPSCALE) % 3;
  x_spPeaks = EEPROM.readByte(EE_BYTE_X_SPPEAKS) % 3;
  x_spGrid = EEPROM.readByte(EE_BYTE_X_SPGRID) ? 1 : 0;
  if (EEPROM.readByte(EE_BYTE_X_BLOCKVER) != X_BLOCKVER) {   // first start after the update
    blockDefaults();
    EEPROM.commit();
  }
  x_spPause = EEPROM.readByte(EE_BYTE_X_SPPAUSE) % 6;
  x_spAudio = EEPROM.readByte(EE_BYTE_X_SPAUDIO) ? 1 : 0;
  x_amBand = EEPROM.readByte(EE_BYTE_X_AMBAND) % 4;
  x_swSpan = EEPROM.readByte(EE_BYTE_X_SWSPAN) % 4;
  x_swStep = EEPROM.readByte(EE_BYTE_X_SWSTEP) % 2;
  x_amSpeed = EEPROM.readByte(EE_BYTE_X_AMSPEED) % 3;
  byte savedAmView = EEPROM.readByte(EE_BYTE_X_AMVIEW);
  if (savedAmView == 2) {
    savedAmView = 3;
    EEPROM.writeByte(EE_BYTE_X_AMVIEW, savedAmView);
  }
  x_amView = (savedAmView == 1 || savedAmView == 3) ? savedAmView : 0;
  x_amScale = EEPROM.readByte(EE_BYTE_X_AMSCALE) % 3;
  x_amAuto = EEPROM.readByte(EE_BYTE_X_AMAUTO) % 4;
  x_amMarks = EEPROM.readByte(EE_BYTE_X_AMMARKS) % 3;
  x_keys[KEYSLOT_MODE_SHORT] = EEPROM.readByte(EE_BYTE_X_KEYMODESHORT);
  x_keys[KEYSLOT_MODE_LONG] = EEPROM.readByte(EE_BYTE_X_KEYMODELONG);
  x_keys[KEYSLOT_BW_LONG] = EEPROM.readByte(EE_BYTE_X_KEYBWLONG);
  x_keys[KEYSLOT_BAND_LONG] = EEPROM.readByte(EE_BYTE_X_KEYBANDLONG);
  x_keys[KEYSLOT_ROT_LONG] = EEPROM.readByte(EE_BYTE_X_KEYROTLONG);
  x_keys[KEYSLOT_ZERO_LONG] = EEPROM.readByte(EE_BYTE_X_KEYZEROLONG);
  if (x_keys[KEYSLOT_MODE_SHORT] >= KA_COUNT) x_keys[KEYSLOT_MODE_SHORT] = KA_TUNEMODE;
  if (x_keys[KEYSLOT_MODE_LONG] >= KA_COUNT) x_keys[KEYSLOT_MODE_LONG] = KA_MENU;
  for (byte s = KEYSLOT_BW_LONG; s <= KEYSLOT_ROT_LONG; s++) if (x_keys[s] >= KA_COUNT) x_keys[s] = KA_DEFAULT;
  if (x_keys[KEYSLOT_ZERO_LONG] >= KA_COUNT) x_keys[KEYSLOT_ZERO_LONG] = KA_QUICK;
  x_keys[KEYSLOT_DX] = EEPROM.readByte(EE_BYTE_X_KEYDX);
  if (x_keys[KEYSLOT_DX] >= KA_COUNT && x_keys[KEYSLOT_DX] != KA_DEFAULT) x_keys[KEYSLOT_DX] = KA_DEFAULT;
  x_keys[KEYSLOT_ENTER] = EEPROM.readByte(EE_BYTE_X_KEYENTER);
  if (x_keys[KEYSLOT_ENTER] >= KA_COUNT) x_keys[KEYSLOT_ENTER] = KA_NONE;
  // KA_MONITOR keeps its old numeric value for EEPROM compatibility, but the
  // removed screen must not remain on a previously assigned key.
  for (byte s = 0; s < KEYSLOT_COUNT; s++) if (x_keys[s] == KA_MONITOR) x_keys[s] = KA_NONE;
  if (x_keys[KEYSLOT_MODE_SHORT] != KA_MENU && x_keys[KEYSLOT_MODE_LONG] != KA_MENU) x_keys[KEYSLOT_MODE_LONG] = KA_MENU;
  x_sound = EEPROM.readByte(EE_BYTE_X_SOUND) % SOUND_COUNT;
  if (CurrentTheme >= THEME_COUNT) CurrentTheme = 0;
  x_clockIdle = EEPROM.readByte(EE_BYTE_X_CLOCKIDLE);
  if (x_clockIdle != 0 && x_clockIdle != 1 && x_clockIdle != 3 && x_clockIdle != 5 && x_clockIdle != 10 && x_clockIdle != 30) x_clockIdle = 5;
  x_clockSec = EEPROM.readByte(EE_BYTE_X_CLOCKSEC) ? 1 : 0;
  customLoad();
  x_uiFont = EEPROM.readByte(EE_BYTE_X_UIFONT) % UIFONT_COUNT;
  uiSelectFont(x_uiFont);
  x_stereoIcon = EEPROM.readByte(EE_BYTE_X_STEREOICON) % 3;
  x_rdsIcon = EEPROM.readByte(EE_BYTE_X_RDSICON) % 2;
  x_eqBass = EEPROM.readByte(EE_BYTE_X_EQBASS) % 5;
  x_eqTreble = EEPROM.readByte(EE_BYTE_X_EQTREBLE);
  if (x_eqTreble > 5) x_eqTreble = 4;
  x_memFrom = EEPROM.readByte(EE_BYTE_X_MEMFROM);
  x_memTo = EEPROM.readByte(EE_BYTE_X_MEMTO);
  if (x_memTo >= EE_PRESETS_CNT) x_memTo = EE_PRESETS_CNT - 1;
  if (x_memFrom > x_memTo) x_memFrom = 0;
  x_askName = EEPROM.readByte(EE_BYTE_X_ASKNAME) == 1 ? 1 : 0;
  { byte v = EEPROM.readByte(EE_BYTE_X_SHOWNAME); x_showName = (v <= 2) ? v : 1; }   // 1.5: "1" (was: always) = without RDS
  x_mainSpec = EEPROM.readByte(EE_BYTE_X_MAINSPEC);
  dxhLoadSettings();                         // 1.5: DX hunter
  if (x_mainSpec > 4) x_mainSpec = 0;
  msLoadSettings();
  x_sqLevel = EEPROM.readByte(EE_BYTE_X_SQLEVEL);
  if (x_sqLevel > 60) x_sqLevel = 20;
  x_encSens = EEPROM.readByte(EE_BYTE_X_ENCSENS) % 3;
  x_keyBeep = EEPROM.readByte(EE_BYTE_X_KEYBEEP) % 3;
  x_encAcc = EEPROM.readByte(EE_BYTE_X_ENCACC) ? 1 : 0;
  encApply();
  nightActive = (x_nightMode == 1);       // auto mode is evaluated once the clock is known
}

// ---------------------------------------------------------------------------
//  Deep sleep / wake-up for the alarm
// ---------------------------------------------------------------------------
// v1.4: standby woke up again at once on some radios. The base firmware wakes
// when line A of the encoder (GPIO34) is LOW - but many encoders rest with A
// low on every other detent, and then the level is already there when the
// ESP32 goes to sleep. Now the keys are let go first, and the radio wakes when
// A changes from the level it has now: on a turn of the knob, as intended.
static void standbyWakeOnKnob() {
  pinMode(34, INPUT);
  int lvl = digitalRead(34);
  esp_sleep_enable_ext0_wakeup(GPIO_NUM_34, lvl == LOW ? 1 : 0);
}

void extrasStandbyWake() {
  unsigned long t0 = millis();
  while (x_pinBand >= 0 && (digitalRead(x_pinBand) == LOW || digitalRead(x_pinMode) == LOW || digitalRead(x_pinBW) == LOW || digitalRead(x_pinRot) == LOW) && millis() - t0 < 3000) delay(10);
  delay(80);                                 // the knob settles after a last click
  standbyWakeOnKnob();
}

static void armTimer(long seconds) {
  if (seconds < 1) seconds = 1;
  if (seconds > 1800) seconds = 1800;     // wake every 30 min to re-sync with the RTC chip
  esp_sleep_enable_timer_wakeup((uint64_t)seconds * 1000000ULL);
}

void extrasPrepareDeepSleep() {
  x_magic = 0;
  sleepEnd = 0;
  x_timeKnown = false;
  x_alarmOn = 0;
  // No periodic RTC re-sync and no alarm timer: the receiver stays asleep
  // until the knob wake configured by extrasStandbyWake().
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_TIMER);
}

void extrasEarlyBoot() {
  // Alarm wake was removed in 1.6.0; normal setup always runs.
}

// ---------------------------------------------------------------------------
//  Alarm
// ---------------------------------------------------------------------------
// short message drawn over the frequency area of the radio screen
static void showNotice(const String &title, const String &sub, unsigned long ms) {
  if (screenmute || menu || advancedRDS || afscreen || rdsstatscreen) return;
  tft.fillRoundRect(42, 42, 236, 54, 6, BackgroundColor);
  tft.drawRoundRect(42, 42, 236, 54, 6, PrimaryColor);
  tftPrint(ACENTER, title, 160, 46, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, sub, 160, 76, ActiveColor, ActiveColorSmooth, 16);
  noticeUntil = millis() + ms;
  if (noticeUntil == 0) noticeUntil = 1;
}

static void showAlarmNotice() {
  showNotice(TR("БУДИЛЬНИК", "ALARM"), two(x_alarmHour) + ":" + two(x_alarmMin) + "  " + stationText(band, bandFrequency(band)), 8000);
}

static void alarmFire() {
  sleepEnd = 0;
  x_keyLocked = false;
  x_userMute = false;
  if (qmActive) qmClose(false);
  if (spectrumActive) spectrumExit();
  if (bigClockActive) bigClockClose(false);
  if (monActive) monClose(false);
  if (menu) endMenu();
  if (screensavertriggered || screenmute) WakeToSleep(false);

  if (x_alarmBand != 0xFF && alarmStationValid()) {
    switch (x_alarmBand) {
      case BAND_FM: frequency = x_alarmFreq; break;
      case BAND_OIRT: frequency_OIRT = x_alarmFreq; break;
      case BAND_LW: frequency_LW = x_alarmFreq; break;
      case BAND_MW: frequency_MW = x_alarmFreq; break;
      case BAND_SW: frequency_SW = x_alarmFreq; break;
    }
    band = x_alarmBand;
  }

  radio.setVolume(VolSet - 30);
  alarmLastVol = VolSet - 30;
  leave = false;
  BuildDisplay();
  SelectBand();
  radio.setUnMute();
  radio.tone(120, -5, 1500);
  delay(120);
  radio.tone(120, -5, 1500);

  store = true;
  tuningtimer = millis();
  screensavertimer = millis();
  alarmRamp = true;
  alarmRampStart = millis();
  alarmSession = true;
  alarmSessionStart = millis();
  alarmTotSnap = tottimer;
  bellDirty = true;
  showAlarmNotice();
}

static void alarmCheck() {
  if (!x_alarmOn || !clockValid()) return;
  time_t utc = rtc.getEpoch();
  long long lt = (long long)utc + localOffset(utc);
  long minuteKey = (long)(lt / 60);
  if (minuteKey == lastAlarmMinute) return;
  int h = (int)((lt / 3600) % 24);
  int m = (int)((lt / 60) % 60);
  int wday = (int)(((lt / 86400) + 4) % 7);
  if (h == x_alarmHour && m == x_alarmMin && dayMatches(wday)) {
    lastAlarmMinute = minuteKey;
    alarmFire();
  }
}

void extrasUserActivity() {
  tottimer = millis();
  extrasClick(false);                        // keypad and touch
}

// v1.3.1: optional click on every action (Mod > Sound & screen > Key click).
// The tuner's tone generator; radio.tone() is not used as it unmutes the audio.
void extrasClick(bool knob) {
  if (x_keyBeep == 0 || (knob && x_keyBeep < 2)) return;
  devTEF_Radio_Set_Wavegen(1, -12, knob ? 3000 : 2200);
  delay(knob ? 6 : 14);
  devTEF_Radio_Set_Wavegen(0, 0, 0);
}

void extrasAfterSetup(int pinMode, int pinBand, int pinBW, int pinRot) {
  x_pinMode = pinMode;
  x_pinBand = pinBand;
  x_pinBW = pinBW;
  x_pinRot = pinRot;
  // Radios without the RX8010 chip: the ESP32 keeps counting time in deep sleep
  if (!rtcset && x_timeKnown && rtc.getYear() >= 2024) rtcset = true;
  x_timeKnown = false;

  // first start after flashing / after a reset: guided first setup
  if (!x_alarmBoot && EEPROM.readByte(EE_BYTE_X_WIZARD) != X_WIZARD_DONE) {
    byte lang = language;
    firstSetup(true);
    if (language != lang) UpdateFonts(0);
    leave = true;
    BuildDisplay();
    SelectBand();
  }

  if (x_sound) soundApply(); else eqApply();   // sound profile / equalizer on top of the settings applied in setup()
  nightEvaluate(false, true);
  if (x_alarmBoot) {
    x_alarmBoot = false;
    // the alarm minute is consumed here, so it does not fire a second time
    lastAlarmMinute = (long)(((long long)x_bootTarget + localOffset(x_bootTarget)) / 60);
    alarmFire();
  }
}

// ---------------------------------------------------------------------------
//  Clock strings (called from showCT)
// ---------------------------------------------------------------------------
static int sleepMinutesLeft() {
  if (!sleepEnd) return 0;
  long rem = (long)(sleepEnd - millis());
  if (rem < 0) rem = 0;
  return (int)((rem + 59999) / 60000);
}

void extrasClockStrings(time_t t, bool timeValid, String &clockStr, String &dateStr) {
  if (x_ruClock && timeValid) {
    struct tm tmv;
    localtime_r(&t, &tmv);
    static const char* const wdRU[7] = {"Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"};
    static const char* const wdEN[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    clockStr = two(tmv.tm_hour) + ":" + two(tmv.tm_min);
    dateStr = String(RU() ? wdRU[tmv.tm_wday % 7] : wdEN[tmv.tm_wday % 7]) + " " + two(tmv.tm_mday) + "." + two(tmv.tm_mon + 1);
  }
  if (sleepEnd) {
    int left = sleepMinutesLeft();
    if (!timeValid) clockStr = "--:--";
    dateStr = String(TR("Сон ", "Off ")) + String(left) + (left < 100 ? TR("м", "m") : "");
  }
}

bool extrasForceClockArea() {
  return sleepEnd != 0;
}

// ---------------------------------------------------------------------------
//  Bell icon next to the clock when the alarm is armed
// ---------------------------------------------------------------------------
static const uint8_t bellIcon[] PROGMEM = {0x18, 0x3C, 0x7E, 0x7E, 0x7E, 0xFF, 0x00, 0x18};
static const uint8_t lockIcon[] PROGMEM = {0x3C, 0x42, 0x42, 0xFF, 0xE7, 0xE7, 0xFF, 0xFF};
static const uint8_t muteIcon[] PROGMEM = {0x10, 0x30, 0xF5, 0xF2, 0xF2, 0xF5, 0x30, 0x10};

void extrasOnBuildScreen() {
  bellDirty = true;
  bellShown = false;
  OStatusold = 1000;                         // build 22: the offset indicator is drawn again on a new screen
}

static void drawBell() {
  if (menu || screenmute || spectrumActive || afscreen || rdsstatscreen || BWtune || freqkeypadtune || freqBandPicker) return;
  if (!bellDirty) return;
  bellDirty = false;
  // one small status icon next to the clock: lock > mute > alarm bell
  const uint8_t *icon = x_keyLocked ? lockIcon : (x_userMute ? muteIcon : nullptr);
  if (icon) {
    tft.fillRect(107, 4, 8, 8, BackgroundColor);
    tft.drawBitmap(107, 4, icon, 8, 8, (icon == bellIcon) ? PrimaryColor : SignificantColor);
    bellShown = true;
  } else if (bellShown) {
    tft.fillRect(107, 4, 8, 8, BackgroundColor);
    bellShown = false;
  }
}

// ---------------------------------------------------------------------------
//  Main periodic work
// ---------------------------------------------------------------------------
static void spectrumStep();
static bool spSweepingNow();
static void bigClockStep();
static void prevTrack();
static bool onRadioScreen();
static bool idleClockAllowed();

void extrasLoop() {
  unsigned long now = millis();

  if (spectrumActive && !qmActive && !freqkeypadtune && !freqBandPicker) spectrumStep();
  if (bigClockActive && !qmActive) bigClockStep();
  if (monActive && !qmActive) monStep();
  msStep();                                  // v1.4: spectrum on the main screen
  dxhStep(now);                              // v1.4.1: DX hunter journal
  keyTestStep(now);                          // 1.5.1: keypad test in Keys -> DX key
  serviceStep();                             // 1.5.5: live diagnostics and touch test
  if (!freqkeypadtune) memKP = false;        // build 22: the cell keypad was left some other way

  // alarm volume ramp: VolSet-30 dB -> VolSet in 60 s
  if (alarmRamp) {
    unsigned long el = now - alarmRampStart;
    int8_t v;
    if (el >= 60000) {
      v = VolSet;
      alarmRamp = false;
    } else {
      v = VolSet - 30 + (int)(30L * (long)el / 60000L);
    }
    if (v != alarmLastVol && !x_userMute) {
      radio.setVolume(v);
      alarmLastVol = v;
    }
  }

  // remove the notice from the frequency area
  if (noticeUntil && (long)(now - noticeUntil) >= 0) {
    noticeUntil = 0;
    if (!menu && !screenmute && !advancedRDS && !afscreen && !rdsstatscreen && !BWtune && !freqkeypadtune && !freqBandPicker) {
      leave = true;
      BuildDisplay();
      SelectBand();
    }
  }

  // sleep timer with fade-out during the last minute
  if (sleepEnd) {
    long rem = (long)(sleepEnd - now);
    if (rem <= 0) {
      sleepEnd = 0;
      sleepLastVol = 127;
      deepSleep();                           // does not return
    } else if (rem < 60000) {
      int8_t v = VolSet - (int)(40L * (60000L - rem) / 60000L);
      if (v != sleepLastVol && !x_userMute) {
        radio.setVolume(v);
        sleepLastVol = v;
      }
    }
  }

  // after an alarm: back to standby when nobody touched the radio (auto-off time)
  if (alarmSession) {
    if (tottimer != alarmTotSnap || x_alarmAutoOff == 0) {
      alarmSession = false;
    } else if (now - alarmSessionStart > (unsigned long)x_alarmAutoOff * 60000UL) {
      alarmSession = false;
      deepSleep();
    }
  }

  if (now - x_tick500 >= 500) {
    x_tick500 = now;
    drawBell();
    prevTrack();
    if (!screensavertriggered) x_screenOffByHand = false;
    // big clock after N minutes without any input
    if (x_clockIdle && !bigClockActive && idleClockAllowed() && !alarmSession &&
        now - tottimer >= (unsigned long)x_clockIdle * 60000UL) bigClockOpen();
  }

  if (x_nightMode == 2 && now - x_tickNight >= 30000) {
    x_tickNight = now;
    nightEvaluate(false, true);
  }
}

// ---------------------------------------------------------------------------
//  Mod menu
//  Main menu -> "Мод v1.3" (MODHUB) -> "Фишки" (EXTRAS), "Звук и экран"
//  (SOUNDVIEW), "Своя тема" (THEMEEDIT), "Клавиши" (KEYS), "Информация о
//  моде", "Авторы основы", "Открыть спектр". MODE in a sub page returns to
//  the hub. Since v1.3 "Спектр FM" (SPECTRUMSET) is item 9 of the main menu
//  and item 8 is "Сканер и автопамять" (SCANHUB -> DXMODE / AUTOMEM).
// ---------------------------------------------------------------------------
enum { HUB_EXTRAS = 0, HUB_SOUND, HUB_EQ, HUB_THEME, HUB_KEYS, HUB_WIZARD, HUB_INFO, HUB_SERVICE, HUB_RESET, HUB_MONITOR = 99 };
enum { EQ_BASS = 0, EQ_TREBLE, EQ_RESET };
enum { XI_SLEEP = 0, XI_NIGHT, XI_NIGHTLEVEL, XI_RUCLOCK, XI_SETCLOCK };
enum { CK_SET = 0, CK_SYNC, CK_NOW, CK_CLOCKIDLE, CK_CLOCKSEC, CK_CLOCK };
enum { SI_OPEN = 0, SI_VIEW, SI_STEP, SI_ZOOM, SI_SCALE, SI_PEAKS, SI_GRID, SI_PAUSE, SI_AUDIO, SI_RESET };
enum { VI_SOUND = 0, VI_THEME, VI_FONT, VI_STEREO, VI_RDSICON, VI_BEEP, VI_ENCSENS, VI_ENCACC, VI_LOCK };
enum { TI_USE = 0, TI_FIRSTCOLOR, TI_LASTCOLOR = TI_FIRSTCOLOR + CR_COUNT - 1, TI_RESET };
enum { SH_DX = 0, SH_AUTOMEM, SH_MEM, SH_DXH };
// 1.5: DX hunter page. 1.5.1: "Станции без RDS" took the place of the sorting (it is
// in the journal itself, second row from the bottom)
enum { DH_ON = 0, DH_NOTIFY, DH_BEEP, DH_HOLD, DH_MIN, DH_SCAN, DH_SHOW, DH_NORDS, DH_OPEN, DH_CLEAR };
enum { MI_RENAME = 0, MI_ASKNAME, MI_SHOWNAME, MI_SORT, MI_PACK, MI_FROM, MI_TO };
enum { SPH_FM = 0, SPH_AM, SPH_MAIN };
enum { MS_MODE = 0, MS_STEP, MS_SCALE, MS_AUDIO, MS_COLOR, MS_GRID, MS_FREQT, MS_LABEL, MS_KNOB, MS_RESET };
enum { AI_OPEN = 0, AI_BAND, AI_SWSPAN, AI_SWSTEP, AI_SPEED, AI_VIEW, AI_SCALE, AI_MARKS, AI_AUTO, AI_RESET };
enum { KI_MODESHORT = 0, KI_MODELONG, KI_BWLONG, KI_BANDLONG, KI_ROTLONG, KI_ZEROLONG, KI_DX, KI_ENTER, KI_RESET };   // KI_x == KEYSLOT_x up to KI_ENTER
enum { SV_INFO = 0, SV_ABOUT, SV_FREE = 98, SV_TEST = 99 };

static const byte autoOffOptions[] = {0, 30, 60, 90, 120};
static const byte clockIdleOptions[] = {0, 1, 3, 5, 10, 30};
static const byte spPauseOrder[] = {0, 1, 5, 2, 3, 4};       // off, always, 1 s, 10 s, 30 s, 60 s
static byte themeBeforeCustom = 0;

static byte curItem() {
  int i = (menuoption - ITEM1) / ITEM_GAP;
  if (i < 0) i = 0;
  if (i > 9) i = 9;
  return (byte)i;
}

bool extrasIsModPage(byte p) {
  return p == EXTRAS || p == MODHUB || p == SPECTRUMSET || p == KEYS || p == SOUNDVIEW || p == THEMEEDIT || p == SCANHUB || p == SPECHUB || p == SPECTRUMAM || p == EQPAGE || p == MEMPAGE || p == MAINSPEC || p == DXHPAGE || p == CLOCKPAGE || p == SERVICE;
}

static bool backTo(byte page, byte idx) {
  menupage = page;
  menuitem = idx;
  menuoption = ITEM1 + idx * ITEM_GAP;
  submenu = (page != INDEX);
  return true;
}

bool extrasMenuBack() {
  byte idx;
  switch (menupage) {
    case SPECHUB: return backTo(INDEX, 8);           // main menu item 9
    case SPECTRUMSET: return backTo(SPECHUB, SPH_FM);
    case SPECTRUMAM: return backTo(SPECHUB, SPH_AM);
    case MAINSPEC: return backTo(SPECHUB, SPH_MAIN);
    case SCANHUB: return backTo(INDEX, 7);           // main menu item 8
    case DXMODE: return backTo(SCANHUB, SH_DX);
    case AUTOMEM: return backTo(SCANHUB, SH_AUTOMEM);
    case MEMPAGE: return backTo(SCANHUB, SH_MEM);
    case DXHPAGE: return backTo(SCANHUB, SH_DXH);
    case EXTRAS: idx = HUB_EXTRAS; break;
    case SOUNDVIEW: idx = HUB_SOUND; break;
    case THEMEEDIT: idx = HUB_THEME; break;
    case KEYS: idx = HUB_KEYS; break;
    case EQPAGE: idx = HUB_EQ; break;
    case CLOCKPAGE: return backTo(EXTRAS, XI_SETCLOCK);
    case SERVICE: return backTo(MODHUB, HUB_SERVICE);
    default: return false;
  }
  menupage = MODHUB;
  menuitem = idx;
  menuoption = ITEM1 + idx * ITEM_GAP;
  submenu = 1;
  return true;
}

static void goPage(byte page) {
  menuopen = false;
  menupage = page;
  menuoption = ITEM1;
  menuitem = 0;
  submenu = 1;
  BuildMenu();
}

const char* extrasIndexLabel() {
  return MOD_NAME " " MOD_VERSION;
}

const char* extrasIndexScanLabel() {
  return TR("Сканер и автопамять", "Scanner & auto memory");
}

const char* extrasIndexSpectrumLabel() {
  return TR("Спектр FM и AM", "FM & AM spectrum");
}

static const char* fontName(byte f) {
  switch (f) {
    case 1: return "PT Sans";
    case 2: return "Roboto";
    case 3: return "Oswald";                 // build 21
    case 4: return "Sofia Sans";
    case 5: return "Fira Sans";
    case 6: return "Tektur";
    case 7: return "Alumni Sans";
    default: return TR("Стандартный", "Standard");
  }
}

const char* extrasPageHeader() {
  switch (menupage) {
    case SCANHUB: return TR("СКАНЕР И ПАМЯТЬ", "SCANNER & MEMORY");
    case SPECHUB: return TR("СПЕКТР", "SPECTRUM");
    case SPECTRUMAM: return TR("СПЕКТР AM", "AM SPECTRUM");
    case EXTRAS: return TR("ДОПОЛНИТЕЛЬНЫЕ ОПЦИИ", "MORE OPTIONS");
    case EQPAGE: return TR("ЭКВАЛАЙЗЕР", "EQUALIZER");
    case MEMPAGE: return TR("ПАМЯТЬ СТАНЦИЙ", "STATION MEMORY");
    case MAINSPEC: return TR("СПЕКТР НА ГЛАВНОМ", "MAIN-SCREEN SPECTRUM");
    case DXHPAGE: return TR("DX-ОХОТНИК", "DX HUNTER");
    case CLOCKPAGE: return TR("НАСТРОЙКИ ЧАСОВ", "CLOCK SETTINGS");
    case SERVICE: return TR("СИСТЕМА И АВТОРЫ", "SYSTEM & CREDITS");
    case SPECTRUMSET: return TR("СПЕКТР FM", "SPECTRUM");
    case SOUNDVIEW: return TR("ЗВУК И ЭКРАН", "SOUND & SCREEN");
    case THEMEEDIT: return TR("СВОЯ ТЕМА", "OWN THEME");
    case KEYS: return TR("КЛАВИШИ", "KEYS");
    default: return MOD_NAME " " MOD_VERSION;
  }
}

static const char* bandName(byte b) {
  switch (b) {
    case BAND_OIRT: return TR("УКВ", "OIRT");
    case BAND_LW: return TR("ДВ", "LW");
    case BAND_MW: return TR("СВ", "MW");
    case BAND_SW: return TR("КВ", "SW");
    default: return "FM";
  }
}

static const char* keyActionName(byte a) {
  switch (a) {
    case KA_TUNEMODE: return TR("Режим настройки", "Tune mode");
    case KA_MENU: return TR("Меню", "Menu");
    case KA_SPECTRUM: return TR("Спектр", "Spectrum");
    case KA_SLEEP30: return TR("Таймер сна 30 мин", "Sleep timer 30 min");
    case KA_NIGHT: return TR("Ночной режим", "Night mode");
    case KA_STEREO: return TR("Стерео / моно", "Stereo / mono");
    case KA_SCREENOFF: return TR("Погасить экран", "Screen off");
    case KA_STANDBY: return TR("Режим ожидания", "Standby");
    case KA_RDS: return TR("Расширенный RDS", "Advanced RDS");
    case KA_QUICK: return TR("Быстрое меню", "Quick menu");
    case KA_MUTE: return TR("Без звука", "Mute");
    case KA_PREV: return TR("Предыдущая станция", "Previous station");
    case KA_LOCK: return TR("Блокировка кнопок", "Key lock");
    case KA_SOUND: return TR("Звуковой режим", "Sound profile");
    case KA_THEME: return TR("Следующая тема", "Next theme");
    case KA_CLOCK: return TR("Большие часы", "Big clock");
    case KA_BW: return TR("Выбор полосы", "Bandwidth");
    case KA_BAND: return TR("Смена диапазона", "Next band");
    case KA_BRIGHT: return TR("Яркость", "Brightness");
    case KA_RECENT: return TR("Недавние станции", "Recent stations");
    case KA_MONITOR: return TR("Ничего", "Nothing"); // old EEPROM value, migrated to KA_NONE
    case KA_DXHUNT: return TR("DX-охотник", "DX hunter");
    case KA_STORE: return TR("Быстро в память", "Quick memory store");
    case KA_DEFAULT: return TR("Стандартно", "Default");
    default: return TR("Ничего", "Nothing");
  }
}

static const char* colorRoleName(byte r) {
  switch (r) {
    case CR_BG: return TR("Фон", "Background");
    case CR_FREQ: return TR("Частота", "Frequency");
    case CR_PRI: return TR("Основной цвет", "Main colour");
    case CR_SEC: return TR("Второй цвет", "Second colour");
    case CR_TEXT: return TR("Текст", "Text");
    case CR_FRAME: return TR("Рамки и кнопки", "Frames, buttons");
    case CR_RDS: return TR("RDS", "RDS");
    default: return TR("Шкала сигнала", "Signal scale");
  }
}

// ---------------------------------------------------------------------------
//  1.5.1: page "Установка часов" (CLOCKPAGE)
// ---------------------------------------------------------------------------
static const char* clockSyncName(byte m) {
  switch (m) {
    case 1: return TR("только по Wi-Fi", "Wi-Fi only");
    case 2: return TR("не подводить", "never");
    default: return TR("по RDS и Wi-Fi", "by RDS and Wi-Fi");
  }
}

static void clockSyncNote() {
  uiPanelRows(tft, 13, 30, 292, 170, ui_qTop, ui_qMid, ui_qBot, 36, 74);
  tft.fillRect(13, 36, 2, 38, ui_qBorder);
  tft.fillRect(303, 36, 2, 38, ui_qBorder);
  switch (x_clockSync) {
    case 1: popupNote(TR("RDS часы не трогает, NTP -", "RDS leaves the clock alone,"), TR("только при включённом Wi-Fi", "NTP only while Wi-Fi is on"), SecondaryColor, SecondaryColorSmooth); break;
    case 2: popupNote(TR("Только ручное время: ни RDS,", "Only the time set by hand:"), TR("ни Wi-Fi его не меняют", "neither RDS nor Wi-Fi change it"), SecondaryColor, SecondaryColorSmooth); break;
    default: popupNote(TR("Время RDS станции и NTP заменяют", "The RDS time and NTP replace"), TR("и время, установленное вручную", "the time set by hand too"), SecondaryColor, SecondaryColorSmooth); break;
  }
}

static String clockSourceText() {
  if (NTPupdated && extrasNtpAllowed()) return TR("Wi-Fi (NTP)", "Wi-Fi (NTP)");
  if (radio.rds.hasCT && extrasCtAllowed()) return TR("RDS станции", "station RDS");
  if (rtcset && rtc.getYear() >= 2024) return TR("часам приёмника", "receiver clock");
  return TR("не установлены", "not set");
}

static const char* itemLabel(byte i) {
  switch (menupage) {
    case CLOCKPAGE:
      switch (i) {
        case CK_SET: return TR("Установить вручную", "Set by hand");
        case CK_SYNC: return TR("Подводить часы", "Set automatically");
        case CK_NOW: return TR("Сейчас идут по", "Now running on");
        case CK_CLOCKIDLE: return TR("Часы при простое", "Clock when idle");
        case CK_CLOCKSEC: return TR("Секунды на часах", "Seconds on the clock");
        case CK_CLOCK: return TR("Большие часы", "Big clock");
      }
      break;

    case MODHUB:
      switch (i) {
        case HUB_EXTRAS: return TR("Дополнительные опции", "More options");
        case HUB_SOUND: return TR("Звук и экран", "Sound & screen");
        case HUB_EQ: return TR("Эквалайзер", "Equalizer");
        case HUB_THEME: return TR("Своя тема", "Own theme");
        case HUB_KEYS: return TR("Клавиши", "Keys");
        case HUB_WIZARD: return TR("Первая настройка", "First setup");
        case HUB_INFO: return TR("О " MOD_NAME, "About " MOD_NAME);
        case HUB_SERVICE: return TR("Система и авторы", "System & credits");
        case HUB_RESET: return TR("Сбросить всё", "Reset everything");
      }
      break;

    case SERVICE:
      switch (i) {
        case SV_INFO: return TR("Системная информация", "System information");
        case SV_ABOUT: return TR("Авторы основы", "Base firmware credits");
      }
      break;

    case EXTRAS:
      switch (i) {
        case XI_SLEEP: return TR("Таймер сна", "Sleep timer");
        case XI_NIGHT: return TR("Ночной режим", "Night mode");
        case XI_NIGHTLEVEL: return TR("Яркость ночью", "Night brightness");
        case XI_RUCLOCK: return TR("Часы и дата", "Clock & date");
        case XI_SETCLOCK: return TR("Настройки часов", "Clock settings");
      }
      break;

    case SPECTRUMSET:
      switch (i) {
        case SI_OPEN: return TR("Открыть спектр", "Open spectrum");
        case SI_VIEW: return TR("Вид", "View");
        case SI_STEP: return TR("Шаг FM", "FM step");
        case SI_ZOOM: return TR("Обзор FM", "FM span");
        case SI_SCALE: return TR("Шкала уровня", "Level scale");
        case SI_PEAKS: return TR("Сравнение сканов", "Compare scans");
        case SI_GRID: return TR("Сетка", "Grid");
        case SI_PAUSE: return TR("Автообновление", "Auto refresh");
        case SI_AUDIO: return TR("Звук при скане FM", "Audio while scanning");
        case SI_RESET: return TR("Сбросить настройки", "Reset settings");
      }
      break;

    case SOUNDVIEW:
      switch (i) {
        case VI_SOUND: return TR("Звуковой режим", "Sound profile");
        case VI_THEME: return TR("Тема оформления", "Colour theme");
        case VI_FONT: return TR("Шрифт интерфейса", "Interface font");
        case VI_STEREO: return TR("Значок стерео", "Stereo indicator");
        case VI_RDSICON: return TR("Значок RDS", "RDS indicator");
        case VI_BEEP: return TR("Звук нажатий", "Key click");
        case VI_ENCSENS: return TR("Энкодер: чувствительность", "Knob: sensitivity");
        case VI_ENCACC: return TR("Энкодер: ускорение", "Knob: acceleration");
        case VI_LOCK: return TR("Заблокировать кнопки", "Lock the keys");
      }
      break;

    case SCANHUB:
      if (i == SH_DX) return textUI(213);
      if (i == SH_AUTOMEM) return textUI(270);
      if (i == SH_MEM) return TR("Память станций", "Station memory");
      if (i == SH_DXH) return TR("DX-охотник", "DX hunter");
      break;

    case DXHPAGE:
      switch (i) {
        case DH_ON: return TR("DX-охотник", "DX hunter");
        case DH_NOTIFY: return TR("Сообщать о новых", "Notice of new stations");
        case DH_BEEP: return TR("Сигнал о новой станции", "Tone on a new station");
        case DH_HOLD: return TR("PI держится не меньше", "PI holds at least");
        case DH_MIN: return TR("Записывать от уровня", "Log from the level");
        case DH_SCAN: return TR("На DX-сканере", "On the DX scanner");
        case DH_SHOW: return TR("Сообщение на экране", "Notice on screen");
        case DH_NORDS: return TR("Станции без RDS", "Stations without RDS");
        case DH_OPEN: return TR("Открыть журнал", "Open the journal");
        case DH_CLEAR: return TR("Очистить журнал", "Clear the journal");
      }
      break;

    case MEMPAGE:
      switch (i) {
        case MI_RENAME: return TR("Назвать ячейку", "Name a cell");
        case MI_ASKNAME: return TR("Имя при записи", "Name when storing");
        case MI_SHOWNAME: return TR("Имя ячейки вместо PS", "Cell name instead of PS");
        case MI_FROM: return TR("Первая ячейка", "First cell");
        case MI_TO: return TR("Последняя ячейка", "Last cell");
        case MI_SORT: return TR("Сортировать по частоте", "Sort by frequency");
        case MI_PACK: return TR("Убрать пустые ячейки", "Close the gaps");
      }
      break;

    case SPECHUB:
      if (i == SPH_FM) return TR("Спектр FM", "FM spectrum");
      if (i == SPH_AM) return TR("Спектр AM", "AM spectrum");
      if (i == SPH_MAIN) return TR("На главном экране (FM)", "On the main screen (FM)");
      break;

    case MAINSPEC:
      switch (i) {
        case MS_MODE: return TR("Спектр на главном экране", "Spectrum on the main screen");
        case MS_STEP: return TR("Шаг", "Step");
        case MS_SCALE: return TR("Шкала уровня", "Level scale");
        case MS_AUDIO: return TR("Звук при обновлении", "Audio while refreshing");
        case MS_COLOR: return TR("Цвет", "Colours");
        case MS_GRID: return TR("Сетка", "Grid");
        case MS_FREQT: return TR("Частота после перестройки", "Frequency after tuning");
        case MS_LABEL: return TR("Частота и уровень в углу", "Frequency & level label");
        case MS_KNOB: return TR("Зажать ручку", "Knob held");
        case MS_RESET: return TR("Сбросить настройки", "Reset settings");
      }
      break;

    case SPECTRUMAM:
      switch (i) {
        case AI_OPEN: return TR("Открыть спектр AM", "Open AM spectrum");
        case AI_BAND: return TR("Диапазон", "Band");
        case AI_SWSPAN: return TR("Обзор КВ", "SW span");
        case AI_SWSTEP: return TR("Шаг КВ", "SW step");
        case AI_SPEED: return TR("Скорость скана", "Scan speed");
        case AI_VIEW: return TR("Вид", "View");
        case AI_SCALE: return TR("Шкала уровня", "Level scale");
        case AI_MARKS: return TR("Сравнение сканов", "Compare scans");
        case AI_AUTO: return TR("Автообновление", "Auto refresh");
        case AI_RESET: return TR("Сбросить настройки", "Reset settings");
      }
      break;

    case THEMEEDIT:
      if (i == TI_USE) return TR("Своя тема", "Own theme");
      if (i == TI_RESET) return TR("Сбросить цвета", "Reset colours");
      if (i >= TI_FIRSTCOLOR && i <= TI_LASTCOLOR) return colorRoleName(i - TI_FIRSTCOLOR);
      break;

    case EQPAGE:
      switch (i) {
        case EQ_BASS: return TR("Низкие частоты", "Low frequencies");
        case EQ_TREBLE: return TR("Высокие частоты", "High frequencies");
        case EQ_RESET: return TR("Сбросить", "Reset");
      }
      break;

    case KEYS:
      switch (i) {
        case KI_MODESHORT: return TR("MODE - короткое", "MODE - short");
        case KI_MODELONG: return TR("MODE - долгое", "MODE - long");
        case KI_BWLONG: return TR("BW - долгое", "BW - long");
        case KI_BANDLONG: return TR("BAND - долгое", "BAND - long");
        case KI_ROTLONG: return TR("Энкодер - долгое", "Knob - long");
        case KI_ZEROLONG: return TR("Кнопка 0 - долгое", "Key 0 - long");
        case KI_DX: return TR("Кнопка DX", "DX key");
        case KI_ENTER: return TR("Enter на радио и в спектре", "Enter on radio/spectrum");
        case KI_RESET: return TR("Сбросить клавиши", "Reset keys");
      }
      break;
  }
  return "";
}

static String itemValue(byte i, bool popup) {
  switch (menupage) {
    case CLOCKPAGE:
      switch (i) {
        case CK_SET: return clockValid() ? localTimeText() : String(TR("не установлены", "not set"));
        case CK_SYNC: return clockSyncName(x_clockSync);
        case CK_NOW: return clockSourceText();
        case CK_CLOCKIDLE:
          if (x_clockIdle == 0) return txtOff();
          return String(TR("через ", "after ")) + String(x_clockIdle) + TR(" мин", " min");
        case CK_CLOCKSEC: return x_clockSec ? txtOn() : txtOff();
        case CK_CLOCK: return TR("открыть", "open");
      }
      break;

    case MODHUB:
      switch (i) {
        case HUB_EXTRAS: return TR("сон, ночь, часы", "sleep, night, clock");
        case HUB_SOUND: return soundName(x_sound);
        case HUB_EQ: return eqSummary();
        case HUB_THEME: return CurrentTheme == THEME_CUSTOM ? TR("включена", "active") : TR("выключена", "not active");
        case HUB_KEYS: return TR("переназначение", "remapping");
        case HUB_WIZARD: return TR("экран, язык, тема", "screen, language, theme");
        case HUB_INFO: return MOD_VERSION;
        case HUB_SERVICE: return TR("система, авторы", "system, credits");
        case HUB_RESET: return TR("и перезагрузить", "and restart");
      }
      break;

    case SERVICE:
      switch (i) {
        case SV_INFO: return MOD_RX;
        case SV_ABOUT: return TR("PE5PVB и др.", "PE5PVB et al.");
      }
      break;

    case EXTRAS:
      switch (i) {
        case XI_SLEEP:
          if (popup) return sleepSel == 0 ? String(txtOff()) : String(sleepSel) + TR(" мин", " min");
          if (sleepEnd) return String(TR("ост. ", "left ")) + String(sleepMinutesLeft()) + TR(" мин", " min");
          return txtOff();
        case XI_NIGHT:
          switch (x_nightMode) {
            case 1: return txtOn();
            case 2: return TR("Авто 22-07", "Auto 22-07");
            default: return txtOff();
          }
        case XI_NIGHTLEVEL:
          return String(x_nightLevel) + " %";
        case XI_RUCLOCK:                     // build 20: says what it does instead of on / off
          return x_ruClock ? TR("24 ч, дата \"Пн 26.10\"", "24 h, date \"Mo 26.10\"") : TR("как в основе", "as in the base");
        case XI_SETCLOCK:
          return clockValid() ? localTimeText() : String(TR("не установлены", "not set"));
      }
      break;

    case SPECTRUMSET:
      switch (i) {
        case SI_OPEN: return bandName(band);
        case SI_VIEW:
          switch (x_spView) {
            case 1: return TR("Линия", "Line");
            case 3: return TR("Заливка", "Filled");
            default: return TR("Столбцы", "Bars");
          }
        case SI_STEP:
          switch (x_spStep) {
            case 0: return TR("50 кГц", "50 kHz");
            case 2: return TR("200 кГц", "200 kHz");
            default: return TR("100 кГц", "100 kHz");
          }
        case SI_ZOOM:
          switch (x_spZoom) {
            case 1: return TR("±5 МГц", "±5 MHz");
            case 2: return TR("±2 МГц", "±2 MHz");
            case 3: return TR("±1 МГц", "±1 MHz");
            default: return TR("весь диапазон", "full band");
          }
        case SI_SCALE:
          switch (x_spScale) {
            case 0: return "60 dBμV";
            case 2: return "100 dBμV";
            default: return "80 dBμV";
          }
        case SI_PEAKS: return marksName(x_spPeaks);
        case SI_GRID: return x_spGrid ? txtOn() : txtOff();
        case SI_PAUSE:
          switch (x_spPause) {
            case 1: return TR("постоянно", "always");
            case 2: return TR("каждые 10 с", "every 10 s");
            case 3: return TR("каждые 30 с", "every 30 s");
            case 4: return TR("каждые 60 с", "every 60 s");
            case 5: return TR("каждую секунду", "every second");
            default: return TR("вручную", "manual");
          }
        case SI_AUDIO: return x_spAudio ? TR("оставить", "keep") : TR("глушить", "mute");
        case SI_RESET: return TR("сбросить", "reset");
      }
      break;

    case SPECHUB:
      if (i == SPH_FM) return TR("УКВ / FM", "FM / OIRT");
      if (i == SPH_AM) return TR("ДВ, СВ, КВ", "LW, MW, SW");
      if (i == SPH_MAIN) return mainSpecName(x_mainSpec);
      break;

    case MAINSPEC:
      switch (i) {
        case MS_MODE: return mainSpecName(x_mainSpec);
        case MS_STEP: return x_msStep ? TR("200 кГц", "200 kHz") : TR("100 кГц", "100 kHz");
        case MS_SCALE: return String(msScaleDb()) + " dB\u03bcV";
        case MS_AUDIO: return x_msAudio ? TR("оставить", "keep") : TR("глушить", "mute");
        case MS_COLOR: return msColorName();
        case MS_GRID: return x_msGrid ? txtOff() : txtOn();
        case MS_FREQT: return x_msFreqT == 0 ? TR("1 с", "1 s") : (x_msFreqT == 2 ? TR("5 с", "5 s") : TR("2,5 с", "2.5 s"));
        case MS_LABEL: return x_msLabel ? txtOff() : txtOn();
        case MS_KNOB: return x_msKnob ? TR("как в «Клавишах»", "as on Keys page") : TR("обновить спектр", "refresh");
        case MS_RESET: return TR("сбросить", "reset");
      }
      break;

    case SPECTRUMAM:
      switch (i) {
        case AI_OPEN: return bandName(spAMTarget());
        case AI_BAND:
          switch (x_amBand) {
            case 1: return TR("ДВ", "LW");
            case 2: return TR("СВ", "MW");
            case 3: return TR("КВ", "SW");
            default: return TR("текущий", "current");
          }
        case AI_SWSPAN:
          switch (x_swSpan) {
            case 1: return TR("±500 кГц", "±500 kHz");
            case 2: return TR("±250 кГц", "±250 kHz");
            case 3: return TR("±100 кГц", "±100 kHz");
            default: return TR("вещательный участок", "broadcast band");
          }
        case AI_SWSTEP: return x_swStep ? TR("10 кГц", "10 kHz") : TR("5 кГц", "5 kHz");
        case AI_SPEED:
          switch (x_amSpeed) {
            case 0: return TR("быстро", "fast");
            case 2: return TR("точно", "exact");
            default: return TR("обычно", "normal");
          }
        case AI_VIEW:
          switch (x_amView) {
            case 1: return TR("Линия", "Line");
            case 3: return TR("Заливка", "Filled");
            default: return TR("Столбцы", "Bars");
          }
        case AI_SCALE:
          switch (x_amScale) {
            case 0: return "60 dBμV";
            case 2: return "100 dBμV";
            default: return "80 dBμV";
          }
        case AI_MARKS: return marksName(x_amMarks);
        case AI_AUTO:
          switch (x_amAuto) {
            case 1: return TR("каждые 10 с", "every 10 s");
            case 2: return TR("каждые 30 с", "every 30 s");
            case 3: return TR("каждые 60 с", "every 60 s");
            default: return TR("вручную", "manual");
          }
        case AI_RESET: return TR("сбросить", "reset");
      }
      break;

    case SOUNDVIEW:
      switch (i) {
        case VI_SOUND: return soundName(x_sound);
        case VI_THEME: return Theme[CurrentTheme % THEME_COUNT];
        case VI_FONT: return fontName(x_uiFont);
        case VI_STEREO: return stereoName(x_stereoIcon);
        case VI_RDSICON: return x_rdsIcon ? TR("буквы RDS", "letters RDS") : TR("значок", "logo");
        case VI_BEEP: return x_keyBeep == 2 ? TR("кнопки и энкодер", "keys and knob") : (x_keyBeep ? TR("кнопки", "keys") : txtOff());
        case VI_ENCSENS: return x_encSens == 2 ? TR("очень высокая", "very high") : (x_encSens ? TR("высокая", "high") : TR("обычная", "normal"));
        case VI_ENCACC: return x_encAcc ? txtOn() : txtOff();
        case VI_LOCK: return TR("снять: MODE 2 с", "unlock: MODE 2 s");
      }
      break;

    case THEMEEDIT:
      if (i == TI_USE) return CurrentTheme == THEME_CUSTOM ? TR("включена", "active") : TR("выключена", "not active");
      if (i == TI_RESET) return TR("сбросить", "reset");
      if (i >= TI_FIRSTCOLOR && i <= TI_LASTCOLOR) return palName(x_custom[i - TI_FIRSTCOLOR]);
      break;

    case EQPAGE:
      if (i == EQ_BASS) return eqBassText(x_eqBass);
      if (i == EQ_TREBLE) return eqTrebleText(eqTreble());
      if (i == EQ_RESET) return TR("всё в 0", "all to 0");
      break;

    case SCANHUB:
      if (i == SH_MEM) return TR("имена, сортировка", "names, sorting");
      if (i == SH_DXH) return x_dxhOn ? dxhCountText() : String(txtOff());
      break;

    case DXHPAGE: {
        static const char *const holdT[4] = {"1", "2", "3", "5"};
        static const char *const showT[3] = {"2", "4", "8"};
        switch (i) {
          case DH_ON: return x_dxhOn ? TR("записывает", "logging") : txtOff();
          case DH_NOTIFY: if (!dxhLoaded) dxhLoad(); return dxhNotify ? txtOn() : txtOff();
          case DH_BEEP: return x_dxhBeep ? txtOn() : txtOff();
          case DH_HOLD: return String(holdT[x_dxhHold % 4]) + TR(" с", " s");
          case DH_MIN: return x_dxhMin ? String(msLevelUnits(x_dxhMin * 100)) + " " + unitString[unit] : String(TR("любого", "any"));
          case DH_SCAN: return x_dxhScan ? TR("не записывать", "do not log") : TR("записывать", "log");
          case DH_SHOW: return String(showT[x_dxhShow % 3]) + TR(" с", " s");
          case DH_NORDS: return x_dxhNoRds ? String(TR("через ", "after ")) + String(dxhNoRdsSec()) + TR(" с", " s") : String(TR("не записывать", "not logged"));
          case DH_OPEN: { if (!dxhLoaded) dxhLoad(); return dxhN ? String(dxhN) + TR(" станц.", " stations") : String(TR("пусто", "empty")); }
          case DH_CLEAR:
            if (popup) return dxhClearArm ? TR("да - удалить всё", "yes - remove all") : TR("нет", "no");
            if (!dxhLoaded) dxhLoad();
            return dxhN ? String(dxhN) + TR(" станц.", " stations") : String(TR("пусто", "empty"));
        }
        break;
      }

    case MEMPAGE:
      if (i == MI_RENAME) return TR("латиницей", "Latin letters");
      if (i == MI_ASKNAME) return x_askName ? TR("спрашивать", "ask") : TR("не спрашивать", "do not ask");
      if (i == MI_SHOWNAME) return x_showName == 2 ? TR("всегда", "always") : (x_showName ? TR("только без RDS", "without RDS only") : TR("нет", "no"));
      if (i == MI_FROM) return String(x_memFrom + 1);
      if (i == MI_TO) return String(x_memTo + 1);
      if (i == MI_SORT) return String(memCount()) + TR(" станц.", " stations");
      if (i == MI_PACK) {
        byte g = memGaps();
        return g ? String(TR("пустых: ", "gaps: ")) + String(g) : String(TR("нет пропусков", "no gaps"));
      }
      break;

    case KEYS:
      if (i == KI_DX && x_keys[i] == KA_DEFAULT) return TR("DX-сканер", "DX scanner");
      if (i <= KI_ENTER) return keyActionName(x_keys[i]);
      if (i == KI_RESET) return TR("сбросить", "reset");
      break;
  }
  return "";
}

static bool isColorItem(byte i) {
  return menupage == THEMEEDIT && i >= TI_FIRSTCOLOR && i <= TI_LASTCOLOR;
}

void extrasDrawLine(byte item) {
  String v = itemValue(item, false);
  FullLineSprite.setTextDatum(TL_DATUM);
  FullLineSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
  FullLineSprite.drawString(itemLabel(item), 6, 2);
  FullLineSprite.setTextDatum(TR_DATUM);
  FullLineSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  FullLineSprite.drawString(v, 298, 2);
  if (isColorItem(item)) {                  // colour swatch left of the colour name
    int x = 298 - FullLineSprite.textWidth(v) - 20;
    FullLineSprite.fillRoundRect(x, 3, 14, 13, 2, palColor(x_custom[item - TI_FIRSTCOLOR]));
    FullLineSprite.drawRoundRect(x, 3, 14, 13, 2, ActiveColor);
  }
}

void extrasDrawButton(byte item) {
  PSSprite.setTextDatum(TC_DATUM);
  PSSprite.setTextColor(ActiveColor, ActiveColorSmooth, false);
  String lab = itemLabel(item);
  if (menupage == MODHUB && item == HUB_EXTRAS) lab = TR("Доп. опции", "More options");   // the button is narrow
  PSSprite.drawString(shortLine(lab), 75, 1);
  PSSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  PSSprite.drawString(shortLine(itemValue(item, false)), 75, 15);
  if (isColorItem(item)) {
    PSSprite.fillRoundRect(5, 17, 12, 11, 2, palColor(x_custom[item - TI_FIRSTCOLOR]));
    PSSprite.drawRoundRect(5, 17, 12, 11, 2, ActiveColor);
  }
}

// value line of the popup (sprite at 24,118 inside the popup at 13,30)
static void popupText(const String &s) {
  uiPopupBg(OneBigLineSprite, -11, -88);
  OneBigLineSprite.setTextDatum(TC_DATUM);
  OneBigLineSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
  OneBigLineSprite.drawString(s, 135, 0);
  OneBigLineSprite.pushSprite(24, 118);
}

static void popupValue(byte i) {
  if (isColorItem(i)) {
    byte idx = x_custom[i - TI_FIRSTCOLOR];
    uiPopupBg(OneBigLineSprite, -11, -88);
    OneBigLineSprite.fillRoundRect(2, 2, 40, 26, 5, palColor(idx));
    OneBigLineSprite.drawRoundRect(2, 2, 40, 26, 5, ActiveColor);
    OneBigLineSprite.setTextDatum(TC_DATUM);
    OneBigLineSprite.setTextColor(PrimaryColor, PrimaryColorSmooth, false);
    OneBigLineSprite.drawString(palName(idx), 157, 0);
    OneBigLineSprite.pushSprite(24, 118);
    return;
  }
  popupText(itemValue(i, true));
}

// the two small note lines at the top of the popup (y 38 and 56)
static void popupClearNotes() {
  for (int y = 36; y < 76; y++) {
    int d = y - 30, split = 170 * 11 / 20;
    uint16_t c = (d < split) ? mix565(ui_qTop, ui_qMid, (uint8_t)(d * 255 / split)) : ui_qMid;
    tft.drawFastHLine(15, y, 288, c);
  }
}

static void popupNote(const char* line1, const char* line2, int color, int smooth) {
  if (line1) tftPrint(ACENTER, line1, 160, 38, color, smooth, 16);
  if (line2) tftPrint(ACENTER, line2, 160, 56, color, smooth, 16);
}

// whole popup again (after the theme colours changed)
static void popupRepaint(byte i) {
  uiPopupBg(tft, 13, 30);
  showMenuOpenTouchButtons();
  Infoboxprint(itemLabel(i));
  popupValue(i);
}

static void showModInfo() {
  menuopen = true;
  tft.drawRoundRect(10, 4, 300, 234, 5, ActiveColor);
  tft.fillRoundRect(12, 6, 296, 230, 5, BackgroundColor);
  tftPrint(ALEFT, MOD_NAME, 22, 10, PrimaryColor, PrimaryColorSmooth, 28);
  extrasDrawMascot(280, 12);
  tftPrint(ALEFT, String(TR("Версия " MOD_VERSION, "Version " MOD_VERSION)), 22, 42, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ALEFT, TR("Автор: " MOD_AUTHOR, "Author: " MOD_AUTHOR), 22, 59, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ALEFT, TR("Разработчики: " MOD_COAUTHOR ", " MOD_DEVELOPER, "Developers: " MOD_COAUTHOR ", " MOD_DEVELOPER), 22, 75, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ALEFT, String(TR("Модификация прошивки PE5PVB ", "Mod of the PE5PVB firmware ")) + BASE_VERSION, 22, 92, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, String(TR("Сборка: ", "Built: ")) + __DATE__ + TR(", для " MOD_RX, ", for " MOD_RX), 22, 108, SecondaryColor, SecondaryColorSmooth, 16);

  static const char* const featRU[] = {
    "- Русский язык интерфейса",
    "- Большие часы: простой, уровень, стерео",
    "- Спектр: ввод частоты, DX и быстрая память",
    "- Имена станций в памяти (латиницей)",
    "- Своя тема, шрифты, шрифты частоты",
    "- Клавиши: MODE, BW, BAND, 0, DX, Enter"
  };
  static const char* const featEN[] = {
    "- Russian user interface",
    "- Big clock: idle, live level and stereo",
    "- Spectrum: direct entry, DX and quick memory",
    "- Names of stored stations (Latin)",
    "- Own theme, UI and frequency fonts",
    "- Keys: MODE, BW, BAND, 0, DX, Enter"
  };
  for (byte k = 0; k < 6; k++) {
    tftPrint(ALEFT, RU() ? featRU[k] : featEN[k], 22, 124 + k * 15, ActiveColor, ActiveColorSmooth, 16);
  }
  tftPrint(ACENTER, TR("MODE - назад", "MODE - back"), 160, 216, GreyoutColor, BackgroundColor, 16);

  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    tft.fillRoundRect(240, 36, 60, 40, 6, FrameColor);
    tft.drawRoundRect(240, 36, 60, 40, 6, ActiveColor);
    tftPrint(ACENTER, "OK", 270, 44, uiOnFrameColor(), FrameColor, 28);
  }
}

static void spDefaults() {
  x_spView = 3;
  x_spStep = 1;
  x_spZoom = 0;
  x_spScale = 1;
  x_spPeaks = 2;
  x_spGrid = 1;
  x_spPause = 0;
  x_spAudio = 0;
}

static void saveSpectrum() {
  EEPROM.writeByte(EE_BYTE_X_SPVIEW, x_spView);
  EEPROM.writeByte(EE_BYTE_X_SPSTEP, x_spStep);
  EEPROM.writeByte(EE_BYTE_X_SPZOOM, x_spZoom);
  EEPROM.writeByte(EE_BYTE_X_SPSCALE, x_spScale);
  EEPROM.writeByte(EE_BYTE_X_SPPEAKS, x_spPeaks);
  EEPROM.writeByte(EE_BYTE_X_SPGRID, x_spGrid);
  EEPROM.writeByte(EE_BYTE_X_SPPAUSE, x_spPause);
  EEPROM.writeByte(EE_BYTE_X_SPAUDIO, x_spAudio);
  EEPROM.commit();
}

static void amDefaults() {
  x_amBand = 0;
  x_swSpan = 0;
  x_swStep = 0;
  x_amSpeed = 1;
  x_amView = 3;
  x_amScale = 1;
  x_amAuto = 0;
  x_amMarks = 2;
}

static void saveAM() {
  EEPROM.writeByte(EE_BYTE_X_AMBAND, x_amBand);
  EEPROM.writeByte(EE_BYTE_X_SWSPAN, x_swSpan);
  EEPROM.writeByte(EE_BYTE_X_SWSTEP, x_swStep);
  EEPROM.writeByte(EE_BYTE_X_AMSPEED, x_amSpeed);
  EEPROM.writeByte(EE_BYTE_X_AMVIEW, x_amView);
  EEPROM.writeByte(EE_BYTE_X_AMSCALE, x_amScale);
  EEPROM.writeByte(EE_BYTE_X_AMAUTO, x_amAuto);
  EEPROM.writeByte(EE_BYTE_X_AMMARKS, x_amMarks);
  EEPROM.commit();
}

static void keysDefaults() {
  x_keys[KEYSLOT_MODE_SHORT] = KA_TUNEMODE;
  x_keys[KEYSLOT_MODE_LONG] = KA_MENU;
  x_keys[KEYSLOT_BW_LONG] = KA_DEFAULT;
  x_keys[KEYSLOT_BAND_LONG] = KA_DEFAULT;
#ifdef MOD_GENERIC
  x_keys[KEYSLOT_ROT_LONG] = KA_QUICK;
#else
  x_keys[KEYSLOT_ROT_LONG] = KA_DEFAULT;
#endif
  x_keys[KEYSLOT_ZERO_LONG] = KA_QUICK;
  x_keys[KEYSLOT_DX] = KA_DEFAULT;
  x_keys[KEYSLOT_ENTER] = KA_NONE;
  x_encSens = 0;
  x_encAcc = 1;
  encApply();
}

static void saveKeys() {
  EEPROM.writeByte(EE_BYTE_X_ENCSENS, x_encSens);
  EEPROM.writeByte(EE_BYTE_X_ENCACC, x_encAcc);
  // the menu must stay reachable from MODE
  if (x_keys[KEYSLOT_MODE_SHORT] != KA_MENU && x_keys[KEYSLOT_MODE_LONG] != KA_MENU) x_keys[KEYSLOT_MODE_LONG] = KA_MENU;
  EEPROM.writeByte(EE_BYTE_X_KEYMODESHORT, x_keys[KEYSLOT_MODE_SHORT]);
  EEPROM.writeByte(EE_BYTE_X_KEYMODELONG, x_keys[KEYSLOT_MODE_LONG]);
  EEPROM.writeByte(EE_BYTE_X_KEYBWLONG, x_keys[KEYSLOT_BW_LONG]);
  EEPROM.writeByte(EE_BYTE_X_KEYBANDLONG, x_keys[KEYSLOT_BAND_LONG]);
  EEPROM.writeByte(EE_BYTE_X_KEYROTLONG, x_keys[KEYSLOT_ROT_LONG]);
  EEPROM.writeByte(EE_BYTE_X_KEYZEROLONG, x_keys[KEYSLOT_ZERO_LONG]);
  EEPROM.writeByte(EE_BYTE_X_KEYDX, x_keys[KEYSLOT_DX]);
  EEPROM.writeByte(EE_BYTE_X_KEYENTER, x_keys[KEYSLOT_ENTER]);
  EEPROM.commit();
}

// next / previous action for a key slot ("Стандартно" only for BW, BAND, encoder)
static byte nextAction(byte slot, byte a, bool up) {
  bool hasDefault = (slot == KEYSLOT_BW_LONG || slot == KEYSLOT_BAND_LONG || slot == KEYSLOT_ROT_LONG || slot == KEYSLOT_DX);
  int n = KA_COUNT + (hasDefault ? 1 : 0);
  int pos = (a == KA_DEFAULT) ? 0 : (int)a + (hasDefault ? 1 : 0);
  if (pos >= n) pos = 0;
  pos = up ? (pos + 1) % n : (pos + n - 1) % n;
  byte result = hasDefault ? (pos == 0 ? KA_DEFAULT : (byte)(pos - 1)) : (byte)pos;
  if (result == KA_MONITOR) return nextAction(slot, result, up);  // skip removed screen
  return result;
}

static void keyNote(byte i) {
  switch (i) {
    case KI_MODESHORT:
    case KI_MODELONG:
      popupNote(TR("Меню всегда остаётся на MODE", "The menu always stays on MODE"), nullptr, SecondaryColor, SecondaryColorSmooth);
      break;
    case KI_BWLONG:
      popupNote(TR("Стандартно: стерео / моно,", "Default: stereo / mono,"), TR("на AM - выбор полосы", "bandwidth on AM"), SecondaryColor, SecondaryColorSmooth);
      break;
    case KI_BANDLONG:
      popupNote(TR("Стандартно: расширенный RDS,", "Default: advanced RDS,"), TR("держать 2,5 с - ожидание", "hold 2.5 s - standby"), SecondaryColor, SecondaryColorSmooth);
      break;
    case KI_ROTLONG:
      popupNote(TR("Стандартно: запись в журнал,", "Default: logbook entry,"), TR("на КВ - диапазоны", "SW: broadcast bands"), SecondaryColor, SecondaryColorSmooth);
      break;
    case KI_ZEROLONG:
      popupNote(TR("Держать 0 около секунды.", "Hold 0 for about a second."), TR("Короткое нажатие - цифра 0", "A short press stays digit 0"), SecondaryColor, SecondaryColorSmooth);
      break;
    case KI_DX:                              // 1.5.1: the second line is a live test of the keypad keys
      popupNote(TR("Стандартно: меню DX-сканера.", "Default: the DX scanner menu."), nullptr, SecondaryColor, SecondaryColorSmooth);
      keyTestDraw(true);
      break;
    case KI_ENTER:
      popupNote(TR("Без набранных цифр. Ввод частоты", "With no digits typed. Frequency entry"), TR("и диалоги подтверждаются как раньше", "and dialogs still confirm as before"), SecondaryColor, SecondaryColorSmooth);
      break;
  }
}

static const char* marksName(byte m) {
  switch (m) {
    case 1: return TR("максимумы", "maxima");
    case 2: return TR("цвет изменений", "colour changes");
    default: return TR("выкл.", "off");
  }
}

static void marksHint(byte m) {
  popupClearNotes();
  switch (m) {
    case 1: popupNote(TR("Линия - максимум за все обновления", "Line: the maximum of all scans"), TR("с открытия спектра", "since the spectrum was opened"), SecondaryColor, SecondaryColorSmooth); break;
    case 2: popupNote(TR("Цвет темы - как было, зелёный - вырос,", "Theme colour = same, green = up,"), TR("синий - новая частота, красный - упал", "blue = new frequency, red = down"), SecondaryColor, SecondaryColorSmooth); break;
    default: popupNote(TR("Только текущий скан (цвет по уровню)", "Current scan only (colour = level)"), nullptr, SecondaryColor, SecondaryColorSmooth); break;
  }
}

static void themeHint() {
  popupClearNotes();
  if (CurrentTheme == THEME_CUSTOM) {
    popupNote(TR("Цвета меняются сразу", "Colours change at once"), nullptr, SecondaryColor, SecondaryColorSmooth);
  } else {
    popupNote(TR("Включите \"Своя тема\" вверху,", "Switch on \"Own theme\" first"), TR("чтобы видеть цвета сразу", "to see the colours at once"), SecondaryColor, SecondaryColorSmooth);
  }
}

const uint8_t* stereoIcon() {
  switch (x_stereoIcon) {
    case 0: return StereoRings;
    case 2: return StereoST;
    default: return StereoPhones;
  }
}

static const char* stereoName(byte s) {
  switch (s) {
    case 0: return TR("два кольца", "two rings");
    case 2: return TR("ST, как в магнитоле", "ST, car radio");
    default: return TR("наушники", "headphones");
  }
}

// build 20: RDS indicator in the top bar: the logo of the PE5PVB firmware or
// simply the letters RDS (bold). BackgroundColor hides it.
void extrasRdsLogo(uint16_t color) {
  if (x_rdsIcon == 0) {
    drawIcon(68, 5, RDSLogo, 35, 22, color);
    return;
  }
  tft.fillRect(67, 1, 38, 29, BackgroundColor);
  if (color == BackgroundColor) return;
  tftPrint(ACENTER, "RDS", 86, 7, color, BackgroundColor, 16);
  tftPrint(ACENTER, "RDS", 87, 7, color, BackgroundColor, 16);
}

static void rdsPreview() {
  popupClearNotes();
  if (x_rdsIcon == 0) {
    drawIcon(142, 44, RDSLogo, 35, 22, RDSColor);
  } else {
    tftPrint(ACENTER, "RDS", 160, 47, RDSColor, RDSColorSmooth, 16);
    tftPrint(ACENTER, "RDS", 161, 47, RDSColor, RDSColorSmooth, 16);
  }
}

static void saveEq() {
  EEPROM.writeByte(EE_BYTE_X_EQBASS, x_eqBass);
  EEPROM.writeByte(EE_BYTE_X_EQTREBLE, x_eqTreble);
  EEPROM.commit();
}

static void eqHint(byte i) {
  popupClearNotes();
  if (i == EQ_BASS) popupNote(TR("Тюнер умеет только убирать басы:", "The tuner can only take bass away:"), TR("подъёма басов в TEF6686 нет", "the TEF6686 has no bass boost"), SecondaryColor, SecondaryColorSmooth);
  else popupNote(TR("+1: без де-эмфазиса (ярко, шипит),", "+1: no de-emphasis (bright, hiss),"), TR("минус: срез верхов 12...4 кГц", "minus: treble cut 12...4 kHz"), SecondaryColor, SecondaryColorSmooth);
}

// the chosen indicator in the popup, as it looks on the radio screen
static void stereoPreview() {
  popupClearNotes();
  tft.drawBitmap(144, 42, stereoIcon(), 32, 22, StereoColor);
}

bool uiAltFontFits();                        // TEF6686_ESP32.ino: the language has only Latin-1 / Cyrillic letters

static void fontHint() {
  popupClearNotes();
  const char *l1, *l2;
  switch (x_uiFont) {
    case 1: l1 = TR("PT Sans Narrow: узкий, жирный", "PT Sans Narrow: narrow, bold"); l2 = TR("хорошо читается издалека", "easy to read from afar"); break;
    case 2: l1 = TR("Roboto Condensed: современный", "Roboto Condensed: modern"); l2 = TR("чуть мельче стандартного", "a little smaller"); break;
    case 3: l1 = TR("Oswald: высокий и узкий,", "Oswald: tall and narrow,"); l2 = TR("плакатный, как на табло", "like a scoreboard"); break;
    case 4: l1 = TR("Sofia Sans Condensed: мягкий,", "Sofia Sans Condensed: soft,"); l2 = TR("округлый и спокойный", "rounded and calm"); break;
    case 5: l1 = TR("Fira Sans Condensed: чёткий,", "Fira Sans Condensed: crisp,"); l2 = TR("удобен для длинного текста", "good for long text"); break;
    case 6: l1 = TR("Tektur: техно, угловатый,", "Tektur: techno, angular,"); l2 = TR("как надписи на приборах", "like lettering on a device"); break;
    case 7: l1 = TR("Alumni Sans: очень узкий,", "Alumni Sans: very narrow,"); l2 = TR("плотный, спортивный", "dense, sporty"); break;
    default: l1 = TR("Шрифт прошивки PE5PVB", "Font of the PE5PVB firmware"); l2 = nullptr; break;
  }
  if (x_uiFont && !uiAltFontFits()) l2 = TR("для этого языка - стандартный", "this language: standard font");
  popupNote(l1, l2, SecondaryColor, SecondaryColorSmooth);
}

void extrasOpenItem() {
  byte i = curItem();
  switch (menupage) {
    case MODHUB:
      switch (i) {
        case HUB_EXTRAS: goPage(EXTRAS); break;
        case HUB_SOUND: goPage(SOUNDVIEW); break;
        case HUB_THEME: goPage(THEMEEDIT); break;
        case HUB_KEYS: goPage(KEYS); break;
        case HUB_EQ: goPage(EQPAGE); break;
        case HUB_WIZARD: {
            byte lang = language;
            menuopen = false;
            firstSetup(false);
            endMenu();
            if (language != lang) UpdateFonts(0);
            break;
          }
        case HUB_INFO: showModInfo(); break;
        case HUB_SERVICE: goPage(SERVICE); break;
        case HUB_RESET:
          menuopen = false;
          confirmReset();                     // restarts the radio, or back to the menu
          BuildMenu();
          break;
        default:
          menuopen = false;
          BuildMenu();
          break;
      }
      return;

    case SERVICE:
      if (i == SV_ABOUT) {
        showAboutBox();
      } else {
        menuopen = false;
        serviceOpen(i);
      }
      return;

    case EXTRAS:
      switch (i) {
        case XI_SLEEP:
          sleepSel = sleepEnd ? sleepActiveMin : 0;
          sleepEdited = false;
          break;
        case XI_SETCLOCK:                    // 1.5.1: a page - by hand, and whether RDS / Wi-Fi may set it
          goPage(CLOCKPAGE);
          return;
        case XI_NIGHT:
          popupNote(TR("Жёлтая тема и тусклый экран", "Warm yellow theme, dim screen"), TR("мягко для глаз в темноте", "easy on the eyes at night"), SecondaryColor, SecondaryColorSmooth);
          break;
      }
      break;

    case SPECTRUMSET:
      switch (i) {
        case SI_OPEN:
          menuopen = false;
          if (!spectrumOpenFM()) BuildMenu();
          return;
        case SI_RESET:
          spDefaults();
          saveSpectrum();
          Infoboxprint(itemLabel(i));
          popupText(TR("Сброшено", "Done"));
          return;
        case SI_STEP:
        case SI_ZOOM:
          popupNote(TR("Только для FM", "FM band only"), nullptr, SecondaryColor, SecondaryColorSmooth);
          break;
        case SI_PEAKS:
          marksHint(x_spPeaks);
          break;
        case SI_AUDIO:
          popupNote(TR("Для полного скана (~1 с): глушить -", "For a full scan (~1 s): mute = silence,"), TR("тишина, оставить - с треском", "keep = with crackle"), SecondaryColor, SecondaryColorSmooth);
          break;
        case SI_PAUSE:
          popupNote(TR("Вручную: звук без прерываний,", "Manual: no audio gaps,"), TR("обновить - кнопка, энкодер или BW", "refresh: button, knob or BW"), SecondaryColor, SecondaryColorSmooth);
          break;
      }
      break;

    case CLOCKPAGE:
      switch (i) {
        case CK_SET:
          menuopen = false;
          clockSetEdit();
          BuildMenu();
          return;
        case CK_SYNC:
          clockSyncNote();
          break;
        case CK_NOW:
          popupNote(TR("Откуда сейчас берётся время", "Where the time comes from now"), nullptr, SecondaryColor, SecondaryColorSmooth);
          break;
        case CK_CLOCKIDLE:
          popupNote(TR("Без нажатий на радио-экране", "No key pressed on the radio screen"), TR("включаются большие часы", "shows the big clock"), SecondaryColor, SecondaryColorSmooth);
          break;
        case CK_CLOCK:
          menuopen = false;
          bigClockOpen();
          return;
      }
      break;

    case SCANHUB:
      goPage(i == SH_DXH ? DXHPAGE : (i == SH_MEM ? MEMPAGE : (i == SH_AUTOMEM ? AUTOMEM : DXMODE)));
      return;

    case DXHPAGE:
      if (!dxhLoaded) dxhLoad();
      switch (i) {
        case DH_OPEN:
          menuopen = false;
          dxhOpen(true);
          return;
        case DH_ON:
          popupNote(TR("Выкл. - журнал не пополняется,", "Off: nothing is added,"), TR("смотреть его можно", "the journal can still be viewed"), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_BEEP:
          popupNote(TR("Короткий сигнал в динамике,", "A short tone in the speaker"), TR("когда поймана новая станция", "when a new station is caught"), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_HOLD:
          popupNote(TR("Дольше - меньше ложных PI,", "Longer: fewer false PI codes,"), TR("короче - ловит быстрые проходы", "shorter: catches short openings"), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_MIN:
          popupNote(TR("Станции слабее этого уровня", "Stations weaker than this"), TR("в журнал не попадают", "are not logged"), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_SCAN:
          popupNote(TR("На сканере станция записывается", "On the scanner a station is logged"), TR("через 1 с (он стоит недолго)", "after 1 s (it does not stay long)"), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_NORDS:
          popupNote(TR("Есть станция, а PI нет столько -", "A station, but no PI that long:"), TR("в журнал как \"без RDS\"", "logged as \"no RDS\""), SecondaryColor, SecondaryColorSmooth);
          break;
        case DH_CLEAR:
          dxhClearArm = false;
          popupNote(TR("Ручкой выберите \"да\" и нажмите", "Turn to \"yes\" and press"), TR("Удалятся все станции журнала", "All stations of the journal go"), SignificantColor, SignificantColorSmooth);
          break;
      }
      break;

    case MAINSPEC:
      switch (i) {
        case MS_RESET:
          msDefaultsWrite();
          msLoadSettings();
          EEPROM.commit();
          Infoboxprint(itemLabel(i));
          popupText(TR("Сброшено", "Done"));
          return;
        case MS_MODE:
          popupNote(TR("Только FM. Обновить: касание спектра", "FM only. Refresh: tap the spectrum"), TR("или зажать ручку на 1 с", "or hold the knob for 1 s"), SecondaryColor, SecondaryColorSmooth);
          break;
        case MS_STEP:
          popupNote(TR("200 кГц - обновление вдвое быстрее,", "200 kHz: refresh twice as fast,"), TR("пауза в звуке короче", "shorter audio gap"), SecondaryColor, SecondaryColorSmooth);
          break;
        case MS_AUDIO:
          popupNote(TR("На время обновления (~1 с): глушить -", "While refreshing (~1 s): mute ="), TR("тишина, оставить - с треском", "silence, keep = with crackle"), SecondaryColor, SecondaryColorSmooth);
          break;
        case MS_FREQT:
          popupNote(TR("Потом - название станции (PS).", "Then the station name (PS)."), TR("Без RDS частота остаётся", "Without RDS it stays"), SecondaryColor, SecondaryColorSmooth);
          break;
        case MS_KNOB:
          popupNote(TR("Обновить спектр - долгим нажатием", "Refresh the spectrum by a long"), TR("ручки на FM", "press of the knob on FM"), SecondaryColor, SecondaryColorSmooth);
          break;
        case MS_COLOR:
          msColorHint();
          break;
      }
      break;

    case MEMPAGE:
      if (i == MI_SORT || i == MI_PACK) {
        menuopen = false;
        memRun(i == MI_SORT);
        BuildMenu();
        return;
      }
      if (i == MI_RENAME) {
        menuopen = false;
        int c = memPickCell();
        if (c >= 0) memNameEdit(c);
        BuildMenu();
        return;
      }
      if (i == MI_ASKNAME) {
        popupNote(TR("После записи станции в память", "After a station is stored"), TR("откроется ввод имени", "the name editor opens"), SecondaryColor, SecondaryColorSmooth);
        break;
      }
      if (i == MI_SHOWNAME) {
        popupNote(TR("Только в режиме MEM. Без RDS - у", "MEM mode only. Without RDS: for"), TR("станций без PS; всегда - и вместо RDS", "stations w/o PS; always: instead of RDS"), SecondaryColor, SecondaryColorSmooth);
        break;
      }
      popupNote(TR("Сортировка и сдвиг - только", "Sorting and closing gaps work"), TR("в ячейках от первой до последней", "only from the first to the last cell"), SecondaryColor, SecondaryColorSmooth);
      break;

    case SPECHUB:
      goPage(i == SPH_MAIN ? MAINSPEC : (i == SPH_AM ? SPECTRUMAM : SPECTRUMSET));   // v1.4: main-screen spectrum page
      return;

    case SPECTRUMAM:
      switch (i) {
        case AI_OPEN:
          menuopen = false;
          if (!spectrumOpenAM()) BuildMenu();
          return;
        case AI_RESET:
          amDefaults();
          saveAM();
          Infoboxprint(itemLabel(i));
          popupText(TR("Сброшено", "Done"));
          return;
        case AI_BAND:
          popupNote(TR("\"Текущий\": ДВ/СВ/КВ, где стоит", "\"Current\": the AM band in use,"), TR("приёмник; с FM откроется СВ", "from FM it opens MW"), SecondaryColor, SecondaryColorSmooth);
          break;
        case AI_SWSPAN:
          popupNote(TR("Участок: 49 м, 41 м, 31 м, 25 м...", "Band: 49 m, 41 m, 31 m, 25 m..."), TR("вне участков - ±250 кГц", "outside them: ±250 kHz"), SecondaryColor, SecondaryColorSmooth);
          break;
        case AI_MARKS:
          marksHint(x_amMarks);
          break;
        case AI_SPEED:
          popupNote(TR("На точку 25 / 40 / 80 мс,", "25 / 40 / 80 ms a point,"), TR("СВ целиком за ~3 / 5 / 11 с", "whole MW in ~3 / 5 / 11 s"), SecondaryColor, SecondaryColorSmooth);
          break;
        case AI_AUTO:
          popupNote(TR("На AM скан перестраивает приёмник:", "On AM the scan retunes the radio:"), TR("на это время звук выключен", "the audio is off meanwhile"), SecondaryColor, SecondaryColorSmooth);
          break;
      }
      break;

    case SOUNDVIEW:
      switch (i) {
        case VI_SOUND:
          popupNote(soundHint(x_sound), TR("только FM", "FM only"), SecondaryColor, SecondaryColorSmooth);
          break;
        case VI_FONT:
          fontHint();
          break;
        case VI_STEREO:
          stereoPreview();
          break;
        case VI_RDSICON:
          rdsPreview();
          break;
        case VI_BEEP:
          popupNote(TR("Короткий писк на каждое нажатие", "A short click on every key press"), TR("(и на поворот энкодера)", "(and on turning the knob)"), SecondaryColor, SecondaryColorSmooth);
          break;
        case VI_ENCSENS:
          popupNote(TR("Высокая - шаг на полщелчка, очень", "High: a step every half detent,"), TR("высокая - на каждое движение", "very high: on every movement"), SecondaryColor, SecondaryColorSmooth);
          break;
        case VI_ENCACC:
          popupNote(TR("При быстром вращении частота", "Turning fast jumps"), TR("прыгает на несколько шагов", "several steps at once"), SecondaryColor, SecondaryColorSmooth);
          break;
        case VI_LOCK:
          menuopen = false;
          endMenu();
          x_keyLocked = true;
          bellDirty = true;
          showNotice(TR("БЛОКИРОВКА", "KEYS LOCKED"), TR("снять: держите MODE 2 с", "unlock: hold MODE 2 s"), 3000);
          return;
      }
      break;

    case THEMEEDIT:
      if (i == TI_RESET) {
        for (byte k = 0; k < CR_COUNT; k++) x_custom[k] = xCustomDefaults[k];
        customSave();
        if (CurrentTheme == THEME_CUSTOM) {
          doTheme();
          popupRepaint(i);
        } else {
          Infoboxprint(itemLabel(i));
        }
        popupText(TR("Сброшено", "Done"));
        return;
      }
      if (i == TI_USE) {
        popupNote(TR("Цвета: пункты ниже", "Colours: items below"), nullptr, SecondaryColor, SecondaryColorSmooth);
      } else {
        themeHint();
      }
      break;

    case EQPAGE:
      if (i == EQ_RESET) {
        x_eqBass = 0;
        x_eqTreble = 4;
        soundApply();
        saveEq();
        Infoboxprint(itemLabel(i));
        popupText(TR("Сброшено", "Done"));
        return;
      }
      eqHint(i);
      break;

    case KEYS:
      switch (i) {
        case KI_RESET:
          keysDefaults();
          saveKeys();
          Infoboxprint(itemLabel(i));
          popupText(TR("Сброшено", "Done"));
          return;
        default:
          keyNote(i);
          break;
      }
      break;
  }
  Infoboxprint(itemLabel(i));
  popupValue(i);
}

static byte cycle(byte v, byte n, bool up) {
  return up ? (v + 1) % n : (v + n - 1) % n;
}

static byte cycleList(byte v, const byte *list, byte n, bool up) {
  byte pos = 0;
  for (byte k = 0; k < n; k++) if (list[k] == v) pos = k;
  return list[cycle(pos, n, up)];
}

static byte cycleSpectrumView(byte v, bool up) {
  static const byte views[] = {0, 1, 3};       // waterfall (old value 2) removed
  return cycleList(v, views, sizeof(views), up);
}

void extrasChangeValue(bool up) {
  byte i = curItem();
  switch (menupage) {
    case CLOCKPAGE:
      switch (i) {
        case CK_SYNC:
          x_clockSync = cycle(x_clockSync, 3, up);
          // Apply and save immediately, not only when the popup is closed.
          // Invalidate old CT as well: neither the radio nor the big clock may
          // fall back to time received while RDS synchronisation was enabled.
          EEPROM.writeByte(EE_BYTE_X_CLOCKSYNC, x_clockSync);
          EEPROM.commit();
          radio.rds.hasCT = false;
          radio.rds.ctupdate = true;
          if (!extrasNtpAllowed()) NTPupdated = false;
          rds_clockold = "";
          clockSyncNote();
          break;
        case CK_CLOCKIDLE: x_clockIdle = cycleList(x_clockIdle, clockIdleOptions, sizeof(clockIdleOptions), up); break;
        case CK_CLOCKSEC: x_clockSec = !x_clockSec; break;
        default: return;
      }
      break;

    case EXTRAS:
      switch (i) {
        case XI_SLEEP:
          sleepSel = cycleList(sleepSel, sleepOptions, sizeof(sleepOptions), up);
          sleepEdited = true;
          break;
        case XI_NIGHT: x_nightMode = cycle(x_nightMode, 3, up); break;
        case XI_NIGHTLEVEL:
          if (up) x_nightLevel = x_nightLevel >= 50 ? 5 : x_nightLevel + 5;
          else x_nightLevel = x_nightLevel <= 5 ? 50 : x_nightLevel - 5;
          if (nightActive) setBacklightPWM(backlightFull());     // live preview
          break;
        case XI_RUCLOCK: x_ruClock = !x_ruClock; break;
        default: return;
      }
      break;

    case DXHPAGE:
      switch (i) {
        case DH_ON: x_dxhOn = !x_dxhOn; break;
        case DH_NOTIFY: dxhNotify = !dxhNotify; break;
        case DH_BEEP: x_dxhBeep = !x_dxhBeep; break;
        case DH_HOLD: x_dxhHold = cycle(x_dxhHold, 4, up); break;
        case DH_MIN: x_dxhMin = cycle(x_dxhMin, 4, up); break;
        case DH_SCAN: x_dxhScan = !x_dxhScan; break;
        case DH_SHOW: x_dxhShow = cycle(x_dxhShow, 3, up); break;
        case DH_NORDS: x_dxhNoRds = cycle(x_dxhNoRds, 4, up); break;
        case DH_CLEAR: dxhClearArm = !dxhClearArm; break;
        default: return;
      }
      break;

    case MAINSPEC:
      switch (i) {
        case MS_MODE: x_mainSpec = cycle(x_mainSpec, 5, up); break;
        case MS_STEP: x_msStep = !x_msStep; break;
        case MS_SCALE: x_msScale = cycle(x_msScale, 4, up); break;
        case MS_AUDIO: x_msAudio = !x_msAudio; break;
        case MS_COLOR: x_msColor = cycle(x_msColor, 4, up); msColorHint(); break;
        case MS_GRID: x_msGrid = !x_msGrid; break;
        case MS_FREQT: x_msFreqT = cycle(x_msFreqT, 3, up); break;
        case MS_LABEL: x_msLabel = !x_msLabel; break;
        case MS_KNOB: x_msKnob = !x_msKnob; break;
        default: return;
      }
      break;

    case SPECTRUMSET:
      switch (i) {
        case SI_VIEW: x_spView = cycleSpectrumView(x_spView, up); break;
        case SI_STEP: x_spStep = cycle(x_spStep, 3, up); break;
        case SI_ZOOM: x_spZoom = cycle(x_spZoom, 4, up); break;
        case SI_SCALE: x_spScale = cycle(x_spScale, 3, up); break;
        case SI_PEAKS: x_spPeaks = cycle(x_spPeaks, 3, up); marksHint(x_spPeaks); break;
        case SI_GRID: x_spGrid = !x_spGrid; break;
        case SI_PAUSE: x_spPause = cycleList(x_spPause, spPauseOrder, sizeof(spPauseOrder), up); break;
        case SI_AUDIO: x_spAudio = !x_spAudio; break;
        default: return;
      }
      break;

    case SPECTRUMAM:
      switch (i) {
        case AI_BAND: x_amBand = cycle(x_amBand, 4, up); break;
        case AI_SWSPAN: x_swSpan = cycle(x_swSpan, 4, up); break;
        case AI_SWSTEP: x_swStep = !x_swStep; break;
        case AI_SPEED: x_amSpeed = cycle(x_amSpeed, 3, up); break;
        case AI_VIEW: x_amView = cycleSpectrumView(x_amView, up); break;
        case AI_SCALE: x_amScale = cycle(x_amScale, 3, up); break;
        case AI_MARKS: x_amMarks = cycle(x_amMarks, 3, up); marksHint(x_amMarks); break;
        case AI_AUTO: x_amAuto = cycle(x_amAuto, 4, up); break;
        default: return;
      }
      break;

    case SOUNDVIEW:
      switch (i) {
        case VI_SOUND:
          x_sound = cycle(x_sound, SOUND_COUNT, up);
          soundApply();                        // hear it at once
          popupClearNotes();
          popupNote(soundHint(x_sound), TR("только FM", "FM only"), SecondaryColor, SecondaryColorSmooth);
          break;
        case VI_THEME:
          CurrentTheme = cycle(CurrentTheme % THEME_COUNT, THEME_COUNT, up);
          doTheme();
          popupRepaint(i);
          return;
        case VI_FONT:
          x_uiFont = cycle(x_uiFont, UIFONT_COUNT, up);
          uiSelectFont(x_uiFont);
          UpdateFonts(0);                      // sprites that keep a font loaded
          popupRepaint(i);                     // see the new font at once
          fontHint();
          return;
        case VI_STEREO:
          x_stereoIcon = cycle(x_stereoIcon, 3, up);
          stereoPreview();
          break;
        case VI_RDSICON:
          x_rdsIcon = !x_rdsIcon;
          rdsPreview();
          break;
        case VI_BEEP:
          x_keyBeep = cycle(x_keyBeep, 3, up);
          extrasClick(false);                  // hear it
          break;
        case VI_ENCSENS:
          x_encSens = cycle(x_encSens, 3, up);
          encApply();
          break;
        case VI_ENCACC:
          x_encAcc = !x_encAcc;
          encApply();
          break;
        default: return;
      }
      break;

    case THEMEEDIT:
      if (i == TI_USE) {
        if (CurrentTheme == THEME_CUSTOM) {
          CurrentTheme = (themeBeforeCustom < THEME_CUSTOM) ? themeBeforeCustom : 0;
        } else {
          themeBeforeCustom = CurrentTheme;
          CurrentTheme = THEME_CUSTOM;
        }
        doTheme();
        popupRepaint(i);
        return;
      }
      if (i >= TI_FIRSTCOLOR && i <= TI_LASTCOLOR) {
        byte r = i - TI_FIRSTCOLOR;
        x_custom[r] = cycle(x_custom[r] % X_PAL_N, X_PAL_N, up);
        if (CurrentTheme == THEME_CUSTOM) {
          doTheme();                          // live preview of the whole popup
          popupRepaint(i);
          themeHint();
          return;
        }
        break;
      }
      return;

    case MEMPAGE:                            // range of cells, clamped (1 .. 99, first <= last)
      if (i == MI_ASKNAME) {
        x_askName = !x_askName;
      } else if (i == MI_SHOWNAME) {
        x_showName = cycle(x_showName, 3, up);
      } else if (i == MI_FROM) {
        if (up && x_memFrom < x_memTo) x_memFrom++;
        if (!up && x_memFrom > 0) x_memFrom--;
      } else if (i == MI_TO) {
        if (up && x_memTo < EE_PRESETS_CNT - 1) x_memTo++;
        if (!up && x_memTo > x_memFrom) x_memTo--;
      } else {
        return;
      }
      break;

    case EQPAGE:                             // clamped, no wrap-around; heard at once
      if (i == EQ_BASS) {
        if (up && x_eqBass > 0) x_eqBass--;
        if (!up && x_eqBass < 4) x_eqBass++;
      } else if (i == EQ_TREBLE) {
        if (up && x_eqTreble < 5) x_eqTreble++;
        if (!up && x_eqTreble > 0) x_eqTreble--;
      } else {
        return;
      }
      soundApply();
      break;

    case KEYS:
      if (i <= KI_ENTER) {
        x_keys[i] = nextAction(i, x_keys[i], up);
        break;
      }
      return;

    default:
      return;
  }
  popupValue(i);
}

void extrasCloseItem() {
  byte i = curItem();
  switch (menupage) {
    case CLOCKPAGE:
      if (i == CK_SYNC) EEPROM.writeByte(EE_BYTE_X_CLOCKSYNC, x_clockSync);
      else if (i == CK_CLOCKIDLE) EEPROM.writeByte(EE_BYTE_X_CLOCKIDLE, x_clockIdle);
      else if (i == CK_CLOCKSEC) EEPROM.writeByte(EE_BYTE_X_CLOCKSEC, x_clockSec);
      else break;
      EEPROM.commit();
      if (i == CK_SYNC) rds_clockold = "";     // the clock on the radio screen is drawn again
      break;

    case EXTRAS:
      switch (i) {
        case XI_SLEEP:
          if (!sleepEdited) break;            // opened and closed without a change
          sleepEdited = false;
          if (sleepSel) {
            sleepActiveMin = sleepSel;
            sleepEnd = millis() + (unsigned long)sleepSel * 60000UL;
            if (sleepEnd == 0) sleepEnd = 1;
          } else {
            sleepEnd = 0;
            sleepActiveMin = 0;
          }
          if (sleepLastVol != 127 && !x_userMute) radio.setVolume(VolSet);
          sleepLastVol = 127;
          rds_clockold = "";
          break;

        case XI_NIGHT:
          EEPROM.writeByte(EE_BYTE_X_NIGHTMODE, x_nightMode);
          EEPROM.commit();
          nightEvaluate(true, false);          // the menu is redrawn by the caller
          break;

        case XI_NIGHTLEVEL:
          EEPROM.writeByte(EE_BYTE_X_NIGHTLEVEL, x_nightLevel);
          EEPROM.commit();
          setBacklightPWM(backlightFull());
          break;

        case XI_RUCLOCK:
          EEPROM.writeByte(EE_BYTE_X_RUCLOCK, x_ruClock);
          EEPROM.commit();
          rds_clockold = "";
          break;
      }
      break;

    case SPECTRUMSET:
      saveSpectrum();
      break;

    case MAINSPEC:
      msSaveSettings();
      break;

    case DXHPAGE:
      if (i == DH_NOTIFY) dxhSave();
      else if (i == DH_CLEAR) {
        if (dxhClearArm) dxhClear();
        dxhClearArm = false;
      } else dxhSaveSettings();
      break;

    case SPECTRUMAM:
      saveAM();
      break;

    case SOUNDVIEW:
      switch (i) {
        case VI_SOUND:
          EEPROM.writeByte(EE_BYTE_X_SOUND, x_sound);
          break;
        case VI_THEME:
          EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
          break;
        case VI_FONT:
          EEPROM.writeByte(EE_BYTE_X_UIFONT, x_uiFont);
          break;
        case VI_STEREO:
          EEPROM.writeByte(EE_BYTE_X_STEREOICON, x_stereoIcon);
          break;
        case VI_RDSICON:
          EEPROM.writeByte(EE_BYTE_X_RDSICON, x_rdsIcon);
          break;
        case VI_BEEP:
          EEPROM.writeByte(EE_BYTE_X_KEYBEEP, x_keyBeep);
          break;
        case VI_ENCSENS:
          EEPROM.writeByte(EE_BYTE_X_ENCSENS, x_encSens);
          break;
        case VI_ENCACC:
          EEPROM.writeByte(EE_BYTE_X_ENCACC, x_encAcc);
          break;
      }
      EEPROM.commit();
      break;

    case THEMEEDIT:
      if (i == TI_USE) {
        EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
        EEPROM.commit();
      } else if (i >= TI_FIRSTCOLOR && i <= TI_LASTCOLOR) {
        customSave();
      }
      break;

    case KEYS:
      saveKeys();
      break;

    case EQPAGE:
      if (i == EQ_BASS || i == EQ_TREBLE) saveEq();
      break;

    case MEMPAGE:
      if (i == MI_ASKNAME) {
        EEPROM.writeByte(EE_BYTE_X_ASKNAME, x_askName);
        EEPROM.commit();
      }
      if (i == MI_SHOWNAME) {
        EEPROM.writeByte(EE_BYTE_X_SHOWNAME, x_showName);
        EEPROM.commit();
      }
      if (i == MI_FROM || i == MI_TO) {
        EEPROM.writeByte(EE_BYTE_X_MEMFROM, x_memFrom);
        EEPROM.writeByte(EE_BYTE_X_MEMTO, x_memTo);
        EEPROM.commit();
      }
      break;
  }
}

// ---------------------------------------------------------------------------
//  Actions for the assignable keys and the quick menu
// ---------------------------------------------------------------------------
static bool onRadioScreen() {
  return !menu && !screenmute && !screensavertriggered && !BWtune && !freqkeypadtune && !freqBandPicker &&
         !scandxmode && !seek && !advancedRDS && !afscreen && !rdsstatscreen;
}

// the low battery box of the original firmware: not over the screens of the mod
// (spectrum, big clock, quick menu, signal monitor) - a key press would rebuild
// the radio screen under them
bool extrasModScreenOpen() {
  return spectrumActive || bigClockActive || qmActive || monActive || serviceActive;
}

// v1.3.1: the idle clock also comes on when the screensaver has dimmed the
// screen or switched it off (bigClockOpen() wakes it). A screen switched off by
// hand (key, quick menu) or by XDR-GTK stays dark.
static bool idleClockAllowed() {
  if (screenmute && !screensavertriggered) return false;
  if (screensavertriggered && x_screenOffByHand) return false;
  return !menu && !BWtune && !freqkeypadtune && !freqBandPicker && !scandxmode && !seek &&
         !advancedRDS && !afscreen && !rdsstatscreen;
}

// screen off by a key, the quick menu or a long BAND press
void extrasScreenOffByHand() {
  screensavertriggered = true;
  MuteScreen(1);
  x_screenOffByHand = true;
}

static void sleepToggle30() {
  if (sleepEnd) {
    sleepEnd = 0;
    sleepActiveMin = 0;
    if (sleepLastVol != 127 && !x_userMute) radio.setVolume(VolSet);
    sleepLastVol = 127;
  } else {
    sleepActiveMin = 30;
    sleepEnd = millis() + 30UL * 60000UL;
    if (sleepEnd == 0) sleepEnd = 1;
  }
  rds_clockold = "";
}

static void muteSet(bool on) {
  x_userMute = on;
  alarmRamp = false;
  radio.setVolume(on ? -59 : VolSet);        // -59 dB: lowest volume the tuner takes
  bellDirty = true;
}

static void lockOn() {
  x_keyLocked = true;
  bellDirty = true;
  showNotice(TR("БЛОКИРОВКА", "KEYS LOCKED"), TR("снять: держите MODE 2 с", "unlock: hold MODE 2 s"), 3000);
}

static void brightNext() {
  static const byte steps[] = {10, 25, 50, 75, 100};
  byte n = sizeof(steps), pos = 0;
  for (byte k = 0; k < n; k++) if (steps[k] <= ContrastSet) pos = k;
  ContrastSet = steps[(pos + 1) % n];
  setBacklightPWM(backlightFull());
  EEPROM.writeByte(EE_BYTE_CONTRASTSET, ContrastSet);
  EEPROM.commit();
}

static void themeNext() {
  CurrentTheme = (CurrentTheme + 1) % THEME_COUNT;
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
  EEPROM.commit();
  doTheme();
}

static void soundNext() {
  x_sound = (x_sound + 1) % SOUND_COUNT;
  EEPROM.writeByte(EE_BYTE_X_SOUND, x_sound);
  EEPROM.commit();
  soundApply();
}

// ---- previous station: the last station that played for 3 s or longer --------
static byte x_curBand = 0xFF, x_prevBand = 0xFF, x_candBand = 0xFF;
static unsigned int x_curFreq = 0, x_prevFreq = 0, x_candFreq = 0;
static unsigned long x_candSince = 0;

static void prevTrack() {
  if (spSweepingNow()) return;
  recentNamePS();
  byte b = band;
  unsigned int f = bandFrequency(b);
  if (b == x_curBand && f == x_curFreq) {
    x_candBand = 0xFF;
    return;
  }
  if (b != x_candBand || f != x_candFreq) {
    x_candBand = b;
    x_candFreq = f;
    x_candSince = millis();
    return;
  }
  if (millis() - x_candSince >= 3000) {
    if (x_curBand != 0xFF) {
      x_prevBand = x_curBand;
      x_prevFreq = x_curFreq;
    }
    x_curBand = b;
    x_curFreq = f;
    x_candBand = 0xFF;
    if (!scandxmode && !seek) recentPush(b, f);   // v1.3.1: list of recent stations (not the stops of a scan)
  }
}

static bool prevValid() {
  return x_prevBand != 0xFF && frequencyValidForBand(x_prevBand, x_prevFreq);
}

static String prevText() {
  if (!prevValid()) return TR("нет", "none");
  return stationText(x_prevBand, x_prevFreq);
}

static void prevStation() {
  if (!prevValid()) {
    showNotice(TR("НАЗАД", "PREVIOUS"), TR("пока нет предыдущей станции", "no previous station yet"), 2000);
    return;
  }
  byte b = x_prevBand;
  unsigned int f = x_prevFreq;
  x_prevBand = x_curBand;                   // pressing again goes back
  x_prevFreq = x_curFreq;
  x_curBand = b;
  x_curFreq = f;
  x_candBand = 0xFF;
  switch (b) {
    case BAND_FM: frequency = f; break;
    case BAND_OIRT: frequency_OIRT = f; break;
    case BAND_LW: frequency_LW = f; break;
    case BAND_MW: frequency_MW = f; break;
    case BAND_SW: frequency_SW = f; break;
  }
  band = b;
  leave = false;
  BuildDisplay();
  SelectBand();
  store = true;
  tuningtimer = millis();
}

static void quickStoreStation() {
  unsigned int f = bandFrequency(band);
  int freeCell = -1;
  for (byte i = 0; i < EE_PRESETS_CNT; i++) {
    if (!memCellEmpty(i) && presets[i].band == band && presets[i].frequency == f) {
      showNotice(TR("УЖЕ В ПАМЯТИ", "ALREADY STORED"), stationText(band, f) + TR("  ·  ячейка ", "  ·  cell ") + String(i + 1), 2500);
      return;
    }
    if (freeCell < 0 && memCellEmpty(i)) freeCell = i;
  }
  if (freeCell < 0) {
    showNotice(TR("ПАМЯТЬ ЗАПОЛНЕНА", "MEMORY FULL"), TR("ничего не перезаписано", "nothing was overwritten"), 2500);
    return;
  }
  StoreMemoryPos((byte)freeCell);
  showNotice(TR("СОХРАНЕНО", "STORED"), stationText(band, f) + TR("  ·  ячейка ", "  ·  cell ") + String(freeCell + 1), 2500);
}

// run an action on the radio screen
static void runAction(byte a) {
  switch (a) {
    case KA_TUNEMODE: doTuneMode(); break;
    case KA_MENU: openMainMenu(); break;
    case KA_SPECTRUM: spectrumStart(); break;
    case KA_SLEEP30:
      sleepToggle30();
      showNotice(TR("ТАЙМЕР СНА", "SLEEP TIMER"), sleepEnd ? TR("30 минут", "30 minutes") : txtOff(), 2500);
      break;
    case KA_NIGHT:
      x_nightMode = nightActive ? 0 : 1;
      EEPROM.writeByte(EE_BYTE_X_NIGHTMODE, x_nightMode);
      EEPROM.commit();
      nightEvaluate(true, true);
      break;
    case KA_STEREO:
      if (band < BAND_GAP) doStereoToggle();
      break;
    case KA_SCREENOFF:
      extrasScreenOffByHand();
      break;
    case KA_STANDBY: deepSleep(); break;
    case KA_RDS:
      if (band < BAND_GAP) {
        leave = true;
        BuildAdvancedRDS();
      }
      break;
    case KA_QUICK: qmOpen(); break;
    case KA_MUTE:
      muteSet(!x_userMute);
      showNotice(TR("ЗВУК", "AUDIO"), x_userMute ? TR("выключен", "muted") : TR("включён", "on"), 1500);
      break;
    case KA_PREV: prevStation(); break;
    case KA_LOCK: lockOn(); break;
    case KA_SOUND:
      soundNext();
      showNotice(soundName(x_sound), soundHint(x_sound), 2000);
      break;
    case KA_THEME:
      themeNext();
      redrawCurrentScreen();
      showNotice(TR("ТЕМА", "THEME"), Theme[CurrentTheme], 1500);
      break;
    case KA_CLOCK: bigClockOpen(); break;
    case KA_BW: BWSelectorOpen(); break;     // 1.5.1: the v2.20.12 selector (preview, push = OK, MODE = back)
    case KA_BAND: doBandToggle(); break;
    case KA_BRIGHT:
      brightNext();
      showNotice(TR("ЯРКОСТЬ", "BRIGHTNESS"), String(ContrastSet) + " %", 1500);
      break;
    case KA_RECENT: recentOpen(); break;
    case KA_DXHUNT: dxhOpen(); break;
    case KA_STORE: quickStoreStation(); break;
    default:
      break;
  }
}

void extrasModeAction(bool longPress) {
  runAction(x_keys[longPress ? KEYSLOT_MODE_LONG : KEYSLOT_MODE_SHORT]);
}

// ---------------------------------------------------------------------------
//  v1.4: double tap on AUTO (the MAN / AUTO / MEM column) = BAND mode on SW,
//  like in the Megatron firmware: "BAND" lights up and the knob steps through
//  the broadcast bands (120 m ... 11 m). The base firmware has this mode
//  (encoder press on SW), it was out of reach. The first tap acts at once as
//  before; a second one within 0.5 s takes it back and switches BAND on / off.
// ---------------------------------------------------------------------------
extern byte showSWMIBand, nowToggleSWMIBand;
static unsigned long tmTapT = 0;
static byte tmBefore = 0;

// after the first tap was handled (tune mode changed and saved)
void extrasTuneModeTapped() {
  tmTapT = millis();
}

// v1.4.1: BAND on / off (SW broadcast bands, the knob picks 120 m ... 11 m)
static void tmSetBand(bool on) {
  nowToggleSWMIBand = on ? 1 : 0;
  if (on) showSWMIBand = 1;
  tunemode = on ? TUNE_MI_BAND : TUNE_AUTO;
  if (memorystore) memorystore = false;
  EEPROM.writeByte(EE_BYTE_BANDAUTOSW, nowToggleSWMIBand);
  EEPROM.writeByte(EE_BYTE_SHOWSWMIBAND, showSWMIBand);
  EEPROM.writeByte(EE_BYTE_TUNEMODE, tunemode);
  EEPROM.commit();
  if (!screenmute) {
    tftPrint(ACENTER, "AUTO", 22, 60, BackgroundColor, BackgroundColor, 16);
    tftPrint(ACENTER, "BAND", 22, 60, BackgroundColor, BackgroundColor, 16);
  }
  ShowTuneMode();
  ShowMemoryPos();
  ShowFreq(0);
  if (on) showNotice("BAND", TR("ручка выбирает КВ-диапазоны", "the knob picks the SW bands"), 1500);
}

bool extrasTuneModeTap() {
  unsigned long now = millis();
  if (tmTapT == 0 || now - tmTapT > 700) {   // v1.4.1: 0.5 s was too short for many fingers
    tmTapT = 0;
    tmBefore = tunemode;
    return false;
  }
  tmTapT = 0;
  if (band != BAND_SW) {
    showNotice("BAND", TR("поддиапазоны - на КВ (SW)", "broadcast bands: on SW"), 1800);
    return true;
  }
  tmSetBand(tmBefore != TUNE_MI_BAND);
  return true;
}

// v1.4.1: a long touch on MAN / AUTO / BAND on SW switches BAND (it opened the
// quick menu). Other bands and other places: the quick menu as before.
static bool tmLongTouch(uint16_t x, uint16_t y) {
  if (band != BAND_SW || tunemode == TUNE_MEM) return false;
  if (qmActive || spectrumActive || bigClockActive || monActive || !onRadioScreen()) return false;
  if (!(x < 30 && y > 25 && y < 90)) return false;
  extrasClick(false);
  tmTapT = 0;
  tmSetBand(tunemode != TUNE_MI_BAND);
  return true;
}

// v1.4: the DX key of the DP-666 (not in a digit entry: that one it cancels)
bool extrasDxAction() {
  byte a = x_keys[KEYSLOT_DX];
  if (a == KA_DEFAULT) return false;          // original: the DX scanner menu
  runAction(a);
  return true;
}

void extrasEnterAction() {
  runAction(x_keys[KEYSLOT_ENTER]);
}

bool extrasLongPress(byte slot) {
  if (slot >= KEYSLOT_COUNT) return false;
  byte a = x_keys[slot];
  if (a == KA_DEFAULT) return false;          // original function of the key
  runAction(a);
  return true;
}

// ---------------------------------------------------------------------------
//  First setup: runs once after flashing (or after a reset of all settings)
//  and from the mod menu. Language, receiver model, theme, sound profile,
//  time zone and (touch model) touch calibration. Works with the knob and
//  the keys as well as with touch. It runs as a loop of its own, the radio
//  keeps playing, so theme and sound can be judged at once.
// ---------------------------------------------------------------------------
enum { WZ_INTRO = 0, WZ_SCREEN, WZ_KNOB, WZ_LANG, WZ_MODEL, WZ_THEME, WZ_SOUND, WZ_TZ, WZ_CAL, WZ_COUNT };
static byte wzCal = 0;                       // calibration step: 0 skip, 1 calibrate

static byte wzSteps() {
  return hardwaremodel == PORTABLE_TOUCH_ILI9341 ? WZ_COUNT : WZ_COUNT - 1;
}

static const char* wzTitle(byte s) {
  switch (s) {
    case WZ_INTRO: return MOD_NAME " " MOD_VERSION;
    case WZ_SCREEN: return TR("Экран", "Screen");
    case WZ_KNOB: return TR("Энкодер", "Knob");
    case WZ_LANG: return TR("Язык", "Language");
    case WZ_MODEL: return TR("Модель приёмника", "Receiver model");
    case WZ_THEME: return TR("Тема оформления", "Colour theme");
    case WZ_SOUND: return TR("Звуковой режим", "Sound profile");
    case WZ_TZ: return TR("Часовой пояс", "Time zone");
    default: return TR("Калибровка тача", "Touch calibration");
  }
}

static const char* wzModelName(byte m) {
  switch (m) {
    case BASE_ILI9341: return TR("Стационарная", "Base");
    case PORTABLE_ILI9341: return TR("Портативная", "Portable");
    default: return TR("Портативная + тач", "Portable + touch");
  }
}

static const char* tzCity(int8_t o) {
  switch (o) {
    case 0: return TR("Лондон, Лиссабон", "London, Lisbon");
    case 1: return TR("Берлин, Париж, Варшава", "Berlin, Paris, Warsaw");
    case 2: return TR("Калининград, Киев, Минск", "Kaliningrad, Kyiv, Helsinki");
    case 3: return TR("Москва, Санкт-Петербург", "Moscow, Istanbul");
    case 4: return TR("Самара, Ижевск", "Samara, Dubai");
    case 5: return TR("Екатеринбург, Пермь, Уфа", "Yekaterinburg, Tashkent");
    case 6: return TR("Омск, Алматы", "Omsk, Almaty");
    case 7: return TR("Новосибирск, Красноярск", "Novosibirsk, Bangkok");
    case 8: return TR("Иркутск, Пекин", "Irkutsk, Beijing");
    case 9: return TR("Якутск, Чита, Токио", "Yakutsk, Tokyo");
    case 10: return TR("Владивосток, Хабаровск", "Vladivostok, Sydney");
    case 11: return TR("Магадан, Сахалин", "Magadan, Sakhalin");
    case 12: return TR("Камчатка, Чукотка", "Kamchatka, Auckland");
    default: return "";
  }
}

// screen orientation / colours and knob direction (applied at once)
// 1.5.1: through ApplyScreenFlip() of v2.20.12, which turns the touch calibration
// with the picture (a 180 degree turn reverses both touch axes)
void ApplyScreenFlip(byte flipped);
void SetDisplayRotation();
static void wzApplyScreen(byte flip) {
  ApplyScreenFlip(flip);
  SetDisplayRotation();
  tft.invertDisplay(!invertdisplay);
}

static String wzValue(byte s) {
  switch (s) {
    case WZ_SCREEN: {
        bool flipped = (displayflip != MOD_DEF_FLIP), inv = ((invertdisplay ? 1 : 0) != MOD_DEF_INVERT);
        if (RU()) return String(flipped ? (inv ? "Перевёрн." : "Перевёрнуто") : "Прямо") + (inv ? " + инв." : "");
        return String(flipped ? "Flipped" : "Normal") + (inv ? " + inv." : "");
      }
    case WZ_KNOB: return rotarymode == MOD_DEF_ROTARY ? TR("Обычное", "Normal") : TR("Обратное", "Reversed");
    case WZ_LANG: return textUI(0);
    case WZ_MODEL: return wzModelName(hardwaremodel);
    case WZ_THEME: return Theme[CurrentTheme % THEME_COUNT];
    case WZ_SOUND: return soundName(x_sound);
    case WZ_TZ: return String("UTC") + (NTPoffset >= 0 ? "+" : "") + String(NTPoffset);
    default: return wzCal ? TR("Откалибровать", "Calibrate") : TR("Пропустить", "Skip");
  }
}

static void wzHints(byte s) {
  // redraw only the band of rows behind the hints
  uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, 130, 178);
  tft.drawFastVLine(3, 130, 48, ui_border);
  tft.drawFastVLine(316, 130, 48, ui_border);
  const char *h1 = "", *h2 = "";
  switch (s) {
    case WZ_SCREEN:
      h1 = TR("Выберите, где картинка ровная,", "Pick the one with an upright picture");
      h2 = TR("а цвета не в негативе", "and colours that are not negative");
      break;
    case WZ_KNOB:
      h1 = TR("Поверните вправо: значение должно", "Turn right: the value should go");
      h2 = TR("идти вперёд. Если назад - смените", "forward. If it goes back, change it");
      break;
    case WZ_LANG:
      h1 = TR("Язык всех меню", "Language of all menus");
      h2 = TR("Тексты " MOD_NAME ": рус. или англ.", MOD_NAME " texts: Russian or English");
      break;
    case WZ_MODEL:
#ifdef DEEPELEC_DP_66X
      h1 = TR("DP-666 - портативная с тачем", "DP-666 is portable with touch");
      h2 = TR("Без тача: меню списком, всё кнопками", "Without touch: list menus, keys only");
#else
      h1 = TR("Синие платы и др.: портативная,", "Blue boards etc.: portable,");
      h2 = TR("тач - только если экран сенсорный", "touch only with a touch screen");
#endif
      break;
    case WZ_THEME:                            // a sample in the theme's own colours
      tftPrint(ACENTER, TR("103.80 МГц", "103.80 MHz"), 110, 136, FreqColor, FreqColorSmooth, 28);
      tftPrint(ACENTER, "RDS", 246, 144, RDSColor, RDSColorSmooth, 16);
      return;
    case WZ_SOUND:
      h1 = soundHint(x_sound);
      h2 = TR("Слышно сразу, только FM", "You hear it at once, FM only");
      break;
    case WZ_TZ:
      h1 = tzCity(NTPoffset);
      h2 = TR("Для часов, будильника и ночи", "For clock, alarm and night mode");
      break;
    case WZ_CAL:
      h1 = TR("Если тач промахивается -", "If touches miss,");
      h2 = TR("откалибруйте: нажмите на 4 угла", "calibrate: touch the 4 corners");
      break;
  }
  tftPrint(ACENTER, h1, 160, 136, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ACENTER, h2, 160, 156, SecondaryColor, SecondaryColorSmooth, 16);
}

static void wzValueBox(byte s) {
  uiPanel(tft, 16, 78, 288, 48, ui_qTop, ui_qMid, ui_qBot, ui_qBorder, 2);
  tft.fillTriangle(38, 90, 38, 114, 26, 102, PrimaryColor);
  tft.fillTriangle(282, 90, 282, 114, 294, 102, PrimaryColor);
  tftPrint(ACENTER, wzValue(s), 160, 88, PrimaryColor, PrimaryColorSmooth, 28);
}

// short description of the mod (first page of the first setup)
static void wzIntro() {
  static const char* const ru[] = {
    "Это модификация, а не новая прошивка:",
    "русская версия TEF6686_ESP32 (PE5PVB)",
    "для " MOD_RX " с новыми функциями: сон,",
    "будильник, ночной режим, спектр с RDS,",
    "быстрое меню, большие часы, свои темы."
  };
  static const char* const en[] = {
    "This is a modification, not new firmware:",
    "a Russian version of TEF6686_ESP32 (PE5PVB)",
    "for the " MOD_RX " with new features: sleep,",
    "alarm, night mode, spectrum with RDS,",
    "quick menu, big clock, own themes."
  };
  for (byte k = 0; k < 5; k++) tftPrint(ACENTER, RU() ? ru[k] : en[k], 160, 70 + k * 17, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("Автор: " MOD_AUTHOR, "Author: " MOD_AUTHOR), 160, 153, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, TR("Разработчики: " MOD_COAUTHOR ", " MOD_DEVELOPER, "Developers: " MOD_COAUTHOR ", " MOD_DEVELOPER), 160, 170, PrimaryColor, PrimaryColorSmooth, 16);
}

static void wzDraw(byte s, bool full) {
  if (s == WZ_INTRO) full = true;
  if (full) {
    uiMenuBg(tft, 0, 0);
    tftPrint(ALEFT, TR("ПЕРВАЯ НАСТРОЙКА", "FIRST SETUP"), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
    tftPrint(ARIGHT, String(s + 1) + " / " + String(wzSteps()), 310, 6, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, wzTitle(s), 160, 38, ActiveColor, ActiveColorSmooth, 28);
    bool last = (s + 1 >= wzSteps());
    if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
      uiButton(tft, 14, 182, 120, 40);
      tftPrint(ACENTER, TR("< Назад", "< Back"), 74, 192, s ? ActiveColor : GreyoutColor, ui_bMid, 16);
      uiButton(tft, 186, 182, 120, 40);
      tftPrint(ACENTER, last ? TR("Готово", "Done") : TR("Далее >", "Next >"), 246, 192, PrimaryColor, ui_bMid, 16);
    } else {
      tftPrint(ACENTER, TR("Энкодер - выбор, нажать - далее", "Knob: choose, press: next"), 160, 186, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ACENTER, TR("MODE - назад", "MODE - back"), 160, 206, GreyoutColor, BackgroundColor, 16);
    }
  }
  if (s == WZ_INTRO) {
    wzIntro();
    return;
  }
  wzValueBox(s);
  wzHints(s);
}

static bool wzPressed(int pin) {
  if (pin < 0 || digitalRead(pin) != LOW) return false;
  delay(20);
  if (digitalRead(pin) != LOW) return false;
  unsigned long t0 = millis();
  while (digitalRead(pin) == LOW && millis() - t0 < 5000) delay(10);
  return true;
}

// 0 nothing, +1 / -1 change the value, +2 next step, -2 back
static int wzInput() {
  if (rotary != 0) {
    int r = rotary;
    rotary = 0;
    return (r == -1) ? 1 : -1;               // -1 is "up" in this firmware
  }
  if (wzPressed(x_pinRot) || wzPressed(x_pinBW)) return 2;
  if (wzPressed(x_pinMode) || wzPressed(x_pinBand)) return -2;
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100) {
    uint16_t x = 0, y = 0;
    bool ok = tft.getTouch(&x, &y);
    unsigned long t0 = millis();
    while (tft.getTouchRawZ() > 100 && millis() - t0 < 5000) delay(10);   // act on release
    delay(30);
    if (!ok) return 0;
    if (y >= 70 && y <= 134) {
      if (x < 110) return -1;
      if (x > 210) return 1;
    }
    if (y >= 176 && y <= 228) {
      if (x < 140) return -2;
      if (x > 180) return 2;
    }
  }
  return 0;
}

static void wzCalibrate() {
  tft.fillScreen(BackgroundColor);
  tftPrint(ACENTER, TR("Калибровка тача", "Touch calibration"), 160, 70, ActiveColor, ActiveColorSmooth, 28);
  tftPrint(ACENTER, TR("нажимайте на углы со стрелками", "touch the corners with arrows"), 160, 110, SecondaryColor, SecondaryColorSmooth, 16);
  delay(1200);
  tft.calibrateTouch(TouchCalData, PrimaryColor, BackgroundColor, 30);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH1, TouchCalData[0]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH2, TouchCalData[1]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH3, TouchCalData[2]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH4, TouchCalData[3]);
  EEPROM.writeUInt(EE_UINT16_CALTOUCH5, TouchCalData[4]);
  EEPROM.commit();
  tft.setTouch(TouchCalData);
}

// start with all keys and the screen released (a screen may be opened by a key press)
static void wzWaitRelease() {
  unsigned long t0 = millis();
  while (millis() - t0 < 3000 &&
         ((x_pinRot >= 0 && digitalRead(x_pinRot) == LOW) || (x_pinMode >= 0 && digitalRead(x_pinMode) == LOW) ||
          (x_pinBW >= 0 && digitalRead(x_pinBW) == LOW) || (x_pinBand >= 0 && digitalRead(x_pinBand) == LOW) ||
          (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100))) delay(10);
  rotary = 0;
}

static void firstSetup(bool afterReset) {
  wzWaitRelease();
  setBacklightPWM(backlightFull());

  byte s = 0;
  wzCal = afterReset ? 1 : 0;                // after a reset the touch calibration is the default one
  wzDraw(s, true);
  for (;;) {
    int in = wzInput();
    if (in == 0) {
      delay(5);
      continue;
    }
    if (in == 1 || in == -1) {
      bool up = (in == 1);
      switch (s) {
        case WZ_SCREEN: {
            // 4 combinations: orientation x colours
            byte idx = (displayflip ? 1 : 0) | (invertdisplay ? 2 : 0);
            idx = cycle(idx, 4, up);
            invertdisplay = (idx & 2) != 0;
            wzApplyScreen(idx & 1);
            wzDraw(s, true);
            break;
          }
        case WZ_KNOB:
          rotarymode = rotarymode ? 0 : 1;
          rotary = 0;
          wzDraw(s, false);
          break;
        case WZ_LANG:
          language = up ? (language + 1) % language_totalnumber : (language + language_totalnumber - 1) % language_totalnumber;
          wzDraw(s, true);
          break;
        case WZ_MODEL:
          hardwaremodel = cycle(hardwaremodel % 3, 3, up);
          wzDraw(s, true);                    // the buttons below and the step count change
          break;
        case WZ_THEME:
          CurrentTheme = cycle(CurrentTheme % THEME_COUNT, THEME_COUNT, up);
          doTheme();
          wzDraw(s, true);
          break;
        case WZ_SOUND:
          x_sound = cycle(x_sound, SOUND_COUNT, up);
          soundApply();
          wzDraw(s, false);
          break;
        case WZ_TZ:
          if (up) NTPoffset = (NTPoffset >= 12) ? -12 : NTPoffset + 1;
          else NTPoffset = (NTPoffset <= -12) ? 12 : NTPoffset - 1;
          wzDraw(s, false);
          break;
        case WZ_CAL:
          wzCal = !wzCal;
          wzDraw(s, false);
          break;
      }
    } else if (in == -2) {
      if (s > 0) {
        s--;
        wzDraw(s, true);
      }
    } else {
      if (s == WZ_CAL && wzCal) {
        wzCalibrate();
        wzCal = 0;
      }
      if (s + 1 >= wzSteps()) break;
      s++;
      wzDraw(s, true);
    }
  }

  EEPROM.writeByte(EE_BYTE_LANGUAGE, language);
  EEPROM.writeByte(EE_BYTE_HARDWARE_MODEL, hardwaremodel);
  EEPROM.writeByte(EE_BYTE_CURRENTTHEME, CurrentTheme);
  EEPROM.writeByte(EE_BYTE_X_SOUND, x_sound);
  EEPROM.writeByte(EE_BYTE_NTPOFFSET, NTPoffset);
  EEPROM.writeByte(EE_BYTE_DISPLAYFLIP, displayflip);
  EEPROM.writeByte(EE_BYTE_INVERTDISPLAY, invertdisplay);
  EEPROM.writeByte(EE_BYTE_ROTARYMODE, rotarymode);
  EEPROM.writeByte(EE_BYTE_X_WIZARD, X_WIZARD_DONE);
  EEPROM.commit();
  rds_clockold = "";

  uiMenuBg(tft, 0, 0);
  tftPrint(ACENTER, TR("ПЕРВАЯ НАСТРОЙКА", "FIRST SETUP"), 160, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, TR("Готово!", "Done!"), 160, 90, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, TR("Всё это можно поменять потом:", "All of it can be changed later:"), 160, 136, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("Меню - " MOD_NAME " - Первая настройка", "Menu - " MOD_NAME " - First setup"), 160, 156, SecondaryColor, SecondaryColorSmooth, 16);
  delay(1500);
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
}

// "Сбросить всё": all settings back to the defaults, restart, first setup
static void confirmReset() {
  wzWaitRelease();
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, TR("СБРОС НАСТРОЕК", "RESET"), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, TR("Сбросить всё?", "Reset everything?"), 160, 40, SignificantColor, SignificantColorSmooth, 28);
  tftPrint(ACENTER, TR("Все настройки, станции в памяти,", "All settings, memory channels,"), 160, 84, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("журнал, темы и клавиши - заводские.", "logbook, themes, keys - defaults."), 160, 102, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("Приёмник перезагрузится, потом", "The radio restarts, then the"), 160, 128, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ACENTER, TR("откроется первая настройка.", "first setup opens."), 160, 146, SecondaryColor, SecondaryColorSmooth, 16);
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    uiButton(tft, 14, 182, 120, 40);
    tftPrint(ACENTER, TR("Отмена", "Cancel"), 74, 192, ActiveColor, ui_bMid, 16);
    uiButton(tft, 186, 182, 120, 40);
    tftPrint(ACENTER, TR("Сбросить", "Reset"), 246, 192, SignificantColor, ui_bMid, 16);
  } else {
    tftPrint(ACENTER, TR("Нажать энкодер - сбросить", "Press the knob: reset"), 160, 186, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE - отмена", "MODE - cancel"), 160, 206, GreyoutColor, BackgroundColor, 16);
  }
  for (;;) {
    int in = wzInput();
    if (in == -2) break;                     // cancel
    if (in == 2) {
      uiMenuBg(tft, 0, 0);
      tftPrint(ACENTER, TR("Сброс...", "Resetting..."), 160, 100, PrimaryColor, PrimaryColorSmooth, 28);
      radio.setMute();
      DefaultSettings();
      delay(500);
      ESP.restart();
    }
    delay(5);
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
}

// ---------------------------------------------------------------------------
//  Spectrum / bandscope  (v1.3 layout)
//
//   y   0..26  PTY                                        status
//   y  28..78  big frequency            unit   stereo   level dBuV
//   y  80..84  signal bar
//   y  86..116 PS                                              PI
//   y 117..136 radio text
//   y 139..212 spectrum (bars / line, or bars + waterfall)
//   y 214..230 frequency labels
//
//  The cursor is the tuned frequency: turning the knob (or dragging on the
//  plot) retunes at once, so audio and RDS follow in real time. A scan is
//  short (~0.6 s on FM) and runs on demand (knob press / tap on the panel)
//  or automatically every N seconds (settings page "Спектр FM").
// ---------------------------------------------------------------------------
#define SP_X0      24
#define SP_W       292
#define SP_YT      139
#define SP_BOTTOM  212
#define SP_LABELY  214
#define SP_MAXPTS  512
#define SP_NONE    (-32000)
#define WF_TOP     166
#define WF_H       (SP_BOTTOM - WF_TOP)

static int16_t spLevel[SP_MAXPTS];
static int16_t spPeak[SP_MAXPTS];
static int16_t spPrev[SP_MAXPTS];           // level of the previous scan (compare scans)
#define SP_DELTA 50                         // 5 dB: change shown in colour
#define SP_FLOOR 150                        // below 15 dBuV on both scans: noise, not shown
#define SP_GAIN 0x2F2B                      // green: stronger
#define SP_NEW  0x2B7F                      // blue: a new station (nothing there before)
#define SP_LOST 0xE9C7                      // red: gone or weaker
static uint16_t spN = 0, spIdx = 0, spCursor = 0, spListen = 0;
static unsigned int spLo = 0, spStep = 1, spListenFreq = 0;
static unsigned int spBandLo = 0, spBandHi = 0, spSpan = 0;
static bool spFreqEntry = false;
static bool spAM = false, spSweeping = false, spWasMuted = false, spAutoOn = true;
static byte spAmPhase = 0;
static unsigned long spTimer = 0, spLastRotary = 0, spLastTune = 0, spPanelTimer = 0, spStereoTimer = 0;
static uint32_t spSweepCount = 0;
static int spYB = SP_BOTTOM;
static int spH = SP_BOTTOM - SP_YT;
static int spLmax = 800;
static byte spViewNow = 0;
static TFT_eSprite *spWF = nullptr;
static unsigned long spLiveT = 0;            // live mode: time of the last single check

// panel cache (redraw only what changed)
static String spOldPS, spOldPI, spOldPTY, spOldRT;
static int spOldLevel = -1000;
static int8_t spOldStereo = -1;
static unsigned int spOldFreq = 0;
// build 20: radiotext ticker and reception rating
static String spRT;
static int spRTW = 0, spRTX = 0;
static unsigned long spRTT = 0, spRTHold = 0;
static uint16_t spUSN = 0, spWAM = 0;        // FM: noise and multipath of the listened channel, 0.1 %
static int spRateAvg = -1000, spQAvg = 0;
static int8_t spRateBase = -1, spRateShown = -1;

static const unsigned long spAutoMs[] = {0, 150, 10000, 30000, 60000, 1000};   // 0 = off, 5 = every second
static const unsigned long spAutoMsAM[] = {0, 10000, 30000, 60000};             // AM spectrum page
static const byte spDwellAM[] = {25, 40, 80};                                     // ms per AM point

static byte spMarks() {                     // compare scans: 0 off, 1 maxima, 2 previous scan
  return spAM ? x_amMarks : x_spPeaks;
}

static unsigned long spAutoIv() {           // automatic refresh interval, 0 = off
  return spAM ? spAutoMsAM[x_amAuto % 4] : spAutoMs[x_spPause % 6];
}
static String spOldStatus, spNotice;
static unsigned long spNoticeUntil = 0;

// "every second" on FM: the scan runs without muting, one point at a time
static bool spLive() {
  return x_spPause == 5 && !spAM;
}

static bool spSweepingNow() {
  return spectrumActive && spSweeping;
}

static unsigned int spFreq(uint16_t i) {
  return spLo + (unsigned int)i * spStep;
}

static uint16_t spIndexOf(unsigned int f) {
  if (f <= spLo) return 0;
  uint32_t i = (f - spLo + spStep / 2) / spStep;
  if (i >= spN) i = spN - 1;
  return (uint16_t)i;
}

static int spColW() {
  int w = SP_W / (spN ? spN : 1);
  return w < 1 ? 1 : w;
}

static int spColX(uint16_t i) {
  if (spN < 2) return SP_X0;
  int w = spColW();
  return SP_X0 + (int)((int32_t)i * (SP_W - w) / (spN - 1));
}

static int spLevY(int16_t lev) {
  if (lev < 0) lev = 0;
  if (lev > spLmax) lev = spLmax;
  return spYB - (int)((int32_t)lev * spH / spLmax);
}

static int spLevelColor(int16_t lev) {
  int32_t t = (int32_t)lev * 800 / spLmax;
  if (t >= 600) return SignificantColor;
  if (t >= 400) return PrimaryColor;
  if (t >= 150) return InsignificantColor;
  return GreyoutColor;
}

static uint16_t spHeat(int16_t lev) {
  if (lev < 0) lev = 0;
  if (lev > spLmax) lev = spLmax;
  int t = (int)((int32_t)lev * 1023 / spLmax);
  int seg = t >> 8, f = t & 255;
  uint8_t r, g, b;
  switch (seg) {
    case 0:  r = 0;   g = 0;       b = f;        break;
    case 1:  r = 0;   g = f;       b = 255;      break;
    case 2:  r = f;   g = 255;     b = 255 - f;  break;
    default: r = 255; g = 255 - f; b = 0;        break;
  }
  return tft.color565(r, g, b);
}

// ---- gradient view (v1.3 build 14), like the spectrum of FM-DX Webserver:
// the levels are joined into a smooth filled area, coloured by height (blue
// at the bottom, green, yellow, red at the top), with a white outline on top.
// "Compare scans: colour changes" fills each column in the theme colour when
// the level stayed, bright green when it rose and red when it fell by 5 dB or
// more (build 16: the whole column, it reads at a glance). "Maxima" keeps the
// colour by level and adds a dotted pink line where the maximum is higher.
// Each pixel column is built in a buffer and sent with one pushImage().
#define SP_REFCOL 0xFB7C                    // pink: previous scan / maxima
static uint16_t spGrad[SP_BOTTOM - SP_YT + 1];
static uint16_t spColBuf[SP_BOTTOM - SP_YT + 1];

// unchanged parts in "compare: changes" mode: the theme's signal scale colour, a bit dimmer.
// v1.4.1: themes with a green scale (Мегатрон, Лес ...) showed "as before" in
// the same green as "stronger" - then the next theme colour that is not
// green / red / blue is used (or light grey).
static byte spHueClass(uint16_t c) {          // 1 green, 2 red, 3 blue, 0 other
  int r = ((c >> 11) & 31) << 3, g = ((c >> 5) & 63) << 2, b = (c & 31) << 3;
  if (g > r + 40 && g > b + 40) return 1;
  if (r > g + 70 && r > b + 50) return 2;
  if (b > r + 60 && b > g + 30) return 3;
  return 0;
}

static uint16_t spBaseColor() {
  const uint16_t cand[] = {(uint16_t)BarInsignificantColor, (uint16_t)PrimaryColor, (uint16_t)ActiveColor, (uint16_t)SecondaryColor};
  for (uint16_t c : cand) {
    uint16_t m = mix565(BackgroundColor, c, 200);
    if (spHueClass(m) == 0 && abs((int)luma565(m) - (int)luma565(BackgroundColor)) > 60) return m;
  }
  return mix565(BackgroundColor, 0xBDF7, 200);
}

// +2 new (below SP_FLOOR before, a signal now), +1 stronger, -1 weaker / gone,
// 0 unchanged (or only noise)
static int8_t spTrend(int16_t lev, int16_t ref) {
  if (ref == SP_NONE) return 0;
  int16_t lc = (lev == SP_NONE) ? 0 : lev;
  if (max(lc, ref) < SP_FLOOR) return 0;
  if (lc - ref >= SP_DELTA) return (ref < SP_FLOOR) ? 2 : 1;
  if (ref - lc >= SP_DELTA) return -1;
  return 0;
}

static uint16_t spTrendColor(int8_t tr, uint16_t base) {
  switch (tr) {
    case 2: return SP_NEW;                   // blue: a new frequency
    case 1: return SP_GAIN;                  // bright green: stronger
    case -1: return SP_LOST;                 // red: weaker / gone
    default: return base;                    // theme colour: as before
  }
}

static bool spGradView() {
  return spViewNow == 3;                    // filled view; old waterfall value 2 is migrated
}

static uint16_t spGradColor(int t) {        // t: 0 bottom .. 1023 top
  static const int16_t st[][4] = {
    {0, 0, 40, 170}, {110, 0, 110, 255}, {230, 0, 200, 220}, {370, 20, 210, 60},
    {520, 150, 225, 0}, {650, 255, 215, 0}, {790, 255, 120, 0}, {910, 255, 40, 40}, {1023, 255, 20, 60}
  };
  byte k = 0;
  while (k < 7 && t > st[k + 1][0]) k++;
  int span = st[k + 1][0] - st[k][0];
  int f = constrain(t - st[k][0], 0, span);
  int r = st[k][1] + (st[k + 1][1] - st[k][1]) * f / span;
  int g = st[k][2] + (st[k + 1][2] - st[k][2]) * f / span;
  int b = st[k][3] + (st[k + 1][3] - st[k][3]) * f / span;
  return tft.color565(r, g, b);
}

static void spGradInit() {
  for (int r = 0; r < spH; r++) spGrad[r] = spGradColor((int32_t)(spH - 1 - r) * 1023 / max(1, spH - 1));
}

static int spCenterX(uint16_t i) {
  int w = spColW();
  return spColX(i) + ((w >= 3) ? w - 1 : w) / 2;
}

// level at a pixel column, linear between the points around it
static int16_t spLevelAtX(const int16_t *arr, int x) {
  if (spN == 0) return SP_NONE;
  if (spN == 1 || x <= spCenterX(0)) return arr[0];
  if (x >= spCenterX(spN - 1)) return arr[spN - 1];
  int32_t i = (int32_t)(x - SP_X0) * (spN - 1) / SP_W;
  if (i < 0) i = 0;
  if (i > spN - 2) i = spN - 2;
  while (i > 0 && spCenterX(i) > x) i--;
  while (i < spN - 2 && spCenterX(i + 1) <= x) i++;
  int16_t a = arr[i], b = arr[i + 1];
  if (a == SP_NONE) return b;
  if (b == SP_NONE) return a;
  int ca = spCenterX(i), cb = spCenterX(i + 1);
  if (cb <= ca) return a;
  return a + (int32_t)(b - a) * (x - ca) / (cb - ca);
}

static void spDrawPixelCol(int x, byte marks, int cx) {
  int h = spH;
  for (int r = 0; r < h; r++) spColBuf[r] = BackgroundColor;
  if (x_spGrid && (x & 3) == 0) {
    for (int g = 200; g < spLmax; g += 200) spColBuf[spLevY(g) - SP_YT] = GreyoutColor;
  }
  int16_t lev = spLevelAtX(spLevel, x);
  int16_t lc = (lev == SP_NONE) ? 0 : lev;
  int yt = spLevY(lc) - SP_YT;                // top of the fill (h = empty)
  if (marks == 2) {                           // colour by change, the whole column:
    int8_t tr = spTrend(lev, spLevelAtX(spPrev, x));   // theme colour = as before, green = up, red = down
    uint16_t col = spTrendColor(tr, spBaseColor());
    if (lc > 0) for (int r = yt; r < h; r++) spColBuf[r] = col;
  } else if (lc > 0) {
    for (int r = yt; r < h; r++) spColBuf[r] = spGrad[r];   // colour by level
  }
  if (lc > 0) {                               // white outline, 2 px
    int16_t lp = (x > SP_X0) ? spLevelAtX(spLevel, x - 1) : lev;
    int yp = (lp != SP_NONE && lp > 0) ? spLevY(lp) - SP_YT : yt;
    for (int r = max(0, min(yt, yp)); r <= max(yt, yp) + 1 && r < h; r++) spColBuf[r] = 0xFFFF;
  }
  if (marks == 1 && (x & 1) == 0) {           // maxima: dotted pink line where they differ
    int16_t rl = spLevelAtX(spPeak, x);
    if (rl != SP_NONE && rl > 0 && rl - lc >= SP_DELTA && rl >= SP_FLOOR) {
      int16_t rp = (x > SP_X0) ? spLevelAtX(spPeak, x - 1) : rl;
      int yr = spLevY(rl) - SP_YT;
      int yq = (rp != SP_NONE) ? spLevY(rp) - SP_YT : yr;
      for (int r = max(0, min(yr, yq)); r <= max(yr, yq) && r < h; r++) spColBuf[r] = SP_REFCOL;
    }
  }
  if (x == cx) {
    for (int r = 6; r < h; r += 3) spColBuf[r] = ActiveColor;
  }
  tft.pushImage(x, SP_YT, 1, h, spColBuf);
}

// cursor mark above the plot. Build 20: clipped to the plot - at the first
// and last point its corners stuck out over the edges, where nothing redraws
// them, and stayed there as small squares after the cursor moved on.
static void spCursorTri(int cx) {
  tft.fillTriangle(cx - 3, SP_YT, cx + 3, SP_YT, cx, SP_YT + 5, FreqColor);
  if (cx - 3 < SP_X0) tft.fillRect(cx - 3, SP_YT, SP_X0 - (cx - 3), 6, BackgroundColor);
  int xr = SP_X0 + SP_W;
  if (cx + 3 >= xr) tft.fillRect(xr, SP_YT, min(cx + 4, 319) - xr, 6, BackgroundColor);
}

// the pixel columns that belong to point i (half way to the neighbours)
static void spDrawGradRange(uint16_t i) {
  int xa = (i == 0) ? SP_X0 : (spCenterX(i - 1) + spCenterX(i) + 1) / 2;
  int xb = (i + 1 >= spN) ? SP_X0 + SP_W : (spCenterX(i) + spCenterX(i + 1) + 1) / 2;
  byte marks = spMarks();
  int cx = (spCursor < spN) ? spCenterX(spCursor) : -100;
  for (int x = xa; x < xb; x++) spDrawPixelCol(x, marks, cx);
  if (cx + 4 >= xa && cx - 4 < xb) spCursorTri(cx);
}

static void spDrawColumn(uint16_t i) {
  if (i >= spN) return;
  if (spGradView()) {
    spDrawGradRange(i);
    return;
  }
  int x = spColX(i);
  int w = spColW();
  int wd = (w >= 3) ? w - 1 : w;
  tft.fillRect(x, SP_YT, wd, spH, BackgroundColor);

  if (x_spGrid) {
    for (int g = 200; g < spLmax; g += 200) {
      int y = spLevY(g);
      for (int xx = x; xx < x + wd; xx++) if ((xx & 3) == 0) tft.drawPixel(xx, y, GreyoutColor);
    }
  }

  byte marks = spMarks();
  int16_t lev = spLevel[i];
  int16_t ref = (marks == 1) ? spPeak[i] : (marks == 2 ? spPrev[i] : SP_NONE);   // level to compare with
  bool cur = (lev != SP_NONE);
  int y = cur ? spLevY(lev) : spYB;
  int8_t tr = (marks == 2) ? spTrend(lev, ref) : 0;
  int base = (marks == 2) ? spBaseColor() : spLevelColor(lev);

  if (spViewNow == 1) {
    if (ref != SP_NONE) {                    // reference trace first, dim
      int16_t rp = (i == 0) ? SP_NONE : (marks == 1 ? spPeak[i - 1] : spPrev[i - 1]);
      int yr = spLevY(ref), yp = (rp != SP_NONE) ? spLevY(rp) : yr;
      tft.fillRect(x, min(yr, yp), wd, abs(yr - yp) + 1, mix565(BackgroundColor, SecondaryColor, 120));
    }
    if (cur && lev > 0) {
      int yp = y;
      if (i > 0 && spLevel[i - 1] != SP_NONE) yp = spLevY(spLevel[i - 1]);
      int col = spTrendColor(tr, base);
      tft.fillRect(x, min(y, yp), wd, abs(y - yp) + 1, col);
    }
  } else {
    int yr = (ref != SP_NONE) ? spLevY(ref) : spYB;
    if (cur && lev > 0) {                    // changes: the whole bar green (up) / red (down)
      tft.fillRect(x, y, wd, spYB - y, spTrendColor(tr, base));
    }
    if (marks == 1 && ref != SP_NONE && ref > 0) {           // line through the maxima
      tft.drawFastHLine(x, yr, wd, SecondaryColor);
      if (i > 0 && spPeak[i - 1] != SP_NONE && spPeak[i - 1] > 0) {
        int yp = spLevY(spPeak[i - 1]);
        if (yp != yr) tft.drawFastVLine(x, min(yp, yr), abs(yp - yr) + 1, SecondaryColor);
      }
    }
  }

  int xc = x + wd / 2;
  if (i == spCursor) {
    spCursorTri(xc);
    for (int y = SP_YT + 6; y < spYB; y += 3) tft.drawPixel(xc, y, ActiveColor);
  } else if (spCursor < spN) {
    int xcc = spColX(spCursor) + wd / 2;     // a neighbour must not cut into the cursor mark
    if (abs(xc - xcc) <= 4) spCursorTri(xcc);
  }
}

// remove the triangle of a former cursor position (it is wider than a column)
static void spEraseCursorMark(uint16_t i) {
  if (spGradView()) {
    for (int j = (int)i - 4; j <= (int)i + 4; j++) if (j >= 0 && j < (int)spN && j != (int)i) spDrawGradRange(j);
    return;
  }
  int w = spColW();
  int wd = (w >= 3) ? w - 1 : w;
  int xc = spColX(i) + wd / 2;
  int x0 = max(xc - 3, SP_X0);
  tft.fillRect(x0, SP_YT, xc + 4 - x0, 6, BackgroundColor);
  for (int j = (int)i - 8; j <= (int)i + 8; j++) {
    if (j < 0 || j >= (int)spN || j == (int)i) continue;
    int xj = spColX(j);
    if (xj + wd >= xc - 3 && xj <= xc + 3) spDrawColumn(j);
  }
}

// manual refresh: a button in the status corner (touch), or a hint for the knob
#define SP_BTN_X 222
#define SP_BTN_W 94
static void spDrawStatus() {
  String s;
  bool hot = spSweeping;
  bool button = !hot && spAutoIv() == 0;
  bool notice = spNoticeUntil && (long)(millis() - spNoticeUntil) < 0;
  if (notice) s = spNotice;
  else if (hot) s = TR("скан...", "scan...");
  else if (button) s = (hardwaremodel == PORTABLE_TOUCH_ILI9341) ? "\x02" : TR("энкодер: обновить", "knob: refresh");
  else if (!spAutoOn) s = TR("авто: пауза", "auto: paused");
  else if (!spAM && x_spPause == 1) s = TR("авто: всегда", "auto: always");
  else s = String(TR("авто ", "auto ")) + String(spAutoIv() / 1000) + TR(" с", " s");
  if (s == spOldStatus) return;
  spOldStatus = s;
  tft.fillRect(196, 2, 122, 24, BackgroundColor);
  if (s == "\x02") {
    uiButton(tft, SP_BTN_X, 3, SP_BTN_W, 22);
    tftPrint(ACENTER, TR("ОБНОВИТЬ", "REFRESH"), SP_BTN_X + SP_BTN_W / 2, 6, uiOnFrameColor(), ui_bMid, 16);
    return;
  }
  tftPrint(ARIGHT, s, 316, 6, (hot || notice) ? PrimaryColor : SecondaryColor, (hot || notice) ? PrimaryColorSmooth : SecondaryColorSmooth, 16);
}

static void spShowNotice(const String &text, unsigned long ms = 2500) {
  spNotice = text;
  spNoticeUntil = millis() + ms;
  if (!spNoticeUntil) spNoticeUntil = 1;
  spOldStatus = "";
  spDrawStatus();
}

// ---- receiver panel (upper half) -------------------------------------------
// radiotext line. Build 20: a long text scrolls (it ended in "..." before, the
// rest could not be read); after a full turn it rests 2.5 s at the start.
#define SP_RT_W   300
#define SP_RT_GAP 48
static void spRTDraw() {
  FullLineSprite.fillSprite(BackgroundColor);
  FullLineSprite.setTextDatum(TL_DATUM);
  FullLineSprite.setTextColor(RDSColor, RDSColorSmooth, false);
  FullLineSprite.drawString(spRT, -spRTX, 1);
  if (spRTW > SP_RT_W && spRTW - spRTX + SP_RT_GAP < 308) FullLineSprite.drawString(spRT, spRTW - spRTX + SP_RT_GAP, 1);
  FullLineSprite.pushSprite(6, 117);
}

static void spRTTick() {
  if (spRTW <= SP_RT_W) {
    if (spRTX) { spRTX = 0; spRTDraw(); }
    return;
  }
  unsigned long now = millis();
  if ((long)(now - spRTHold) < 0 || now - spRTT < 50) return;
  spRTT = now;
  spRTX += 2;
  if (spRTX >= spRTW + SP_RT_GAP) {          // one full turn: rest at the start
    spRTX = 0;
    spRTHold = now + 2500;
  }
  spRTDraw();
}

static void spPanelReset() {
  spRateShown = -1;
  spRT = "";
  spRTW = 0;
  spRTX = 0;
  spOldPS = "\x01";
  spOldPI = "\x01";
  spOldPTY = "\x01";
  spOldRT = "\x01";
  spOldLevel = -1000;
  spOldStereo = -1;
  spOldFreq = 0;
}

static void spPanelFreq() {
  unsigned int f = spListenFreq;
  if (f == spOldFreq) return;
  spOldFreq = f;
  spRateAvg = -1000;                         // another station: the rating starts afresh
  spRateBase = -1;
  String txt = spAM ? String(f) : String(f / 100) + "." + two(f % 100);
  drawBigFrequency(txt, 4, 28, FreqColor, FreqColorSmooth);
  tft.fillRect(206, 30, 50, 18, BackgroundColor);
  tftPrint(ALEFT, spAM ? TR("кГц", "kHz") : TR("МГц", "MHz"), 208, 32, ActiveColor, ActiveColorSmooth, 16);
}

// level of the listened frequency. FM: read here and only taken when the
// tuner reports the tuned channel (not an AF sample) with settled data
static int spLevelNow() {
  if (spAM) {
    int16_t lev = 0, off = 0;
    uint16_t noise = 0, cc = 0, bw = 0, mod = 0;
    int8_t snr = 0;
    radio.getStatusAM(lev, noise, cc, off, bw, mod, snr);
    return lev;
  }
  uint16_t status = 0, usn = 0, wam = 0, bw = 0, mod = 0;
  int16_t lev = 0, off = 0;
  int8_t snr = 0;
  devTEF_Radio_Get_Quality_Status(&status, &lev, &usn, &wam, &off, &bw, &mod, &snr);
  if ((status & 0x8000) || (status & 0x3FF) < 20) return SP_NONE;
  spUSN = usn;
  spWAM = wam;
  return lev;
}

// ---- reception rating (build 20): poor / fair / good / excellent from the
// level of the listened station, averaged over about a second; on FM strong
// noise or multipath (USN / WAM above 25 %, 40 %) takes one or two steps off.
static int8_t spRateOf(int l10) {
  static const int16_t fm[] = {150, 300, 450}, am[] = {200, 350, 500};   // 0.1 dBuV
  const int16_t *t = spAM ? am : fm;
  int8_t r = 0;
  for (int k = 0; k < 3; k++) if (l10 >= t[k]) r = k + 1;
  return r;
}

static void spPanelRating(int raw) {
  spRateAvg = (spRateAvg < -500) ? raw : (spRateAvg * 3 + raw) / 4;
  int8_t r = spRateOf(spRateAvg);
  if (spRateBase >= 0 && r != spRateBase) {  // 1.5 dB to spare before the class changes
    if (r > spRateBase && spRateOf(spRateAvg - 15) < r) r = spRateBase;
    if (r < spRateBase && spRateOf(spRateAvg + 15) > r) r = spRateBase;
  }
  spRateBase = r;
  if (!spAM) {
    spQAvg = (spQAvg * 3 + max(spUSN, spWAM)) / 4;
    if (spQAvg > 400) r -= 2; else if (spQAvg > 250) r -= 1;
    if (r < 0) r = 0;
  }
  if (r == spRateShown) return;
  spRateShown = r;
  static const char* const ru[] = {"плохой", "средний", "хороший", "отличный"};
  static const char* const en[] = {"poor", "fair", "good", "excellent"};
  static const uint16_t col[] = {0xE8A4, 0xFD20, 0x8EA9, 0x2F2B};   // red, orange, light green, green
  tft.fillRect(180, 86, 94, 28, BackgroundColor);
  tftPrint(ARIGHT, TR("сигнал", "signal"), 272, 86, GreyoutColor, BackgroundColor, 16);
  tftPrint(ARIGHT, RU() ? ru[r] : en[r], 272, 100, col[r], BackgroundColor, 16);
}

static uint16_t spSignalColor(int raw) {
  if (raw >= 600) return 0xF800;            // 60.0 dBuV and above: red
  if (raw >= 400) return 0x07E0;            // 40.0 ... 59.9: green
  return 0xFFE0;                            // up to 39.9: yellow
}

static void spPanelLevel() {
  int raw = spLevelNow();
  if (raw == SP_NONE) return;
  spPanelRating(raw);
  if (raw == spOldLevel) return;
  spOldLevel = raw;
  uint16_t col = spSignalColor(raw);
  tft.fillRect(206, 50, 112, 28, BackgroundColor);
  tftPrint(ARIGHT, String(raw / 10) + "." + String(abs(raw % 10)), 262, 50, col, col, 28);
  tftPrint(ALEFT, "dBμV", 266, 58, ActiveColor, ActiveColorSmooth, 16);
  int w = constrain(raw / 10, 0, 80) * 312 / 80;
  tft.fillRect(4, 80, w, 5, col);
  tft.fillRect(4 + w, 80, 312 - w, 5, GreyoutColor);
}

static void spPanelStereo() {
  int8_t st = 0;
  if (!spAM && StereoToggle) st = radio.getStereoStatus() ? 1 : 0;
  if (st == spOldStereo) return;
  spOldStereo = st;
  tft.fillRect(284, 30, 32, 22, BackgroundColor);
  tft.drawBitmap(284, 30, stereoIcon(), 32, 22, st ? StereoColor : GreyoutColor);
}

static void spPanelRDS() {
  bool fm = !spAM;
  bool ok = fm && radio.rds.hasRDS;
  String ps = fm ? radio.rds.stationName : String("");
  String pi = (fm && radio.rds.correctPI != 0) ? String(radio.rds.picode) : String("");
  pi.trim();
  String pty = "";
  if (fm && radio.rds.stationTypeCode < 32) pty = String(radio.rds.stationType);   // PTY in English (v1.3.1)
  pty.trim();
  String rt = fm ? radio.rds.stationText : String("");

  if (ps != spOldPS) {
    spOldPS = ps;
    OneBigLineSprite.fillSprite(BackgroundColor);
    OneBigLineSprite.setTextDatum(TL_DATUM);
    OneBigLineSprite.setTextColor(ok ? RDSColor : RDSDropoutColor, ok ? RDSColorSmooth : RDSDropoutColorSmooth, false);
    OneBigLineSprite.drawString(ps, 0, 0);
    OneBigLineSprite.pushSprite(4, 86, 0, 0, 174, 30);   // the right part holds the reception rating
  }
  if (pi != spOldPI) {
    spOldPI = pi;
    tft.fillRect(276, 86, 42, 28, BackgroundColor);
    if (pi.length()) {
      tftPrint(ARIGHT, "PI", 316, 86, GreyoutColor, BackgroundColor, 16);
      tftPrint(ARIGHT, pi, 316, 100, RDSColor, RDSColorSmooth, 16);
    }
  }
  String caption = pty;
  if (!caption.length()) {
    if (x_keys[KEYSLOT_ENTER] != KA_NONE) {
      caption = String(TR("0-9 · Enter: ", "0-9 · Enter: ")) + keyActionName(x_keys[KEYSLOT_ENTER]);
    } else if (spAM || band != BAND_FM) {
      caption = TR("0-9 частота · OK скан", "0-9 freq · OK scan");
    } else {
      caption = TR("0-9 частота · DX в журнал", "0-9 freq · DX save");
    }
  }
  if (caption != spOldPTY) {
    spOldPTY = caption;
    tft.fillRect(2, 2, 192, 24, BackgroundColor);
    tftPrint(ALEFT, caption, 6, 6, pty.length() ? RDSColor : PrimaryColor, pty.length() ? RDSColorSmooth : PrimaryColorSmooth, 16);
  }
  if (rt != spOldRT) {
    spOldRT = rt;
    rt.trim();
    if (!rt.startsWith(spRT) || spRT.length() == 0) {   // new text (not the same one growing): from the start
      spRTX = 0;
      spRTHold = millis() + 2500;
    }
    spRT = rt;
    spRTW = FullLineSprite.textWidth(rt);
    spRTDraw();
  }
}

static void spPanelUpdate(bool force) {
  if (force) spPanelReset();
  spPanelFreq();
  if (spSweeping) return;                   // levels/RDS are meaningless while scanning
  spRTTick();
  if (force || millis() - spPanelTimer >= 250) {
    spPanelTimer = millis();
    spPanelLevel();
    spPanelRDS();
  }
  if (force || millis() - spStereoTimer >= 500) {
    spStereoTimer = millis();
    spPanelStereo();
  }
}

static void spDrawFrame() {
  spOldStatus = "";
  tft.fillScreen(BackgroundColor);
  tft.drawRect(0, 0, 320, 240, FrameColor);
  tft.drawLine(0, 27, 320, 27, FrameColor);
  tft.drawLine(0, 137, 320, 137, FrameColor);

  if (spH >= 50) {
    for (int g = 200; g < spLmax; g += 200) {
      int y = spLevY(g) - 7;
      if (y > SP_YT - 2) tftPrint(ARIGHT, String(g / 10), SP_X0 - 3, y, SecondaryColor, SecondaryColorSmooth, 16);
    }
  }
  if (spViewNow == 2) {
    tft.drawFastHLine(SP_X0, WF_TOP - 2, SP_W, FrameColor);
    if (spWF) spWF->pushSprite(SP_X0, WF_TOP);
  }
  tftPrint(ALEFT, freqText(band, spFreq(0), false), SP_X0, SP_LABELY, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, freqText(band, spFreq(spN / 2), false), SP_X0 + SP_W / 2, SP_LABELY, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ARIGHT, freqText(band, spFreq(spN - 1), false), SP_X0 + SP_W, SP_LABELY, ActiveColor, ActiveColorSmooth, 16);

  for (uint16_t i = 0; i < spN; i++) spDrawColumn(i);
  spDrawStatus();
  spPanelUpdate(true);
}

// ---- scanning ----------------------------------------------------------------
static bool spMutedByUs = false;

static void spMuteForScan() {
  if (spMutedByUs) return;
  if (!spAM && x_spAudio) return;           // user wants to keep listening
  spWasMuted = radio.mute;
  radio.setMute();
  spMutedByUs = true;
}

// back to normal reception after a scan. FM: the AF update measurements leave
// the tuner reporting the quality (level, modulation) of the last measured
// frequency, so it is tuned to the listened frequency again - the original
// firmware does the same after its AF checks. Without this the S-meter shows
// wrong values and the modulation meter stays empty after the spectrum.
static void spRestoreAudio(bool retune = true) {
  if (spAM) radio.SetFreqAM(spListenFreq);   // AM samples really retune the receiver
  else if (retune) radio.SetFreq(spListenFreq);
  if (!spMutedByUs) return;
  spMutedByUs = false;
  if (!spWasMuted) radio.setUnMute();
}

static void spBeginSweep() {
  spIdx = 0;
  spAmPhase = 0;
  spSweeping = true;
  spMuteForScan();
  if (spWF) spWF->scroll(0, 1);
  spDrawStatus();
}

static void spStopSweep(bool retune = true) {   // abort (user is tuning)
  if (!spSweeping) return;
  spSweeping = false;
  spTimer = millis();
  if (spWF) spWF->pushSprite(SP_X0, WF_TOP);
  spRestoreAudio(retune);
  spDrawStatus();
}

static void spEndSweep() {
  spSweeping = false;
  spTimer = millis();
  spSweepCount++;
  if (spWF) spWF->pushSprite(SP_X0, WF_TOP);
  spRestoreAudio();
  spDrawStatus();
  spPanelUpdate(false);
}

static void spStore(uint16_t i, int16_t lev) {
  spPrev[i] = spLevel[i];
  spLevel[i] = lev;
  if (spPeak[i] == SP_NONE || lev > spPeak[i]) spPeak[i] = lev;
  else if (spAutoIv() != 0 && spSweepCount % 8 == 7) spPeak[i] = lev;   // auto refresh: maxima fade
  if (spWF) spWF->fillRect(spColX(i) - SP_X0, 0, spColW(), 1, spHeat(lev));
  if (spGradView() && i > 0) spDrawColumn(i - 1);   // its right half leads to i
  spDrawColumn(i);
  if (i + 1 < spN && (spGradView() || spViewNow == 1 || spMarks() == 1)) spDrawColumn(i + 1);   // its connector starts at i
}

static int16_t spMeasureFM(unsigned int f) {
  devTEF_Set_Cmd(TEF_FM, Cmd_Tune_To, 7, 3, f);   // AF update: measure f, come back
  uint16_t status = 0, usn = 0, wam = 0, bw = 0, mod = 0;
  int16_t lev = 0, off = 0;
  int8_t snr = 0;
  unsigned long t0 = micros();
  do {
    devTEF_Radio_Get_Quality_Status(&status, &lev, &usn, &wam, &off, &bw, &mod, &snr);
  } while ((status & 0xFF) == 0 && micros() - t0 < 15000);
  return lev;
}

// ---------------------------------------------------------------------------
//  1.5.5: service screens. Nothing here changes the EEPROM settings layout.
//  SV_FREE finds the quietest FM channel, SV_TEST checks the panel and touch,
//  SV_INFO shows live ESP32 / firmware diagnostics. SV_ABOUT keeps the original
//  base-firmware credits accessible after the hub entry became "Service".
// ---------------------------------------------------------------------------
static String serviceFreqText(unsigned int f) {
  return String(f / 100) + "." + two(f % 100);
}

static void serviceAudioRestore() {
  if (!svAudioMuted) return;
  radio.SetFreq(frequency);                    // quality data must refer to the listened station again
  svAudioMuted = false;
  if (!svWasMuted && !x_userMute) radio.setUnMute();
}

static void serviceFreeDraw(bool full) {
  if (full) {
    tft.fillScreen(BackgroundColor);
    tft.drawRect(0, 0, 320, 240, FrameColor);
    tft.drawLine(0, 30, 320, 30, FrameColor);
    tftPrint(ACENTER, TR("СВОБОДНАЯ ЧАСТОТА FM", "FREE FM FREQUENCY"), 160, 7, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, TR("Ориентир для FM-передатчика", "A guide for an FM transmitter"), 160, 36, SecondaryColor, SecondaryColorSmooth, 16);
  }
  if (band != BAND_FM) {
    tftPrint(ACENTER, TR("Сначала переключитесь на FM", "Switch to the FM band first"), 160, 92, SignificantColor, SignificantColorSmooth, 16);
    tftPrint(ACENTER, TR("Сканирование не запущено", "The scan was not started"), 160, 116, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE / OK - назад", "MODE / OK - back"), 160, 218, GreyoutColor, BackgroundColor, 16);
    return;
  }

  unsigned int lo = LowEdgeSet * 10, hi = HighEdgeSet * 10;
  unsigned int pos = svScanFreq > lo ? svScanFreq - lo : 0;
  unsigned int span = hi > lo ? hi - lo : 1;
  if (pos > span) pos = span;
  tft.fillRect(8, 58, 304, 151, BackgroundColor);
  tftPrint(ACENTER, TR("Проверяется", "Checking"), 160, 58, GreyoutColor, BackgroundColor, 16);
  tftPrint(ACENTER, serviceFreqText(svScanning ? svScanFreq : (svBestFreq ? svBestFreq : svScanFreq)) + TR(" МГц", " MHz"), 160, 78, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, TR("Тише всего: ", "Quietest: ") + (svBestFreq ? serviceFreqText(svBestFreq) + TR(" МГц", " MHz") : String("-")), 160, 112, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("Уровень: ", "Level: ") + (svBestFreq ? String(svBestLevel / 10) : String("-")) + " dBμV", 160, 134, SecondaryColor, SecondaryColorSmooth, 16);
  tft.drawRoundRect(20, 160, 280, 12, 3, FrameColor);
  tft.fillRoundRect(22, 162, (int)(276UL * pos / span), 8, 2, svScanning ? PrimaryColor : ActiveColor);
  if (svScanning) {
    tftPrint(ACENTER, TR("OK - остановить", "OK - stop"), 160, 184, SecondaryColor, SecondaryColorSmooth, 16);
  } else if (svBestFreq) {
    tftPrint(ACENTER, TR("OK - настроиться на частоту", "OK - tune to this frequency"), 160, 184, ActiveColor, ActiveColorSmooth, 16);
  }
  tftPrint(ACENTER, TR("MODE - назад  ·  касание = OK", "MODE - back  ·  tap = OK"), 160, 218, GreyoutColor, BackgroundColor, 16);
}

static const uint16_t svTestColours[] = {0x0000, 0xFFFF, 0xF800, 0x07E0, 0x001F, 0xFFE0, 0x07FF, 0xF81F};

static void serviceTestDraw() {
  if (svTestPage >= 1 && svTestPage <= 8) {
    tft.fillScreen(svTestColours[svTestPage - 1]);
    return;
  }
  if (svTestPage == 9) {
    tft.fillScreen(0xFFFF);
    for (int x = 0; x < 320; x += 20) tft.drawFastVLine(x, 0, 240, 0x0000);
    for (int y = 0; y < 240; y += 20) tft.drawFastHLine(0, y, 320, 0x0000);
    tft.drawRect(0, 0, 320, 240, 0xF800);
    return;
  }

  tft.fillScreen(BackgroundColor);
  tft.drawRect(0, 0, 320, 240, FrameColor);
  if (svTestPage == 0) {
    tftPrint(ACENTER, TR("ТЕСТ ЭКРАНА И СЕНСОРА", "DISPLAY & TOUCH TEST"), 160, 10, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, TR("OK / касание - следующий экран", "OK / tap - next screen"), 160, 58, PrimaryColor, PrimaryColorSmooth, 16);
    tftPrint(ACENTER, TR("8 цветов, затем сетка", "8 colours, then a grid"), 160, 90, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("Последний экран - рисование", "The last screen tests drawing"), 160, 114, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("касанием; OK очищает его", "by touch; OK clears it"), 160, 138, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE - выход", "MODE - exit"), 160, 218, GreyoutColor, BackgroundColor, 16);
    return;
  }

  // Page 10: a drawing canvas with explicit touch buttons.
  tft.fillRoundRect(6, 5, 82, 27, 5, FrameColor);
  tft.fillRoundRect(232, 5, 82, 27, 5, FrameColor);
  tftPrint(ACENTER, TR("Выход", "Exit"), 47, 11, uiOnFrameColor(), FrameColor, 16);
  tftPrint(ACENTER, TR("ТЕСТ ТАЧА", "TOUCH TEST"), 160, 10, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("Очистить", "Clear"), 273, 11, uiOnFrameColor(), FrameColor, 16);
  tft.drawRect(4, 40, 312, 168, FrameColor);
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
    tftPrint(ACENTER, TR("Рисуйте в рамке", "Draw inside the frame"), 160, 214, SecondaryColor, SecondaryColorSmooth, 16);
  } else {
    tftPrint(ACENTER, TR("Сенсор не выбран в модели", "Touch is not enabled in this model"), 160, 104, SignificantColor, SignificantColorSmooth, 16);
    tftPrint(ACENTER, TR("Экранные тесты уже доступны", "The display tests are still available"), 160, 128, SecondaryColor, SecondaryColorSmooth, 16);
  }
}

static void serviceUptimeText(char *out, size_t n) {
  uint32_t sec = millis() / 1000UL;
  uint32_t days = sec / 86400UL;
  uint32_t hours = (sec / 3600UL) % 24UL;
  uint32_t mins = (sec / 60UL) % 60UL;
  uint32_t secs = sec % 60UL;
  if (days) snprintf(out, n, "%lud %02lu:%02lu", (unsigned long)days, (unsigned long)hours, (unsigned long)mins);
  else snprintf(out, n, "%02lu:%02lu:%02lu", (unsigned long)hours, (unsigned long)mins, (unsigned long)secs);
}

static void serviceInfoDraw(bool full) {
  if (full) {
    tft.fillScreen(BackgroundColor);
    tft.drawRect(0, 0, 320, 240, FrameColor);
    tftPrint(ACENTER, TR("СИСТЕМНАЯ ИНФОРМАЦИЯ", "SYSTEM INFORMATION"), 160, 8, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ALEFT, String(MOD_RX) + " · " MOD_VERSION, 12, 40, PrimaryColor, PrimaryColorSmooth, 16);
    tftPrint(ALEFT, "PE5PVB " BASE_VERSION " · build " + String(MOD_BUILD), 12, 59, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ALEFT, "CPU: " + String(ESP.getChipModel()) + " · " + String(ESP.getCpuFreqMHz()) + " MHz", 12, 78, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ALEFT, "Flash: " + String(ESP.getFlashChipSize() / 1048576UL) + " MB · app: " + String(ESP.getSketchSize() / 1024UL) + " KB", 12, 116, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ALEFT, "TEF patch: v" + String(TEF) + " · " + String(ESP.getSdkVersion()), 12, 135, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, MOD_TELEGRAM, 160, 192, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE / OK / касание - назад", "MODE / OK / tap - back"), 160, 218, GreyoutColor, BackgroundColor, 16);
  }
  char up[24];
  serviceUptimeText(up, sizeof(up));
  tft.fillRect(10, 94, 300, 20, BackgroundColor);
  tftPrint(ALEFT, "RAM: " + String(ESP.getFreeHeap() / 1024UL) + " / " + String(ESP.getHeapSize() / 1024UL) + " KB", 12, 97, PrimaryColor, PrimaryColorSmooth, 16);
  tft.fillRect(10, 151, 300, 39, BackgroundColor);
  tftPrint(ALEFT, "Wi-Fi: " + String(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : TR("выключен", "off")), 12, 154, SecondaryColor, SecondaryColorSmooth, 16);
  tftPrint(ALEFT, String(TR("Работает: ", "Uptime: ")) + up, 12, 173, SecondaryColor, SecondaryColorSmooth, 16);
}

static void serviceOpen(byte kind) {
  serviceKind = kind;
  serviceActive = true;
  menuopen = false;
  tottimer = millis();
  if (kind == SV_FREE) {
    svBestFreq = 0;
    svBestLevel = 32767;
    svCurrentLevel = 0;
    svScanFreq = LowEdgeSet * 10;
    svScanning = (band == BAND_FM);
    svWasMuted = radio.mute;
    if (svScanning) {
      radio.setMute();
      svAudioMuted = true;
    }
    serviceFreeDraw(true);
  } else if (kind == SV_TEST) {
    svTestPage = 0;
    serviceTestDraw();
  } else {
    svInfoTick = 0;
    serviceInfoDraw(true);
  }
}

static void serviceClose(bool redraw, bool tune) {
  if (serviceKind == SV_FREE) serviceAudioRestore();
  if (tune && serviceKind == SV_FREE && svBestFreq && band == BAND_FM) {
    frequency = svBestFreq;
    radio.SetFreq(frequency);
    tuningtimer = millis();
  }
  svScanning = false;
  serviceActive = false;
  tottimer = millis();
  if (redraw) BuildMenu();
}

static void serviceAction() {
  if (!serviceActive) return;
  if (serviceKind == SV_FREE) {
    if (band != BAND_FM) {
      serviceClose(true);
    } else if (svScanning) {
      svScanning = false;
      serviceAudioRestore();
      serviceFreeDraw(false);
    } else if (svBestFreq) {
      serviceClose(true, true);
    } else {
      serviceClose(true);
    }
  } else if (serviceKind == SV_TEST) {
    if (svTestPage < 10) svTestPage++;
    serviceTestDraw();                         // on the touch page OK clears the canvas
  } else {
    serviceClose(true);
  }
}

static void serviceStep() {
  if (!serviceActive) return;
  if (serviceKind == SV_FREE && svScanning) {
    unsigned int hi = HighEdgeSet * 10;
    svCurrentLevel = spMeasureFM(svScanFreq);
    if (svCurrentLevel < svBestLevel) {
      svBestLevel = svCurrentLevel;
      svBestFreq = svScanFreq;
    }
    if (svScanFreq >= hi) {
      svScanning = false;
      serviceAudioRestore();
    } else {
      svScanFreq += 10;                        // 100 kHz steps
    }
    serviceFreeDraw(false);
  } else if (serviceKind == SV_INFO && millis() - svInfoTick >= 1000) {
    svInfoTick = millis();
    serviceInfoDraw(false);
  }
}

static void serviceTouch(uint16_t x, uint16_t y) {
  if (!serviceActive) return;
  if (serviceKind == SV_TEST) {
    if (svTestPage != 10) {
      serviceAction();
      return;
    }
    bool down = tft.getTouchRawZ() > 100;
    if (y < 38) {
      if (!down && x < 100) serviceClose(true);
      else if (!down && x > 220) serviceTestDraw();
      return;
    }
    if (down && hardwaremodel == PORTABLE_TOUCH_ILI9341 && x > 5 && x < 315 && y > 41 && y < 207) {
      tft.fillCircle(x, y, 2, PrimaryColor);
      tft.fillRect(90, 210, 140, 22, BackgroundColor);
      tftPrint(ACENTER, "X=" + String(x) + "  Y=" + String(y), 160, 214, SecondaryColor, BackgroundColor, 16);
    }
    return;
  }
  if (y < 33) serviceClose(true);
  else serviceAction();
}

// "every second" on FM: ONE point at a time, every SP_LIVE_MS, without any
// mute and without tuning back. A single AF update is the tuner's own check
// made for listening (~2 ms, the gap also fits into the RDS error correction).
// History: v1.2 measured 10 points in one go once a second and tuned back to
// the station (jump) - a slight overload once a second; v1.3 muted that -
// constant gaps; build 9 also made an AF check on the TUNED frequency itself
// every 1.2 s for the level - still a hiccup about once a second. The only
// once-a-second action left in all three was a jump / check on the tuned
// frequency, so since build 11 the tuned frequency is never checked: its
// column takes the level the tuner reports for the station anyway.
#define SP_LIVE_MS 150

static void spLiveStep() {
  if (millis() - spLiveT < SP_LIVE_MS) return;
  spLiveT = millis();
  if (spIdx >= spN) {
    spIdx = 0;
    spSweepCount++;
  }
  if (spIdx == 0 && spWF) spWF->scroll(0, 1);   // a new waterfall line per pass
  uint16_t i = spIdx++;
  unsigned int f = spFreq(i);
  unsigned int d = (f > spListenFreq) ? f - spListenFreq : spListenFreq - f;
  if (d * 2 < spStep) {                     // the station itself: no AF check on the tuned frequency
    int lev = spLevelNow();
    if (lev != SP_NONE) spStore(i, lev);
    return;
  }
  spStore(i, spMeasureFM(f));
  if (spWF && (spIdx >= spN || spIdx % 8 == 0)) spWF->pushSprite(SP_X0, WF_TOP);
}

static void spectrumStep() {
  if (spNoticeUntil && (long)(millis() - spNoticeUntil) >= 0) {
    spNoticeUntil = 0;
    spNotice = "";
    spOldStatus = "";
    spDrawStatus();
  }
  if (!spSweeping) {
    if (spLive()) {
      if (spAutoOn && millis() - spLastTune >= 1500) spLiveStep();
    } else if (spAutoIv() != 0 && spAutoOn) {
      // automatic refresh: wait the interval after the last scan and the last tuning
      unsigned long iv = spAutoIv();
      unsigned long quiet = (!spAM && x_spPause == 1) ? 3000 : iv;
      if (millis() - spTimer >= iv && millis() - spLastTune >= quiet) spBeginSweep();
    }
    if (!spSweeping) {
      if (!spAM && millis() - tuningtimer >= 200) radio.readRDS(showrdserrors);
      spPanelUpdate(false);
      return;
    }
  }

  // full scan (on demand, or the interval modes)
  if (!spAM) {
    unsigned long t0 = millis();
    while (spIdx < spN && millis() - t0 < 25) {
      spStore(spIdx, spMeasureFM(spFreq(spIdx)));
      spIdx++;
    }
  } else {
    if (spAmPhase == 0) {
      radio.SetFreqAM(spFreq(spIdx));
      spTimer = millis();
      spAmPhase = 1;
    } else if (millis() - spTimer >= spDwellAM[x_amSpeed % 3]) {
      int16_t lev = 0, off = 0;
      uint16_t noise = 0, cc = 0, bw = 0, mod = 0;
      int8_t snr = 0;
      radio.getStatusAM(lev, noise, cc, off, bw, mod, snr);
      spStore(spIdx, lev);
      spIdx++;
      spAmPhase = 0;
    }
  }

  if (spIdx >= spN) spEndSweep();
}

static void spWindow(unsigned int bandLo, unsigned int bandHi, unsigned int centre, unsigned int span, unsigned int step) {
  spBandLo = bandLo;
  spBandHi = bandHi;
  spSpan = span;
  long lo = bandLo, hi = bandHi;
  if (span) {
    lo = (long)centre - (long)span;
    hi = (long)centre + (long)span;
    if (lo < (long)bandLo) {
      hi += (long)bandLo - lo;
      lo = bandLo;
    }
    if (hi > (long)bandHi) {
      lo -= hi - (long)bandHi;
      hi = bandHi;
      if (lo < (long)bandLo) lo = bandLo;
    }
    lo = (long)bandLo + ((lo - (long)bandLo) / (long)step) * (long)step;
  }
  spLo = (unsigned int)lo;
  spStep = step;
  spN = (uint16_t)((hi - lo) / (long)step + 1);
}

static void spFreeWaterfall() {
  if (spWF) {
    spWF->deleteSprite();
    delete spWF;
    spWF = nullptr;
  }
}

// SW broadcast bands (kHz); the AM spectrum shows the one around the frequency
static const uint16_t swBands[][2] = {
  {2300, 2495}, {3200, 3400}, {3900, 4000}, {4750, 5060}, {5900, 6200}, {7200, 7450}, {9400, 9900},
  {11600, 12100}, {13570, 13870}, {15100, 15800}, {17480, 17900}, {18900, 19020}, {21450, 21850}, {25670, 26100}
};

static void swBroadcastBand(unsigned int f, unsigned int &lo, unsigned int &hi) {
  lo = hi = 0;
  for (byte k = 0; k < sizeof(swBands) / sizeof(swBands[0]); k++) {
    if (f >= swBands[k][0] && f <= swBands[k][1]) {
      lo = max((unsigned int)swBands[k][0], SWLowEdgeSet);
      hi = min((unsigned int)swBands[k][1], SWHighEdgeSet);
      return;
    }
  }
}

static void spSwitchBand(byte b) {
  if (b == band) return;
  StoreFrequency();
  band = b;
  radio.clearRDS(fullsearchrds);
  SelectBand();
  store = true;
}

static byte spAMTarget() {
  switch (x_amBand) {
    case 1: return BAND_LW;
    case 2: return BAND_MW;
    case 3: return BAND_SW;
  }
  if (band == BAND_LW || band == BAND_MW || band == BAND_SW) return band;
  return BAND_MW;
}

// "Спектр FM" page: from an AM band switch to FM first
static bool spectrumOpenFM() {
  if (band > BAND_GAP) spSwitchBand(bandFM == FM_BAND_OIRT ? BAND_OIRT : BAND_FM);
  return spectrumStart();
}

// "Спектр AM" page: LW / MW / SW as set there
static bool spectrumOpenAM() {
  spSwitchBand(spAMTarget());
  return spectrumStart();
}

bool spectrumStart() {
  static const unsigned int spans[] = {0, 500, 200, 100};
  spAM = band > BAND_GAP;
  switch (band) {
    case BAND_FM: {
        unsigned int step = (x_spStep == 0) ? 5 : (x_spStep == 2 ? 20 : 10);
        spListenFreq = frequency;
        spWindow(LowEdgeSet * 10, HighEdgeSet * 10, spListenFreq, spans[x_spZoom % 4], step);
        break;
      }
    case BAND_OIRT: {
        unsigned int lo = LowEdgeOIRTSet;
        while (lo % FREQ_OIRT_STEP_30K != 2) lo++;
        spListenFreq = frequency_OIRT;
        spWindow(lo, HighEdgeOIRTSet, spListenFreq, spans[x_spZoom % 4], FREQ_OIRT_STEP_30K);
        break;
      }
    case BAND_LW: {
        unsigned int step = lwmwstepsize ? FREQ_MW_STEP_10K : FREQ_MW_STEP_9K;
        spListenFreq = frequency_AM;
        spWindow((LWLowEdgeSet / step) * step, LWHighEdgeSet, spListenFreq, 0, step);
        break;
      }
    case BAND_MW: {
        unsigned int step = lwmwstepsize ? FREQ_MW_STEP_10K : FREQ_MW_STEP_9K;
        spListenFreq = frequency_AM;
        spWindow(MWLowEdgeSet, MWHighEdgeSet, spListenFreq, 0, step);
        break;
      }
    case BAND_SW: {
        unsigned int step = x_swStep ? 10 : FREQ_SW_STEP_5K;
        unsigned int lo = 0, hi = 0;
        spListenFreq = frequency_AM;
        if (x_swSpan == 0) swBroadcastBand(spListenFreq, lo, hi);
        if (hi > lo) {
          lo = (lo + step - 1) / step * step;
          spWindow(lo, hi, spListenFreq, 0, step);
        } else {
          unsigned int span = (x_swSpan == 1) ? 500 : (x_swSpan == 3 ? 100 : 250);
          spWindow(SWLowEdgeSet, SWHighEdgeSet, spListenFreq, span, step);
        }
        break;
      }
    default:
      return false;
  }
  if (spN > SP_MAXPTS) spN = SP_MAXPTS;
  if (spN < 2) return false;

  byte scale = spAM ? x_amScale : x_spScale;   // the AM spectrum has its own page
  spLmax = (scale == 0) ? 600 : (scale == 2 ? 1000 : 800);
  spViewNow = (spAM ? x_amView : x_spView);
  if (spViewNow == 2 || spViewNow > 3) spViewNow = 3;
  spFreeWaterfall();
  if (spViewNow == 2) {
    spWF = new TFT_eSprite(&tft);
    spWF->setColorDepth(8);
    if (spWF->createSprite(SP_W, WF_H) == nullptr) {
      delete spWF;
      spWF = nullptr;
      spViewNow = 3;                        // no memory for the waterfall: gradient
    } else {
      spWF->fillSprite(TFT_BLACK);
      spWF->setScrollRect(0, 0, SP_W, WF_H, TFT_BLACK);
    }
  }
  spYB = (spViewNow == 2) ? WF_TOP - 3 : SP_BOTTOM;
  spH = spYB - SP_YT;
  spGradInit();

  for (uint16_t i = 0; i < SP_MAXPTS; i++) {
    spLevel[i] = SP_NONE;
    spPeak[i] = SP_NONE;
    spPrev[i] = SP_NONE;
  }
  spListen = spIndexOf(spListenFreq);
  spCursor = spListen;
  spSweeping = false;
  spMutedByUs = false;
  spAutoOn = true;
  spSweepCount = 0;
  spFreqEntry = false;
  spNoticeUntil = 0;
  spNotice = "";
  spTimer = millis();
  spLastTune = 0;

  spectrumActive = true;
  menu = true;
  menuopen = false;
  spDrawFrame();
  spBeginSweep();                           // first picture right away
  return true;
}

void spectrumExit() {
  if (!spectrumActive) return;
  spSweeping = false;
  spRestoreAudio();
  spFreeWaterfall();
  spectrumActive = false;
  screensavertimer = millis();
  endMenuKeepRDS();                         // v1.4: the RDS of the station stays (it was cleared on tuning)
}

// tune the receiver to the cursor (audio + RDS follow immediately)
static void spTuneCursor() {
  unsigned int f = spFreq(spCursor);
  if (f == spListenFreq && spListen == spCursor) {
    spStopSweep(true);
    return;
  }
  spStopSweep(false);                        // SetFreq() below tunes anyway
  spListenFreq = f;
  spListen = spCursor;
  if (spAM) {
    frequency_AM = f;
    switch (band) {
      case BAND_LW: frequency_LW = f; break;
      case BAND_MW: frequency_MW = f; break;
      case BAND_SW: frequency_SW = f; break;
    }
    radio.SetFreqAM(f);
  } else {
    if (band == BAND_OIRT) frequency_OIRT = f; else frequency = f;
    radio.SetFreq(f);
  }
  radio.clearRDS(fullsearchrds);
  store = true;
  tuningtimer = millis();
  spLastTune = millis();
  spPanelUpdate(true);
}

static void spMoveCursor(int delta) {
  int c = (int)spCursor + delta;
  if (c < 0) c = 0;
  if (c > (int)spN - 1) c = spN - 1;
  if (c == spCursor) return;
  uint16_t old = spCursor;
  spCursor = c;
  spEraseCursorMark(old);
  spDrawColumn(old);
  spDrawColumn(spCursor);
}

void spectrumRotary(bool up) {
  unsigned long now = millis();
  int step = (now - spLastRotary < 60) ? 4 : 1;
  spLastRotary = now;
  spMoveCursor(up ? step : -step);
  spTuneCursor();
}

// Knob press / tap: a narrow window is rebuilt around the cursor. At band
// edges spWindow() shifts only as far as the band limits allow. Old samples
// are cleared because their array indices referred to different frequencies.
void spectrumPress() {
  if (spSweeping || spFreqEntry) return;
  if (spSpan && spN > 1) {
    unsigned int centre = spFreq(spCursor);
    spWindow(spBandLo, spBandHi, centre, spSpan, spStep);
    spListen = spIndexOf(spListenFreq);
    spCursor = spIndexOf(centre);
    for (uint16_t i = 0; i < SP_MAXPTS; i++) {
      spLevel[i] = SP_NONE;
      spPeak[i] = SP_NONE;
      spPrev[i] = SP_NONE;
    }
    spSweepCount = 0;
    spDrawFrame();
  }
  spBeginSweep();
}

bool spectrumFrequencyInput(int value) {
  if (!spectrumActive || spFreqEntry) return false;
  spStopSweep();
  spFreqEntry = true;
  OpenFreqInput(value);                      // a spectrum digit is already the first input digit
  return true;
}

bool spectrumFrequencyReturn() {
  if (!spFreqEntry) return false;
  spFreqEntry = false;
  if (!spectrumStart()) {
    spectrumActive = false;
    menu = false;
    leave = true;
    BuildDisplay();
    SelectBand();
  }
  return true;
}

// BW: pause / resume the automatic refresh (or scan now if it is off)
void spectrumBW() {
  if (spAutoIv() == 0) {
    spectrumPress();
    return;
  }
  spAutoOn = !spAutoOn;
  if (!spAutoOn) spStopSweep();
  if (!spAutoOn && spLive()) radio.SetFreq(spListenFreq);   // clean quality data while paused
  spTimer = millis();
  spDrawStatus();
}

// touch while the finger is down (drag on the plot = live tuning)
static void spTouchDown(uint16_t x, uint16_t y) {
  if (y >= SP_YT && y < SP_LABELY && x >= SP_X0 && x < SP_X0 + SP_W) {
    uint16_t idx = (uint32_t)(x - SP_X0) * (spN - 1) / (SP_W - 1);
    if (idx != spCursor) {
      spMoveCursor((int)idx - (int)spCursor);
      spTuneCursor();
    }
  }
}

// short tap (on release)
void spectrumTouch(uint16_t x, uint16_t y) {
  if (y < 27 && x >= SP_BTN_X - 8) {
    spectrumPress();                          // "ОБНОВИТЬ" (or the status corner)
  } else if (y < 27) {
    spectrumExit();
  } else if (y < 137) {
    spectrumPress();
  } else {
    spTouchDown(x, y);
  }
}

// leave the spectrum without drawing the radio screen (another screen follows)
static void spCloseQuiet() {
  if (!spectrumActive) return;
  spSweeping = false;
  spRestoreAudio();
  spFreeWaterfall();
  spectrumActive = false;
}

// ---------------------------------------------------------------------------
//  v1.4: spectrum on the main screen (FM; wish of the author, like on a photo
//  of another firmware). The FM band (lower to upper edge of the menu, 100 kHz
//  steps) in the strip above the radiotext where PTY and PS were; PTY, PI and
//  PS move up into the frequency field, the boxes SQ / US / CN / MP take the
//  place of the big level number. The frequency itself is shown big while
//  tuning (2.5 s after the last change), and always in the corner of the
//  spectrum together with the level.
//  A refresh measures the whole band with the tuner's AF check (the same as
//  the "Спектр FM"), about half a second with the audio muted, then tunes
//  back: on a tap on the spectrum and every 30 s / 1 min / 5 min (Меню ->
//  "Спектр FM и AM" -> "На главном экране"). Not while tuning, in menus, with
//  the screen off or XDR-GTK connected. The column of the station itself
//  follows its level all the time.
// ---------------------------------------------------------------------------
extern bool XDRGTKUSB, XDRGTKTCP;
extern byte unit, rdsqualityold;
extern unsigned int ConverterSet;
extern char programTypePrevious[18];
extern String PIold, PSold, stationIDold;
bool msLayout = false;                       // the main screen is drawn with the spectrum
#define MS_X0 1
#define MS_W 318
#define MS_YT 161
#define MS_H 55                              // 161 .. 215 (the line at 217 stays)
#define MS_MAXN 260
#define MS_LBL_W 112                         // label in the top left corner
#define MS_LBL_H 17
static int16_t msLev[MS_MAXN];
static int16_t msPrev[MS_MAXN];             // v1.4.1: the sweep before (colour by change)
static bool msPrevHave = false;
static uint16_t msN = 0;
static unsigned int msLo = 0, msStepF = 10;
static bool msHave = false;                  // a sweep was made
static byte msView = 1;                      // 0 RDS block in the frequency field, 1 the frequency
static unsigned long msFreqT = 0, msSweepT = 0, msLiveT = 0, msBuildT = 0;
static int msCurX = -1;
static String msLblOld;
static uint16_t msGrad[MS_H];
static uint16_t msCol[MS_H];

static int msScaleDb() {
  static const byte db[4] = {60, 70, 80, 100};
  return db[x_msScale % 4];
}

static void msLoadSettings() {                // 0xFF (bytes added by v1.4) = default
  byte v;
  v = EEPROM.readByte(EE_BYTE_X_MSSTEP);  x_msStep = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_MSSCALE); x_msScale = (v < 4) ? v : 1;
  v = EEPROM.readByte(EE_BYTE_X_MSAUDIO); x_msAudio = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_MSCOLOR); x_msColor = (v <= 3) ? v : 0;
  v = EEPROM.readByte(EE_BYTE_X_MSGRID);  x_msGrid = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_MSFREQT); x_msFreqT = (v < 3) ? v : 1;
  v = EEPROM.readByte(EE_BYTE_X_MSLABEL); x_msLabel = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_MSKNOB);  x_msKnob = (v == 1) ? 1 : 0;
}

static void msSaveSettings() {
  EEPROM.writeByte(EE_BYTE_X_MAINSPEC, x_mainSpec);
  EEPROM.writeByte(EE_BYTE_X_MSSTEP, x_msStep);
  EEPROM.writeByte(EE_BYTE_X_MSSCALE, x_msScale);
  EEPROM.writeByte(EE_BYTE_X_MSAUDIO, x_msAudio);
  EEPROM.writeByte(EE_BYTE_X_MSCOLOR, x_msColor);
  EEPROM.writeByte(EE_BYTE_X_MSGRID, x_msGrid);
  EEPROM.writeByte(EE_BYTE_X_MSFREQT, x_msFreqT);
  EEPROM.writeByte(EE_BYTE_X_MSLABEL, x_msLabel);
  EEPROM.writeByte(EE_BYTE_X_MSKNOB, x_msKnob);
  EEPROM.commit();
}

static void msDefaultsWrite() {               // the mode stays as it is
  EEPROM.writeByte(EE_BYTE_X_MSSTEP, 0);
  EEPROM.writeByte(EE_BYTE_X_MSSCALE, 1);
  EEPROM.writeByte(EE_BYTE_X_MSAUDIO, 0);
  EEPROM.writeByte(EE_BYTE_X_MSCOLOR, 0);
  EEPROM.writeByte(EE_BYTE_X_MSGRID, 0);
  EEPROM.writeByte(EE_BYTE_X_MSFREQT, 1);
  EEPROM.writeByte(EE_BYTE_X_MSLABEL, 0);
  EEPROM.writeByte(EE_BYTE_X_MSKNOB, 0);
}

// v1.4.1: 0 by level, 1 theme, 2 fill by change, 3 columns by change (as in the FM spectrum)
static const char *msColorName() {
  switch (x_msColor) {
    case 1: return TR("цвета темы", "theme");
    case 2: return TR("заливка, изменения", "fill, changes");
    case 3: return TR("столбцы, изменения", "columns, changes");
    default: return TR("по уровню", "by level");
  }
}

static void msColorHint() {
  if (x_msColor >= 2) {
    marksHint(2);                            // the same colours as "Сравнение: цвет изменений"
    return;
  }
  popupClearNotes();
  if (x_msColor == 1) popupNote(TR("Цвета вашей темы", "The colours of your theme"), nullptr, SecondaryColor, SecondaryColorSmooth);
  else popupNote(TR("Синий - слабый, жёлтый, красный - сильный", "Blue = weak, yellow, red = strong"), nullptr, SecondaryColor, SecondaryColorSmooth);
}

static unsigned long msFreqHold() {
  return x_msFreqT == 0 ? 1000UL : (x_msFreqT == 2 ? 5000UL : 2500UL);
}

bool extrasMsKnobRefresh() {
  return msLayout && band == BAND_FM && x_msKnob == 0;
}

static const char *mainSpecName(byte v) {
  switch (v) {
    case 1: return TR("по касанию", "on a tap");
    case 2: return TR("раз в 30 с", "every 30 s");
    case 3: return TR("раз в минуту", "every minute");
    case 4: return TR("раз в 5 мин", "every 5 min");
    default: return txtOff();
  }
}

static unsigned long msInterval() {
  switch (x_mainSpec) {
    case 2: return 30000UL;
    case 3: return 60000UL;
    case 4: return 300000UL;
    default: return 0;
  }
}

bool extrasMsWanted() {
  return x_mainSpec != 0 && band == BAND_FM;
}

bool extrasMsHideRds() {
  return msLayout && msView == 1;
}

static bool msIdle() {
  return msLayout && !menu && !screenmute && !seek && !scandxmode && !BWtune && !freqkeypadtune && !freqBandPicker &&
         !advancedRDS && !afscreen && !rdsstatscreen && !spectrumActive && !bigClockActive && !monActive && !qmActive &&
         !x_keyLocked && freq_in == 0 && band == BAND_FM;
}

static void msSetRange() {
  unsigned int lo = LowEdgeSet * 10, hi = HighEdgeSet * 10;
  if (hi <= lo) hi = lo + 10;
  unsigned int step = x_msStep ? 20 : 10;
  while ((hi - lo) / step + 1 > MS_MAXN) step += 10;
  if (lo != msLo || step != msStepF || (uint16_t)((hi - lo) / step + 1) != msN) {
    msLo = lo;
    msStepF = step;
    msN = (hi - lo) / step + 1;
    msHave = false;
    msPrevHave = false;
    for (uint16_t i = 0; i < msN; i++) msLev[i] = 0;
  }
}

static int msCenterX(uint16_t i) {
  return MS_X0 + (msN > 1 ? (int32_t)i * (MS_W - 1) / (msN - 1) : 0);
}

static int16_t msArrAtX(const int16_t *a, int x) {
  if (msN < 2) return a[0];
  int32_t num = (int32_t)(x - MS_X0) * (msN - 1);
  int32_t i = num / (MS_W - 1);
  if (i < 0) return a[0];
  if (i >= msN - 1) return a[msN - 1];
  int ca = msCenterX(i), cb = msCenterX(i + 1);
  if (cb <= ca) return a[i];
  return a[i] + (int32_t)(a[i + 1] - a[i]) * (x - ca) / (cb - ca);
}

static int16_t msLevAtX(int x) {
  return msArrAtX(msLev, x);
}

// v1.4.1: the point a pixel column belongs to (columns view)
static uint16_t msNearest(int x) {
  if (msN < 2) return 0;
  int32_t i = ((int32_t)(x - MS_X0) * (msN - 1) + (MS_W - 1) / 2) / (MS_W - 1);
  if (i < 0) i = 0;
  if (i >= msN) i = msN - 1;
  return (uint16_t)i;
}

static int msLevRow(int16_t lev) {          // row of the top of the fill (0 = top, MS_H = empty)
  if (lev <= 0) return MS_H;
  int top = msScaleDb() * 10;
  int h = (int32_t)lev * MS_H / top;         // 0 .. the scale
  if (h > MS_H) h = MS_H;
  return MS_H - h;
}

static void msDrawX(int x) {
  if (x < MS_X0 || x >= MS_X0 + MS_W) return;
  for (int r = 0; r < MS_H; r++) msCol[r] = BackgroundColor;
  if (!x_msGrid && (x & 3) == 0) {           // faint grid every 20 dBuV
    for (int g = 200; g < msScaleDb() * 10; g += 200) {
      int r = msLevRow(g);
      if (r >= 0 && r < MS_H) msCol[r] = mix565(BackgroundColor, GreyoutColor, 160);
    }
  }
  if (msHave && x_msColor == 3) {           // v1.4.1: columns, colour by change (like the FM spectrum)
    uint16_t i = msNearest(x);
    bool gap = (msN > 1 && (MS_W - 1) / (msN - 1) >= 3 && x + 1 < MS_X0 + MS_W && msNearest(x + 1) != i);
    if (!gap) {
      int yt = msLevRow(msLev[i]);
      uint16_t col = spTrendColor(spTrend(msLev[i], msPrevHave ? msPrev[i] : SP_NONE), spBaseColor());
      for (int r = yt; r < MS_H; r++) msCol[r] = col;
    }
  } else if (msHave) {
    int16_t lev = msLevAtX(x);
    int yt = msLevRow(lev);
    if (x_msColor == 2) {                    // v1.4.1: fill, colour by change: theme colour = as before,
      uint16_t col = spTrendColor(spTrend(lev, msPrevHave ? msArrAtX(msPrev, x) : SP_NONE), spBaseColor());   // green up, red down, blue new
      for (int r = yt; r < MS_H; r++) msCol[r] = col;
    } else {
      for (int r = yt; r < MS_H; r++) msCol[r] = msGrad[r];
    }
    if (yt < MS_H) {                         // white outline towards the left neighbour
      int yp = (x > MS_X0) ? msLevRow(msLevAtX(x - 1)) : yt;
      if (yp >= MS_H) yp = yt;
      for (int r = min(yt, yp); r <= max(yt, yp) && r < MS_H; r++) msCol[r] = 0xFFFF;
    }
  }
  if (x == msCurX) for (int r = 0; r < MS_H; r++) msCol[r] = (r & 1) ? FreqColor : msCol[r];
  int r0 = (!x_msLabel && x < MS_X0 + MS_LBL_W) ? MS_LBL_H : 0;   // the label corner is kept free
  tft.pushImage(x, MS_YT + r0, 1, MS_H - r0, msCol + r0);
}

static void msDrawAll() {
  for (int x = MS_X0; x < MS_X0 + MS_W; x++) msDrawX(x);
}

static int msLevelUnits(int lev) {           // 0.1 dBuV -> the unit of the menu
  if (unit == 1) return ((lev * 100) + 10875) / 1000;
  if (unit == 2) return (int)round((float(lev) / 10.0 - 10.0 * log10(75) - 90.0));
  return lev / 10;
}

static void msLabel(bool force) {
  if (x_msLabel) return;
  unsigned int f = frequency + ConverterSet * 100;
  String t = String(f / 100) + "." + (f % 100 < 10 ? "0" : "") + String(f % 100) + "  " + String(msLevelUnits(SStatus)) + " " + unitString[unit];
  if (!force && t == msLblOld) return;
  msLblOld = t;
  tft.fillRect(MS_X0, MS_YT, MS_LBL_W, MS_LBL_H, BackgroundColor);
  tftPrint(ALEFT, t, MS_X0 + 2, MS_YT + 1, FreqColor, FreqColorSmooth, 16);
}

static void msCursor() {
  int nx = -1;
  if (frequency >= msLo && frequency <= msLo + (msN - 1) * msStepF && msN > 1)
    nx = MS_X0 + (int32_t)(frequency - msLo) * (MS_W - 1) / ((msN - 1) * msStepF);
  if (nx == msCurX) return;
  int ox = msCurX;
  msCurX = nx;
  if (ox >= 0) msDrawX(ox);
  if (nx >= 0) msDrawX(nx);
}

// the level of the station itself into its point (between two sweeps)
static void msLive() {
  if (!msHave || msN == 0 || frequency < msLo) return;
  uint32_t i = (frequency - msLo + msStepF / 2) / msStepF;
  if (i >= msN) return;
  int16_t lev = SStatus < 0 ? 0 : SStatus;
  if (abs(lev - msLev[i]) < 10) return;
  msLev[i] = lev;
  int xa = msCenterX(i > 0 ? i - 1 : 0), xb = msCenterX(i + 1 < msN ? i + 1 : i);
  for (int x = xa; x <= xb; x++) msDrawX(x);
}

static void msSweep() {
  if (msN == 0) return;
  bool wasMuted = radio.mute;
  if (!wasMuted && !x_msAudio) radio.setMute();
  if (msHave) {                              // v1.4.1: kept for the colour by change
    memcpy(msPrev, msLev, msN * sizeof(int16_t));
    msPrevHave = true;
  }
  for (uint16_t i = 0; i < msN; i++) {
    unsigned int f = msLo + i * msStepF;
    unsigned int d = (f > frequency) ? f - frequency : frequency - f;
    if (d * 2 < msStepF) msLev[i] = SStatus < 0 ? 0 : SStatus;   // the station itself: no AF check on it
    else {
      int16_t lev = spMeasureFM(f);
      msLev[i] = lev < 0 ? 0 : lev;
    }
  }
  radio.SetFreq(frequency);                  // the AF checks leave the quality data of the last one
  if (!wasMuted && !x_msAudio && !SQ && !x_userMute) radio.setUnMute();
  msHave = true;
  msSweepT = millis();
  tuningtimer = millis();
  msDrawAll();
  msLabel(true);
}

// BuildDisplay(): draw the spectrum strip (the data is kept)
void extrasMsBuild() {
  if (!msLayout) return;
  for (int r = 0; r < MS_H; r++) {
    int t = (int32_t)(MS_H - 1 - r) * 1023 / (MS_H - 1);
    msGrad[r] = x_msColor ? mix565(mix565(BackgroundColor, InsignificantColor, 110), FreqColor, (uint8_t)(t / 4)) : spGradColor(t);
  }
  msSetRange();
  msCurX = -1;
  msView = 1;
  msFreqT = millis();
  msBuildT = millis();
  msDrawAll();
  msCursor();
  msLabel(true);
}

// ShowFreq() / ShowNum(): the frequency field shows the frequency (2.5 s)
bool extrasMsShowFreq() {
  if (!msLayout) return true;
  msView = 1;
  msFreqT = millis();
  return true;
}

void extrasMsTap() {
  if (!msLayout || band != BAND_FM) return;
  extrasClick(false);
  msSweep();
}

// the station has a name to show in the field: RDS PS (or the cell name)
static bool msHasName() {
  String n;
  if (extrasCellNameShown(n)) return true;
  n = radio.rds.stationName;
  n.trim();
  return n.length() > 0;
}

// the big frequency in the field (like ShowFreq(0), without its side effects)
static void msDrawFreq() {
  unsigned int f = frequency + ConverterSet * 100;
  FrequencySprite.loadFont(freqFontData());
  FrequencySprite.fillSprite(BackgroundColor);
  FrequencySprite.setTextDatum(TR_DATUM);
  FrequencySprite.setTextColor(FreqColor, FreqColorSmooth, false);
  FrequencySprite.drawString(String(f / 100) + "." + (f % 100 < 10 ? "0" : "") + String(f % 100) + " ", 218, -6);
  FrequencySprite.pushSprite(46, 46);
  FrequencySprite.unloadFont();
}

// knob held 1 s on the main screen with the spectrum: refresh it
bool extrasMsHold(int pin) {
  if (!extrasMsKnobRefresh()) return false;
  unsigned long t0 = millis();
  while (digitalRead(pin) == LOW && millis() - t0 < 1000) delay(10);
  if (digitalRead(pin) != LOW) return false;  // a short press: the usual action
  msSweep();
  while (digitalRead(pin) == LOW) delay(20);
  return true;
}

static void msStep() {
  if (!msLayout) return;
  if (band != BAND_FM) return;
  unsigned long now = millis();
  if (!msIdle()) return;
  msCursor();
  if (now - msLiveT >= 500) {
    msLiveT = now;
    msLive();
    msLabel(false);
  }
  // back to the RDS block after tuning - only when the station has a name
  // (without RDS the frequency stays); and back to the frequency if it is gone
  static unsigned long nameT = 0;
  static bool named = false;
  if (now - nameT >= 250) {
    nameT = now;
    named = msHasName();
  }
  if (msView == 0 && !named) {
    msView = 1;
    msFreqT = now - msFreqHold();
    msDrawFreq();
  }
  if (msView == 1 && now - msFreqT > msFreqHold() && named) {
    msView = 0;
    tft.fillRect(46, 46, 200, 50, BackgroundColor);
    PSold = " ";
    programTypePrevious[0] = 0;
    PIold = " ";
    stationIDold = " ";
    rdsqualityold = 255;
  }
  // automatic refresh (and the first picture)
  if (XDRGTKUSB || XDRGTKTCP) return;
  if (now - tuningtimer < 3000 || now - msBuildT < 1500) return;
  unsigned long iv = msInterval();
  if (!msHave || (iv && now - msSweepT >= iv)) msSweep();
}

// ---------------------------------------------------------------------------
//  Big clock: full screen 7-segment clock with date, alarm and station.
//  Any key, the knob or a tap closes it; a long touch opens the quick menu.
// ---------------------------------------------------------------------------
#define BC_Y 40
#define BC_H 112
#define BC_W 62
#define BC_T 12
#define BC_BAR 164

static int bcOldMin = -3, bcOldSec = -1;
static String bcOldTopL, bcOldTopR, bcOldStation, bcOldL2;
static unsigned long bcTimer = 0;
static void drawSnowflake(int x, int y, int r, uint16_t color);
static const uint8_t seg7[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};   // bit 0 = a ... bit 6 = g

static void bcDigit(int x, int d, uint16_t on, uint16_t off) {
  const int y = BC_Y, w = BC_W, h = BC_H, t = BC_T, g = 2, hh = BC_H / 2, r = BC_T / 2;
  uint8_t m = (d >= 0 && d <= 9) ? seg7[d] : 0x40;            // "-" when the time is unknown
  int hw = w - t - 2 * g, vh = hh - t / 2 - 2 * g;
  tft.fillRoundRect(x + t / 2 + g, y, hw, t, r, (m & 0x01) ? on : off);                // a
  tft.fillRoundRect(x + w - t, y + t / 2 + g, t, vh, r, (m & 0x02) ? on : off);         // b
  tft.fillRoundRect(x + w - t, y + hh + g, t, vh, r, (m & 0x04) ? on : off);            // c
  tft.fillRoundRect(x + t / 2 + g, y + h - t, hw, t, r, (m & 0x08) ? on : off);         // d
  tft.fillRoundRect(x, y + hh + g, t, vh, r, (m & 0x10) ? on : off);                    // e
  tft.fillRoundRect(x, y + t / 2 + g, t, vh, r, (m & 0x20) ? on : off);                 // f
  tft.fillRoundRect(x + t / 2 + g, y + hh - t / 2, hw, t, r, (m & 0x40) ? on : off);    // g
}

static String bcDateText(const struct tm &tmv) {
  static const char* const wdRU[7] = {"Воскресенье", "Понедельник", "Вторник", "Среда", "Четверг", "Пятница", "Суббота"};
  static const char* const wdEN[7] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
  static const char* const moRU[12] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля", "августа", "сентября", "октября", "ноября", "декабря"};
  static const char* const moEN[12] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
  int wd = tmv.tm_wday % 7, mo = tmv.tm_mon % 12;
  return String(RU() ? wdRU[wd] : wdEN[wd]) + ", " + String(tmv.tm_mday) + " " + (RU() ? moRU[mo] : moEN[mo]);
}

static void bigClockUpdate() {
  bool valid = clockValid();
  struct tm tmv;
  memset(&tmv, 0, sizeof(tmv));
  if (valid) {
    time_t utc = rtc.getEpoch();
    time_t lt = utc + localOffset(utc);
    localtime_r(&lt, &tmv);
  }
  uint16_t on = FreqColor, off = mix565(BackgroundColor, FreqColor, 24);

  // digits (only when the minute changed)
  int key = valid ? tmv.tm_hour * 60 + tmv.tm_min : -2;
  if (key != bcOldMin) {
    bcOldMin = key;
    bcDigit(8, valid ? tmv.tm_hour / 10 : -1, on, off);
    bcDigit(80, valid ? tmv.tm_hour % 10 : -1, on, off);
    bcDigit(178, valid ? tmv.tm_min / 10 : -1, on, off);
    bcDigit(250, valid ? tmv.tm_min % 10 : -1, on, off);
  }

  int sec = valid ? tmv.tm_sec : 0;
  if (sec == bcOldSec) return;
  bcOldSec = sec;

  // blinking colon and the seconds bar
  uint16_t colon = (!valid || (sec & 1) == 0) ? on : off;
  tft.fillRoundRect(154, BC_Y + 28, 12, 12, 3, colon);
  tft.fillRoundRect(154, BC_Y + BC_H - 40, 12, 12, 3, colon);
  if (x_clockSec && valid) {
    int w = sec * 304 / 59;
    tft.fillRect(8, BC_BAR, w, 4, SecondaryColor);
    tft.fillRect(8 + w, BC_BAR, 304 - w, 4, off);
  }

  // top line: date left, sleep timer / alarm right
  bool newYearMinute = valid && tmv.tm_mon == 0 && tmv.tm_mday == 1 && tmv.tm_hour == 0 && tmv.tm_min == 0;
  bool svNY = valid && ((tmv.tm_mon == 11 && tmv.tm_mday >= 31) || (tmv.tm_mon == 0 && tmv.tm_mday == 1));
  bool svXmas = valid && tmv.tm_mon == 0 && tmv.tm_mday == 7;
  String tl = !valid ? String(TR("Часы не установлены", "Clock is not set")) :
              (newYearMinute || svNY) ? String(TR("С Новым годом!", "Happy New Year!")) :
              svXmas ? String(TR("С Рождеством!", "Merry Christmas!")) : bcDateText(tmv);
  String ta = x_alarmOn ? two(x_alarmHour) + ":" + two(x_alarmMin) : String("");
  String ts = sleepEnd ? String(TR("Сон ", "Off ")) + String(sleepMinutesLeft()) + TR("м", "m") : String("");
  String tr = ts + "|" + ta;
  if (tl != bcOldTopL || tr != bcOldTopR) {
    bcOldTopL = tl;
    bcOldTopR = tr;
    tft.fillRect(0, 0, 320, 30, BackgroundColor);
    tftPrint(ALEFT, tl, 8, 8, ActiveColor, ActiveColorSmooth, 16);
    int xr = 316;
    if (ta.length()) {                       // alarm time with the bell in front
      tftPrint(ARIGHT, ta, xr, 8, PrimaryColor, PrimaryColorSmooth, 16);
      xr -= 31 + 12;
      tft.drawBitmap(xr, 11, bellIcon, 8, 8, PrimaryColor);
      xr -= 8;
    }
    if (ts.length()) tftPrint(ARIGHT, ts, xr, 8, SecondaryColor, SecondaryColorSmooth, 16);
    if (valid && (tmv.tm_mon == 11 || tmv.tm_mon == 0)) drawSnowflake(306, 34, 4, GreyoutColor);
  }

  // station: RDS name (or frequency) and a second line
  String ps = stationDisplayName();          // v1.4: cell name for stations without RDS (or as the option says)
  String f = freqText(band, bandFrequency(band), true);
  String l1 = ps.length() ? ps : f;
  int16_t lev = SStatus < 0 ? 0 : SStatus;
  String l2 = (ps.length() ? f : String(bandName(band))) + " · " + String(lev / 10) + " dBµV";
  if (x_userMute) l2 += TR(" · без звука", " · muted");
  else if (band < BAND_GAP) l2 += (StereoToggle && radio.getStereoStatus()) ? " · ST" : " · MONO";
  else l2 += String(" · ") + bandName(band);
  if (l1 != bcOldStation) {
    bcOldStation = l1;
    tft.fillRect(0, 172, 320, 36, BackgroundColor);
    tftPrint(ACENTER, l1, 160, 176, ps.length() ? RDSColor : ActiveColor, ps.length() ? RDSColorSmooth : ActiveColorSmooth, 28);
    }
  if (l2 != bcOldL2) {
    bcOldL2 = l2;
    tft.fillRect(0, 208, 320, 32, BackgroundColor);
    tftPrint(ACENTER, l2, 160, 212, SecondaryColor, SecondaryColorSmooth, 16);
  }
}

static void bigClockDraw(bool full) {
  if (full) {
    tft.fillScreen(BackgroundColor);
    bcOldMin = -3;
    bcOldSec = -1;
    bcOldTopL = "\x01";
    bcOldTopR = "\x01";
    bcOldStation = "\x01";
    bcOldL2 = "\x01";
  }
  bigClockUpdate();
}

static void bigClockOpen() {
  if (bigClockActive) return;
  if (qmActive) qmClose(false);
  spCloseQuiet();
  // v1.3.1: opened over the screensaver, the clock takes the screen back at the
  // normal brightness (the night mode still dims it). Left at the screensaver's
  // 1 % it was there but could not be seen; a switched off panel showed nothing.
  bool wake = screensavertriggered;
  if (wake) {
    if (screenmute) {
      screenmute = false;
      tft.writecommand(0x11);                // panel out of sleep
      delay(120);
    }
    screensavertriggered = false;
  }
  bigClockActive = true;
  menu = true;
  menuopen = false;
  bcTimer = millis();
  bigClockDraw(true);
  if (wake) setBacklightPWM(backlightFull());
}

static void bigClockClose(bool redraw) {
  if (!bigClockActive) return;
  bigClockActive = false;
  tottimer = millis();                       // the idle timer starts again
  screensavertimer = millis();
  if (screensavertriggered && !screenmute) WakeToSleep(false);   // (the clock clears the screensaver when it opens)
  if (redraw) endMenuKeepRDS();
}

static void bigClockStep() {
  if (band < BAND_GAP && millis() - tuningtimer >= 200) radio.readRDS(showrdserrors);
  if (millis() - bcTimer >= 200) {
    bcTimer = millis();
    bigClockUpdate();
  }
}

// ---------------------------------------------------------------------------
//  Signal monitor (build 21): the level of the tuned station as a big number,
//  a bar with the maximum, and a graph over 1 / 5 / 30 minutes - to aim an
//  antenna, or to watch fading and tropospheric openings.
//  Knob = tune, knob press / Enter / tap = reset (max, min, graph),
//  BW = time window, MODE / BAND / "ВЫХОД" = back.
//  Main menu -> "SverTEF MOD" -> "Монитор сигнала", or an assigned key.
// ---------------------------------------------------------------------------
#define MON_X0   24
#define MON_W    292
#define MON_YT   122
#define MON_YB   212                         // graph: MON_YT .. MON_YB - 1
#define MON_LMAX 800                         // 80 dBuV full scale
static int16_t monHist[MON_W];
static uint16_t monN = 0;
static byte monWin = 1;                      // 0: 1 min, 1: 5 min, 2: 30 min
static const byte monWinMin[] = {1, 5, 30};
static int32_t monAcc = 0;
static uint16_t monAccN = 0;
static unsigned long monReadT = 0, monSampT = 0, monRdsT = 0, monDrawT = 0;
static int16_t monNow = SP_NONE, monMax = SP_NONE, monMin = SP_NONE;
static int monQ = 0;                         // FM: noise / multipath, 0.1 %, smoothed
static uint16_t monUSN = 0, monWAM = 0;
static int monOldNum = -32000;
static String monOldTop, monOldInfo, monOldInfo2;

static bool monAM() {
  return band > BAND_GAP;
}

static bool monRead(int16_t &lev) {
  if (monAM()) {
    int16_t l = 0, off = 0;
    uint16_t noise = 0, cc = 0, bw = 0, mod = 0;
    int8_t snr = 0;
    radio.getStatusAM(l, noise, cc, off, bw, mod, snr);
    lev = l;
    monUSN = monWAM = 0;
    return true;
  }
  uint16_t status = 0, usn = 0, wam = 0, bw = 0, mod = 0;
  int16_t l = 0, off = 0;
  int8_t snr = 0;
  devTEF_Radio_Get_Quality_Status(&status, &l, &usn, &wam, &off, &bw, &mod, &snr);
  if ((status & 0x8000) || (status & 0x3FF) < 20) return false;
  lev = l;
  monUSN = usn;
  monWAM = wam;
  return true;
}

static int monY(int16_t v) {
  if (v < 0) v = 0;
  if (v > MON_LMAX) v = MON_LMAX;
  return MON_YB - (int)((int32_t)v * (MON_YB - MON_YT) / MON_LMAX);
}

static uint16_t monColor(int16_t v) {
  if (v >= 600) return SignificantColor;
  if (v >= 400) return PrimaryColor;
  if (v >= 150) return InsignificantColor;
  return GreyoutColor;
}

static void monDrawCol(int x) {
  int i = (int)monN - MON_W + x;
  int16_t v = (i >= 0) ? monHist[i] : SP_NONE;
  int yt = (v != SP_NONE && v > 0) ? monY(v) : MON_YB;
  int X = MON_X0 + x;
  if (yt > MON_YT) tft.drawFastVLine(X, MON_YT, yt - MON_YT, BackgroundColor);
  if (yt < MON_YB) {
    tft.drawFastVLine(X, yt, MON_YB - yt, monColor(v));
    tft.drawPixel(X, yt, ActiveColor);                      // outline
  }
  if ((x & 3) == 0) {                                       // grid every 20 dB
    for (int g = 200; g < MON_LMAX; g += 200) {
      int y = monY(g);
      if (y < yt) tft.drawPixel(X, y, GreyoutColor);
    }
  }
  if (monMax != SP_NONE && x % 3 == 0) {                    // dotted line: the maximum
    int y = monY(monMax);
    if (y < yt && y > MON_YT) tft.drawPixel(X, y, SecondaryColor);
  }
}

static void monDrawGraph() {
  for (int x = 0; x < MON_W; x++) monDrawCol(x);
}

static String monDb(int16_t v) {
  if (v == SP_NONE) return "--";
  if (v < 0) v = 0;
  return String(v / 10) + "." + String(v % 10);
}

static void monDrawTop() {
  bool touch = (hardwaremodel == PORTABLE_TOUCH_ILI9341);
  tft.fillRect(1, 1, 318, 26, BackgroundColor);
  tftPrint(ALEFT, TR("МОНИТОР СИГНАЛА", "SIGNAL MONITOR"), 6, 6, PrimaryColor, PrimaryColorSmooth, 16);
  if (touch) {
    uiButton(tft, 236, 3, 80, 22);
    tftPrint(ACENTER, TR("ВЫХОД", "EXIT"), 276, 6, uiOnFrameColor(), ui_bMid, 16);
  } else {
    tftPrint(ARIGHT, TR("MODE - выход", "MODE - exit"), 314, 6, SecondaryColor, SecondaryColorSmooth, 16);
  }
}

static void monDrawLabels() {
  tft.fillRect(1, MON_YB + 1, 318, 238 - MON_YB, BackgroundColor);
  tftPrint(ALEFT, String("-") + String(monWinMin[monWin]) + TR(" мин", " min"), MON_X0, SP_LABELY, ActiveColor, ActiveColorSmooth, 16);
  tftPrint(ACENTER, TR("BW окно, ручка - частота", "BW window, knob tunes"), MON_X0 + MON_W / 2, SP_LABELY, GreyoutColor, BackgroundColor, 16);
  tftPrint(ARIGHT, TR("сейчас", "now"), MON_X0 + MON_W, SP_LABELY, ActiveColor, ActiveColorSmooth, 16);
}

static void monDrawPanel(bool force) {
  // big level number
  int num = (monNow == SP_NONE) ? -1 : max(0, (int)monNow);
  if (force || num != monOldNum) {
    monOldNum = num;
    drawBigFrequency(num < 0 ? String("") : monDb(num), 4, 28, FreqColor, FreqColorSmooth);
    tft.fillRect(206, 30, 50, 18, BackgroundColor);
    tftPrint(ALEFT, "dBμV", 208, 32, ActiveColor, ActiveColorSmooth, 16);
  }
  // station: frequency and RDS name
  String ps = stationDisplayName();          // v1.4: also the cell name
  String top = freqText(band, bandFrequency(band), true) + "|" + ps;
  if (force || top != monOldTop) {
    monOldTop = top;
    tft.fillRect(222, 50, 96, 30, BackgroundColor);
    tftPrint(ARIGHT, freqText(band, bandFrequency(band), true), 314, 50, ActiveColor, ActiveColorSmooth, 16);
    if (ps.length()) tftPrint(ARIGHT, ps, 314, 64, RDSColor, RDSColorSmooth, 16);
  }
  // bar with the maximum
  int lev = (monNow == SP_NONE) ? 0 : constrain(monNow / 10, 0, 80);
  int w = lev * 312 / 80;
  tft.fillRect(4, 82, w, 5, monColor(lev * 10));
  tft.fillRect(4 + w, 82, 312 - w, 5, GreyoutColor);
  if (monMax != SP_NONE) {
    int xm = 4 + constrain(monMax / 10, 0, 80) * 312 / 80;
    tft.fillRect(min(xm, 313), 80, 3, 9, SecondaryColor);
  }
  // max / min, rating, noise
  monQ = (monQ * 3 + max(monUSN, monWAM)) / 4;
  int8_t r = -1;
  if (monNow != SP_NONE) {
    static const int16_t fm[] = {150, 300, 450}, am[] = {200, 350, 500};
    const int16_t *t = monAM() ? am : fm;
    r = 0;
    for (int k = 0; k < 3; k++) if (monNow >= t[k]) r = k + 1;
    if (!monAM()) {
      if (monQ > 400) r -= 2; else if (monQ > 250) r -= 1;
      if (r < 0) r = 0;
    }
  }
  String info = String(TR("макс ", "max ")) + monDb(monMax) + TR("   мин ", "   min ") + monDb(monMin) + "|" + String(r);
  if (force || info != monOldInfo) {
    monOldInfo = info;
    tft.fillRect(4, 90, 314, 16, BackgroundColor);
    tftPrint(ALEFT, String(TR("макс ", "max ")) + monDb(monMax) + TR("   мин ", "   min ") + monDb(monMin), 6, 90, ActiveColor, ActiveColorSmooth, 16);
    if (r >= 0) {
      static const char* const ru[] = {"плохой", "средний", "хороший", "отличный"};
      static const char* const en[] = {"poor", "fair", "good", "excellent"};
      static const uint16_t col[] = {0xE8A4, 0xFD20, 0x8EA9, 0x2F2B};
      tftPrint(ARIGHT, RU() ? ru[r] : en[r], 314, 90, col[r], BackgroundColor, 16);
    }
  }
  String info2 = monAM() ? String("") : String(TR("шум ", "noise ")) + String(monUSN / 10) + TR(" %   отражения ", " %   multipath ") + String(monWAM / 10) + " %";
  if (force || info2 != monOldInfo2) {
    monOldInfo2 = info2;
    tft.fillRect(4, 104, 314, 16, BackgroundColor);
    if (info2.length()) tftPrint(ALEFT, info2, 6, 104, SecondaryColor, SecondaryColorSmooth, 16);
  }
}

static void monReset() {
  monN = 0;
  monAcc = 0;
  monAccN = 0;
  monNow = monMax = monMin = SP_NONE;
  monQ = 0;
  monSampT = millis();
}

static void monDrawAll() {
  tft.fillScreen(BackgroundColor);
  tft.drawRect(0, 0, 320, 240, FrameColor);
  tft.drawLine(0, 27, 320, 27, FrameColor);
  tft.drawLine(0, MON_YT - 2, 320, MON_YT - 2, FrameColor);
  for (int g = 200; g < MON_LMAX; g += 200) tftPrint(ARIGHT, String(g / 10), MON_X0 - 3, monY(g) - 7, SecondaryColor, SecondaryColorSmooth, 16);
  monDrawTop();
  monDrawLabels();
  monOldTop = "\x01";
  monDrawPanel(true);
  monDrawGraph();
}

static void monOpen() {
  if (monActive) return;
  if (qmActive) qmClose(false);
  if (bigClockActive) bigClockClose(false);
  spCloseQuiet();
  monActive = true;
  menu = true;
  menuopen = false;
  monReset();
  monDrawAll();
}

static void monClose(bool redraw) {
  if (!monActive) return;
  monActive = false;
  tottimer = millis();
  if (redraw) endMenuKeepRDS();
}

static void monTune(bool up) {
  if (up) TuneUp(); else TuneDown();
  radio.clearRDS(fullsearchrds);            // v1.4: another station - RDS from scratch
  store = true;
  tuningtimer = millis();
  monReset();
  monDrawPanel(true);
  monDrawGraph();
}

static void monResetNow() {
  monReset();
  monDrawPanel(true);
  monDrawGraph();
}

static void monNextWindow() {
  monWin = (monWin + 1) % 3;
  monReset();
  monDrawLabels();
  monDrawGraph();
}

static void monTouch(uint16_t x, uint16_t y) {
  if (y < 28 && x > 220) monClose(true);
  else monResetNow();
}

static void monStep() {
  unsigned long now = millis();
  if (!monAM() && now - tuningtimer >= 200 && now - monRdsT >= 50) {
    monRdsT = now;
    radio.readRDS(showrdserrors);
  }
  if (now - monReadT >= 100) {
    monReadT = now;
    int16_t l;
    if (now - tuningtimer >= 150 && monRead(l)) {
      monNow = (monNow == SP_NONE) ? l : (monNow * 2 + l) / 3;
      if (monMax == SP_NONE || l > monMax) monMax = l;
      if (monMin == SP_NONE || l < monMin) monMin = l;
      monAcc += l;
      monAccN++;
    }
  }
  unsigned long iv = (unsigned long)monWinMin[monWin] * 60000UL / MON_W;
  if (now - monSampT >= iv) {
    monSampT = now;
    int16_t v = monAccN ? (int16_t)(monAcc / monAccN) : SP_NONE;
    monAcc = 0;
    monAccN = 0;
    if (monN < MON_W) {
      monHist[monN++] = v;
    } else {
      memmove(monHist, monHist + 1, (MON_W - 1) * sizeof(int16_t));
      monHist[MON_W - 1] = v;
    }
    monDrawGraph();
  }
  if (now - monDrawT >= 250) {
    monDrawT = now;
    monDrawPanel(false);
  }
}

// ---------------------------------------------------------------------------
//  Quick menu: long touch anywhere, or long press of key 0. Two pages.
// ---------------------------------------------------------------------------
enum {
  QM_VOLDN = 0, QM_VOL, QM_VOLUP,
  QM_BRIGHT, QM_SQUELCH, QM_STEREO,
  QM_DXH, QM_BAND, QM_NIGHT,          // v1.4.1: DX hunter (the bandwidth button never worked; BW key / key action)
  QM_SLEEP, QM_SPECTRUM, QM_MORE,
  QM_MUTE, QM_PREV, QM_SOUND,          // page 2
  QM_THEME, QM_CLOCK, QM_STORE,
  QM_LOCK, QM_SCREENOFF, QM_STANDBY,
  QM_RDS, QM_MENU, QM_BACK,
  QM_TOTAL
};
#define QM_PER_PAGE 12

static byte qmPage = 0;
static byte qmSel = 0;
static bool qmSquelchEdit = false;                       // position on the page
static const byte qmSleep[] = {0, 15, 30, 60, 90};

#define QM_X 6
#define QM_Y 30
#define QM_BTN_W 98                         // v1.4.1: was a macro named like the menu item QM_BW, so that button
#define QM_BTN_H 40                         // fell to "Назад < стр. 1" on page 1
#define QM_GX 4
#define QM_GY 4

static byte qmId(byte pos) {
  return qmPage * QM_PER_PAGE + pos;
}

static void qmRect(byte pos, int &x, int &y) {
  x = QM_X + 4 + (pos % 3) * (QM_BTN_W + QM_GX);
  y = QM_Y + 24 + (pos / 3) * (QM_BTN_H + QM_GY);
}

static const char* qmLabel(byte id) {
  switch (id) {
    case QM_VOLDN:
    case QM_VOL:
    case QM_VOLUP: return TR("Громкость", "Volume");
    case QM_BRIGHT: return TR("Яркость", "Brightness");
    case QM_SQUELCH: return TR("Шумодав", "Squelch");
    case QM_STEREO: return TR("Стерео", "Stereo");
    case QM_DXH: return TR("DX-охотник", "DX hunter");
    case QM_BAND: return TR("Диапазон", "Band");
    case QM_NIGHT: return TR("Ночь", "Night");
    case QM_SLEEP: return TR("Таймер сна", "Sleep timer");
    case QM_SPECTRUM: return TR("Спектр", "Spectrum");
    case QM_MORE: return TR("Ещё", "More");
    case QM_MUTE: return TR("Без звука", "Mute");
    case QM_PREV: return TR("Недавние", "Recent");
    case QM_SOUND: return TR("Звук", "Sound");
    case QM_THEME: return TR("Тема", "Theme");
    case QM_CLOCK: return TR("Часы", "Clock");
    case QM_STORE: return TR("В память", "Quick store");
    case QM_LOCK: return TR("Блокировка", "Key lock");
    case QM_SCREENOFF: return TR("Экран", "Screen");
    case QM_STANDBY: return TR("Ожидание", "Standby");
    case QM_RDS: return "RDS";
    case QM_MENU: return TR("Всё меню", "Full menu");
    default: return TR("Назад", "Back");
  }
}

static String qmValue(byte id) {
  switch (id) {
    case QM_VOLDN: return "-";
    case QM_VOLUP: return "+";
    case QM_VOL:
      if (x_userMute) return TR("без звука", "muted");
      return (VolSet > 0 ? "+" : "") + String(VolSet) + " dB";
    case QM_BRIGHT: return String(ContrastSet) + " %";
    case QM_SQUELCH:
      if (autosquelch) return TR("авто", "auto");
#ifdef DEEPELEC_DP_66X
      if (usesquelch) return String(x_sqLevel) + TR(" дБ", " dB");
#endif
      return usesquelch ? txtOn() : txtOff();
    case QM_STEREO:
      if (band > BAND_GAP) return "AM";
      return StereoToggle ? TR("стерео", "stereo") : TR("моно", "mono");
    case QM_DXH: return dxhCountText();
    case QM_BAND: return String(bandName(band)) + " >";
    case QM_NIGHT: return nightActive ? txtOn() : txtOff();
    case QM_SLEEP: return sleepEnd ? String(sleepMinutesLeft()) + TR(" мин", " min") : String(txtOff());
    case QM_SPECTRUM: return qmFromSpectrum ? TR("закрыть", "close") : TR("открыть", "open");
    case QM_MORE: return TR("стр. 2 >", "page 2 >");
    case QM_MUTE: return x_userMute ? TR("ВКЛ.", "ON") : txtOff();
    case QM_PREV: return prevText();
    case QM_SOUND: return soundName(x_sound);
    case QM_THEME: return Theme[CurrentTheme % THEME_COUNT];
    case QM_CLOCK: return TR("на весь экран", "full screen");
    case QM_STORE: return TR("без перезаписи", "no overwrite");
    case QM_LOCK: return TR("кнопок", "keys");
    case QM_SCREENOFF: return TR("погасить", "off");
    case QM_STANDBY: return TR("выключить", "power off");
    case QM_RDS: return band < BAND_GAP ? TR("подробно", "details") : "-";
    case QM_MENU: return TR("открыть", "open");
    default: return TR("< стр. 1", "< page 1");
  }
}

static void qmDrawButton(byte pos) {
  int x, y;
  qmRect(pos, x, y);
  byte id = qmId(pos);
  bool sel = (pos == qmSel);
  uiButton(tft, x, y, QM_BTN_W, QM_BTN_H);
  if (sel) {
    tft.drawRoundRect(x, y, QM_BTN_W, QM_BTN_H, 4, PrimaryColor);
    tft.drawRoundRect(x + 1, y + 1, QM_BTN_W - 2, QM_BTN_H - 2, 3, PrimaryColor);
  }
  if (id == QM_VOLDN || id == QM_VOLUP) {
    tftPrint(ACENTER, qmValue(id), x + QM_BTN_W / 2, y + 8, PrimaryColor, PrimaryColorSmooth, 28);
  } else {
    tftPrint(ACENTER, qmLabel(id), x + QM_BTN_W / 2, y + 5, ActiveColor, ActiveColorSmooth, 16);
    tftPrint(ACENTER, qmValue(id), x + QM_BTN_W / 2, y + 23, PrimaryColor, PrimaryColorSmooth, 16);
  }
}

static void qmDrawAll() {
  uiPanel(tft, QM_X - 2, QM_Y - 2, 312, 210, ui_qTop, ui_qMid, ui_qBot, ui_qBorder, 2);
  if (qmSquelchEdit) tftPrint(ALEFT, TR("Шумодав: колесо, OK - готово", "Squelch: wheel, OK - done"), QM_X + 6, QM_Y + 3, PrimaryColor, PrimaryColorSmooth, 16);
  else tftPrint(ALEFT, String(TR("Быстрое меню  ", "Quick menu  ")) + String(qmPage + 1) + "/2", QM_X + 6, QM_Y + 3, PrimaryColor, PrimaryColorSmooth, 16);
  tft.fillRoundRect(QM_X + 268, QM_Y + 1, 34, 20, 4, FrameColor);
  tftPrint(ACENTER, "X", QM_X + 285, QM_Y + 3, uiOnFrameColor(), FrameColor, 16);
  for (byte i = 0; i < QM_PER_PAGE; i++) qmDrawButton(i);
}

static void qmOpen() {
  if (qmActive) return;
  if (bigClockActive) bigClockClose(false);   // menu stays set, the quick menu takes over
  if (monActive) monClose(false);
  qmFromSpectrum = spectrumActive;
  if (qmFromSpectrum) spStopSweep();
  qmActive = true;
  qmPage = 0;
  qmSel = QM_VOL;
  qmSquelchEdit = false;
  menu = true;
  menuopen = false;
  qmDrawAll();
}

// close: back to the spectrum or to the radio screen
static void qmClose(bool redraw) {
  if (!qmActive) return;
  qmActive = false;
  qmSquelchEdit = false;
  EEPROM.writeByte(EE_BYTE_X_SQLEVEL, x_sqLevel);
  EEPROM.writeByte(EE_BYTE_VOLSET, VolSet);
  EEPROM.writeByte(EE_BYTE_CONTRASTSET, ContrastSet);
  EEPROM.writeByte(EE_BYTE_USESQUELCH, usesquelch);
  EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, autosquelch);
  EEPROM.commit();
  if (!redraw) return;
  if (qmFromSpectrum && spectrumActive) {
    spDrawFrame();
  } else {
    endMenuKeepRDS();
  }
}

// leave the quick menu and the spectrum, so the radio screen is shown
static void qmLeaveAll() {
  qmClose(false);
  if (spectrumActive) {
    spectrumExit();                         // goes through endMenu(): radio screen
  } else {
    endMenuKeepRDS();
  }
}

static void qmActivate(byte id) {
#ifdef DEEPELEC_DP_66X
  // A touch on another action also commits and leaves squelch editing.
  if (qmSquelchEdit && id != QM_SQUELCH) {
    EEPROM.writeByte(EE_BYTE_X_SQLEVEL, x_sqLevel);
    EEPROM.writeByte(EE_BYTE_USESQUELCH, usesquelch);
    EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, autosquelch);
    EEPROM.commit();
    qmSquelchEdit = false;
  }
#endif
  switch (id) {
    case QM_VOLDN:
    case QM_VOLUP: {
        VolSet = constrain(VolSet + (id == QM_VOLUP ? 1 : -1), -10, 10);
        alarmRamp = false;
        bool wasMuted = x_userMute;
        x_userMute = false;
        radio.setVolume(VolSet);
        if (wasMuted) {
          bellDirty = true;
          if (qmPage == 1) qmDrawButton(QM_MUTE - QM_PER_PAGE);
        }
        if (qmPage == 0) qmDrawButton(QM_VOL);
        return;
      }

    case QM_VOL:
      return;

    case QM_BRIGHT:
      brightNext();
      break;

    case QM_SQUELCH:
#ifdef DEEPELEC_DP_66X
      if (!qmSquelchEdit) {
        qmSquelchEdit = true;
        usesquelch = true;
        autosquelch = false;
        qmDrawAll();
        return;
      }
      EEPROM.writeByte(EE_BYTE_X_SQLEVEL, x_sqLevel);
      EEPROM.writeByte(EE_BYTE_USESQUELCH, usesquelch);
      EEPROM.writeByte(EE_BYTE_AUTOSQUELCH, autosquelch);
      EEPROM.commit();
      qmSquelchEdit = false;
      qmDrawAll();
      return;
#else
      extrasSquelchStep(true);
      break;
#endif

    case QM_STEREO:
      if (band < BAND_GAP) doStereoToggle();
      if (qmFromSpectrum) spOldStereo = -1;
      qmDrawAll();                          // the stereo icon may draw in the top bar
      return;

    case QM_DXH:                            // v1.4.1: DX hunter journal
      qmLeaveAll();
      dxhOpen();
      return;

    case QM_BAND:
      qmLeaveAll();
      doBandToggle();
      return;

    case QM_NIGHT:
      x_nightMode = nightActive ? 0 : 1;
      EEPROM.writeByte(EE_BYTE_X_NIGHTMODE, x_nightMode);
      EEPROM.commit();
      nightEvaluate(true, false);
      qmDrawAll();
      return;

    case QM_SLEEP: {
        byte n = sizeof(qmSleep), pos = 0;
        for (byte k = 0; k < n; k++) if (qmSleep[k] == sleepActiveMin) pos = k;
        if (!sleepEnd) pos = 0;
        byte next = qmSleep[(pos + 1) % n];
        if (sleepLastVol != 127 && !x_userMute) radio.setVolume(VolSet);
        sleepLastVol = 127;
        sleepActiveMin = next;
        sleepEnd = next ? millis() + (unsigned long)next * 60000UL : 0;
        if (next && sleepEnd == 0) sleepEnd = 1;
        rds_clockold = "";
        break;
      }

    case QM_SPECTRUM:
      if (qmFromSpectrum) {
        qmLeaveAll();
      } else {
        qmClose(false);
        if (!spectrumStart()) endMenu();
      }
      return;

    case QM_MORE:
    case QM_BACK:
      qmPage = (id == QM_MORE) ? 1 : 0;
      qmSel = (id == QM_MORE) ? 0 : QM_MORE;
      qmDrawAll();
      return;

    case QM_MUTE:
      muteSet(!x_userMute);
      break;

    case QM_PREV:                           // v1.3.1: the list of recent stations
      qmLeaveAll();
      recentOpen();
      return;

    case QM_SOUND:
      soundNext();
      break;

    case QM_THEME:
      themeNext();
      qmDrawAll();                          // the quick menu itself in the new colours
      return;

    case QM_CLOCK:
      qmClose(false);
      bigClockOpen();
      return;

    case QM_STORE:
      qmLeaveAll();
      quickStoreStation();
      return;

    case QM_LOCK:
      qmLeaveAll();
      lockOn();
      return;

    case QM_SCREENOFF:
      qmLeaveAll();
      extrasScreenOffByHand();
      return;

    case QM_STANDBY:
      qmClose(false);
      deepSleep();                          // does not return
      return;

    case QM_RDS:
      if (band < BAND_GAP) {
        qmLeaveAll();
        leave = true;
        BuildAdvancedRDS();
      }
      return;

    case QM_MENU:
      qmLeaveAll();
      openMainMenu();
      return;
  }
  qmDrawButton(qmSel);
}

static void qmRotary(bool up) {
#ifdef DEEPELEC_DP_66X
  if (qmSquelchEdit) {
    int level = constrain((int)x_sqLevel + (up ? 1 : -1), 0, 60);
    x_sqLevel = (byte)level;
    usesquelch = true;
    autosquelch = false;
    qmDrawButton(qmSel);
    return;
  }
#endif
  byte old = qmSel;
  qmSel = up ? (qmSel + 1) % QM_PER_PAGE : (qmSel + QM_PER_PAGE - 1) % QM_PER_PAGE;
  qmDrawButton(old);
  qmDrawButton(qmSel);
}

static void qmTouch(uint16_t x, uint16_t y) {
  if (x < QM_X - 2 || x > QM_X + 310 || y < QM_Y - 2 || y > QM_Y + 208 ||
      (y < QM_Y + 22 && x > QM_X + 260)) {   // outside the box or the X button
    qmClose(true);
    return;
  }
  for (byte i = 0; i < QM_PER_PAGE; i++) {
    int bx, by;
    qmRect(i, bx, by);
    if (x >= bx && x < bx + QM_BTN_W && y >= by && y < by + QM_BTN_H) {
      byte old = qmSel;
      qmSel = i;
      if (old != i) qmDrawButton(old);
      qmActivate(qmId(i));
      return;
    }
  }
}

// ---------------------------------------------------------------------------
//  Input routing (called from the original handlers before they act)
// ---------------------------------------------------------------------------
static void lockedNotice(bool force) {
  static unsigned long last = 0;
  if (!force && millis() - last < 1500) return;
  last = millis();
  showNotice(TR("ЗАБЛОКИРОВАНО", "LOCKED"), TR("снять: держите MODE 2 с", "unlock: hold MODE 2 s"), 2000);
}

static void waitRelease(int pin) {
  if (pin < 0) return;
  unsigned long t0 = millis();
  while (digitalRead(pin) == LOW && millis() - t0 < 10000) delay(20);
}

bool extrasBlockRotary() {
  if (x_keyLocked) {
    lockedNotice(false);
    return true;
  }
  if (bigClockActive && !qmActive) {
    bigClockClose(true);
    return true;
  }
  return false;
}

bool extrasInterceptRotary(bool up) {
  if (freqkeypadtune || freqBandPicker) return false;
  if (serviceActive) {
    if (serviceKind == SV_TEST) serviceAction();
    return true;
  }
  if (qmActive) {
    qmRotary(up);
    return true;
  }
  if (monActive) {
    monTune(up);
    return true;
  }
  if (bigClockActive) {
    bigClockClose(true);
    return true;
  }
  if (spectrumActive) {
    spectrumRotary(up);
    return true;
  }
  return false;
}

bool extrasInterceptPress(int pin) {
  if (freqkeypadtune || freqBandPicker) return false;
  if (serviceActive) {
    waitRelease(pin);
    serviceAction();
    return true;
  }
  if (x_keyLocked) {
    lockedNotice(true);
    waitRelease(pin);
    return true;
  }
  if (qmActive) {
    qmActivate(qmId(qmSel));
    return true;
  }
  if (monActive) {
    monResetNow();
    return true;
  }
  if (bigClockActive) {
    bigClockClose(true);
    return true;
  }
  if (spectrumActive) {
    spectrumPress();
    return true;
  }
  return false;
}

bool extrasInterceptMode(int pin) {
  if (freqkeypadtune || freqBandPicker) return false;
  if (serviceActive) {
    waitRelease(pin);
    serviceClose(true);
    return true;
  }
  if (x_keyLocked) {
    unsigned long t0 = millis();
    while (digitalRead(pin) == LOW && millis() - t0 < 2000) delay(10);
    if (digitalRead(pin) == LOW) {          // held for 2 s: unlock
      x_keyLocked = false;
      bellDirty = true;
      showNotice(TR("РАЗБЛОКИРОВАНО", "UNLOCKED"), TR("кнопки снова работают", "the keys work again"), 1500);
    } else {
      lockedNotice(true);
    }
    return true;
  }
  if (qmActive) {
    qmClose(true);
    return true;
  }
  if (bigClockActive) {
    bigClockClose(true);
    return true;
  }
  if (monActive) {
    monClose(true);
    return true;
  }
  if (spectrumActive) {
    spectrumExit();
    return true;
  }
  return false;
}

bool extrasInterceptBand(int pin) {
  if (x_keyLocked) {
    lockedNotice(true);
    waitRelease(pin);
    return true;
  }
  return extrasInterceptMode(pin);
}

bool extrasInterceptBW(int pin) {
  if (freqkeypadtune || freqBandPicker) return false;
  if (serviceActive) {
    waitRelease(pin);
    serviceAction();
    return true;
  }
  if (x_keyLocked) {
    lockedNotice(true);
    waitRelease(pin);
    return true;
  }
  if (qmActive) return true;                 // ignore while the quick menu is open
  if (bigClockActive) {
    bigClockClose(true);
    return true;
  }
  if (monActive) {
    monNextWindow();
    return true;
  }
  if (spectrumActive) {
    spectrumBW();
    return true;
  }
  return false;
}

// ---- keypad -------------------------------------------------------------------
int GetNum(void);

// state of one key of the XL9555 keypad expander (true = pressed)
static bool xlKeyDown(byte bit) {
  Wire.beginTransmission(0x20);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  Wire.requestFrom(0x20, 2);
  if (Wire.available() != 2) return false;
  uint16_t v = Wire.read() & 0xFF;
  v |= (uint16_t)(Wire.read() & 0xFF) << 8;
  return (v & (1U << bit)) == 0;
}

#define KEY0_BIT 5                           // numval[5] == 0 in TEF6686_ESP32.ino

// 1.5.1: the keypad chip is also read every 60 ms (DP-666), not only when its
// interrupt line says that an input changed
bool extrasKeypadPollDue() {
#ifdef DEEPELEC_DP_66X
  static unsigned long t = 0;
  unsigned long now = millis();
  if (now - t < 60) return false;
  t = now;
  return true;
#else
  return false;
#endif
}

// 1.5.1: live keypad test in Keys -> "Кнопка DX": the keys the chip reads as
// pressed light up; "?" = an input that is not a key reads low; no answer
// from the chip is said in words
static bool xlRaw(uint16_t *v) {
  Wire.beginTransmission(0x20);
  Wire.write(0x00);
  if (Wire.endTransmission() != 0) return false;
  Wire.requestFrom(0x20, 2);
  if (Wire.available() != 2) return false;
  uint16_t r = Wire.read() & 0xFF;
  r |= (uint16_t)(Wire.read() & 0xFF) << 8;
  *v = r;
  return true;
}

static void keyTestDraw(bool force) {
  static int32_t last = -1;
  static const char *const name[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "OK", "DX"};
  static const byte bit[12] = {11, 0, 1, 10, 3, 4, 9, 8, 6, 5, 7, 2};   // inputs of the chip (numval[] in the sketch)
  uint16_t raw = 0xFFFF;
  bool ok = xlRaw(&raw);
  int32_t v = ok ? raw : -2;
  if (!force && v == last) return;
  last = v;
  for (int y = 54; y < 76; y++) {            // the second note line, in the popup gradient
    int d = y - 30, split = 170 * 11 / 20;
    tft.drawFastHLine(15, y, 288, (d < split) ? mix565(ui_qTop, ui_qMid, (uint8_t)(d * 255 / split)) : ui_qMid);
  }
  if (!ok) {
    tftPrint(ACENTER, TR("Клавиатура не отвечает (I2C 0x20)", "The keypad chip does not answer"), 160, 56, SignificantColor, SignificantColorSmooth, 16);
    return;
  }
  for (byte k = 0; k < 13; k++) {
    int x = 24 + k * 21;
    bool down, odd = (k == 12);
    if (odd) down = (raw & 0xF000) != 0xF000;   // inputs 12..15 are not keys
    else down = !(raw & (1U << bit[k]));
    if (odd && !down) continue;
    uint16_t col = odd ? SignificantColor : PrimaryColor;
    if (down) tft.fillRoundRect(x, 55, 19, 18, 3, col);
    else tft.drawRoundRect(x, 55, 19, 18, 3, GreyoutColor);
    tftPrint(ACENTER, odd ? "?" : name[k], x + 10, 56, down ? BackgroundColor : GreyoutColor, down ? col : ui_qMid, 16);
  }
}

static void keyTestStep(unsigned long now) {
#ifdef DEEPELEC_DP_66X
  static unsigned long t = 0;
  if (!(menu && menuopen && menupage == KEYS && curItem() == KI_DX)) return;
  if (now - t < 100) return;
  t = now;
  keyTestDraw(false);
#else
  (void)now;
#endif
}

bool extrasKeypad(int num) {
  if (freqkeypadtune || freqBandPicker) return false;
  if (serviceActive) {
    if (num == 13) serviceAction();
    else if (num == 0) serviceClose(true);
    return true;
  }
  if (x_keyLocked) {
    lockedNotice(true);
    return true;
  }
  if (qmActive) {
    qmClose(true);
    return true;
  }
  if (bigClockActive) {
    bigClockClose(true);
    return true;
  }
  if (monActive) {                           // Enter: reset, other keys do nothing here
    if (num == 13) monResetNow();
    return true;
  }
  if (spectrumActive && num == 127) {         // DX: save even without RDS / auto thresholds
    dxhManualSave();
    return true;
  }
  if (spectrumActive && num >= 1 && num <= 9) {
    spectrumFrequencyInput(num);              // 1-9: open entry with this first digit
    return true;
  }
  if (spectrumActive && num == 13) {         // Enter: assigned action, never an empty entry
    extrasEnterAction();
    return true;
  }
  if (num != 0) return false;
  bool ctx = spectrumActive || (!menu && !screenmute && !BWtune && !freqkeypadtune && !freqBandPicker);
  if (!ctx) return false;

  // short press = digit 0, held for 0.7 s = assigned action (quick menu)
  unsigned long t0 = millis();
  while (xlKeyDown(KEY0_BIT) && millis() - t0 < 700) delay(10);
  bool held = xlKeyDown(KEY0_BIT);
  if (held) {
    byte a = x_keys[KEYSLOT_ZERO_LONG];
    if (spectrumActive) {
      if (a == KA_QUICK) qmOpen();          // other actions need the radio screen
    } else {
      runAction(a);
    }
    t0 = millis();
    while (xlKeyDown(KEY0_BIT) && millis() - t0 < 10000) delay(20);
  }
  GetNum();                                  // key released: lets GetNum() see the next press
  if (!held && spectrumActive) {
    spectrumFrequencyInput(0);                // short 0: first digit; long 0 keeps its action
    return true;
  }
  return held;
}

// ---------------------------------------------------------------------------
//  Touch on radio screens, the spectrum, the big clock and the quick menu:
//  a short tap acts when the finger is lifted, a long touch (0.7 s, finger
//  still) opens the quick menu. Menus and dialogs keep the original handling.
// ---------------------------------------------------------------------------
bool extrasTouchTakesOver() {
  if (freqkeypadtune || freqBandPicker) return false;  // the stock entry screen owns touches
  if (serviceActive || qmActive || spectrumActive || bigClockActive || monActive || x_keyLocked) return true;
  return !menu && !BWtune && !freqkeypadtune && !freqBandPicker && !scandxmode && !screenmute;
}

// build 22: one touch reading = two readings 15 ms apart that agree. A reading
// taken while the finger is still landing, sliding or the pressure changes
// is skipped (it is the next loop's turn). getTouch() leaves x, y untouched
// when the pressure is too low - they were used uninitialised before.
bool extrasTouchSample(uint16_t *x, uint16_t *y) {
  uint16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
  if (!tft.getTouch(&x1, &y1)) return false;
  delay(15);
  if (!tft.getTouch(&x2, &y2)) return false;
  if (abs((int)x1 - (int)x2) > 12 || abs((int)y1 - (int)y2) > 12) return false;
  *x = (x1 + x2) / 2;
  *y = (y1 + y2) / 2;
  return (*x > 0 || *y > 0);
}

void extrasTouchPoll() {
  static bool down = false, longDone = false, ignore = false;
  static unsigned long t0 = 0, upT = 0;
  static uint16_t x0 = 0, y0 = 0;

  if (tft.getTouchRawZ() > 100) {
    upT = 0;                                 // (still the same press after a short dip)
    uint16_t x = 0, y = 0;
    if (!extrasTouchSample(&x, &y)) return;
    if (!down && firstTouchHandled) ignore = true;   // press already used by a menu screen
    if (ignore) return;
    if (serviceActive && serviceKind == SV_TEST && svTestPage == 10) serviceTouch(x, y);   // live touch drawing
    if (!down) {
      down = true;
      longDone = false;
      t0 = millis();
      x0 = x;
      y0 = y;
      tottimer = millis();
    }
    bool still = abs((int)x - (int)x0) < 20 && abs((int)y - (int)y0) < 20;
    if (spectrumActive && !qmActive && y0 >= SP_YT) {
      if (!still || millis() - t0 > 150) spTouchDown(x, y);   // drag = live tuning
    }
    if (!longDone && still && millis() - t0 >= 700) {
      longDone = true;
      if (x_keyLocked) lockedNotice(true);
      else if (serviceActive) {}               // service screens have no long-touch quick menu
      else if (tmLongTouch(x0, y0)) {}       // v1.4.1: hold AUTO on SW = BAND
      else if (!qmActive) qmOpen();
    }
  } else {
    if (down) {                              // build 22: released only after 40 ms without pressure
      if (upT == 0) upT = millis();
      if (millis() - upT < 40) return;
    }
    upT = 0;
    if (down && !longDone && !ignore) {
      if (serviceActive || qmActive || bigClockActive || spectrumActive || monActive) extrasClick(false);   // doTouchEvent() clicks itself
      if (x_keyLocked) lockedNotice(true);
      else if (serviceActive) serviceTouch(x0, y0);
      else if (qmActive) qmTouch(x0, y0);
      else if (bigClockActive) bigClockClose(true);
      else if (monActive) monTouch(x0, y0);
      else if (spectrumActive) spectrumTouch(x0, y0);
      else doTouchEvent(x0, y0);
    }
    down = false;
    ignore = false;
    firstTouchHandled = false;
    touch_detect = false;
  }
}

// ---------------------------------------------------------------------------
//  A tiny vector snowflake replaces the old dessert mascot. No bitmap, RAM
//  buffer or animation is needed; the main receiving screen is left untouched.
// ---------------------------------------------------------------------------
static void drawSnowflake(int x, int y, int r, uint16_t color) {
  tft.drawFastHLine(x - r, y, 2 * r + 1, color);
  tft.drawFastVLine(x, y - r, 2 * r + 1, color);
  tft.drawLine(x - r + 2, y - r + 2, x + r - 2, y + r - 2, color);
  tft.drawLine(x + r - 2, y - r + 2, x - r + 2, y + r - 2, color);
  tft.drawPixel(x, y, ActiveColor);
}

// ---- SverTEF fix 03: USB tools (screenshot + flash mode) --------------------
#include <soc/soc.h>
extern bool XDRGTKUSB, XDRGTKTCP, RDSSPYUSB, USBmode;
static void svSendScreen() {
  if (screenmute) { Serial.println("SVERR SCREEN-OFF"); return; }
  static uint16_t row[320];
  tft.readRect(0, 0, 320, 1, row);
  bool blank = true;
  for (int i = 0; i < 320; i++) if (row[i]) { blank = false; break; }
  if (blank) { Serial.println("SVERR NOREAD"); return; }   // display MISO not wired
  Serial.println("SVSHOT 320 240");
  for (int y = 0; y < 240; y++) {
    tft.readRect(0, y, 320, 1, row);
    Serial.write((uint8_t *)row, 640);
    yield();
  }
  Serial.println();
  Serial.println("SVEND");
}
static void svBootMode() {
  Serial.println("SVBOOT OK");
  Serial.flush();
  delay(200);
  REG_SET_BIT(0x3FF4811C, 0x00000001);   // RTC_CNTL_OPTION1_REG: FORCE_DOWNLOAD_BOOT
  esp_restart();
}
void svSerialPoll() {
  if (XDRGTKUSB || XDRGTKTCP || RDSSPYUSB || USBmode) return;
  static const char *c1 = "SVSHOT";
  static const char *c2 = "SVBOOT";
  static byte m1 = 0, m2 = 0;
  while (Serial.available()) {
    char c = (char)Serial.read();
    m1 = (c == c1[m1]) ? m1 + 1 : (c == c1[0] ? 1 : 0);
    m2 = (c == c2[m2]) ? m2 + 1 : (c == c2[0] ? 1 : 0);
    if (m1 >= 6) { m1 = 0; svSendScreen(); }
    if (m2 >= 6) { m2 = 0; svBootMode(); }
  }
}
void extrasDrawMascot(int x, int y) {
  drawSnowflake(x + 11, y + 11, 8, SecondaryColor);
}

// ---------------------------------------------------------------------------
//  v1.3.1: recent stations. Every station that played for 3 s or longer goes
//  to the top of a list of 8 (band and frequency are kept in EEPROM, the PS
//  names for this session). Opened from the quick menu ("Недавние") or an
//  assigned key: knob / tap = choose, knob press / BW / tap = tune,
//  MODE / BAND / tap on the header = back.
// ---------------------------------------------------------------------------
#define RECENT_N 8
#define RC_Y0 32
#define RC_H 24
static byte rcBand[RECENT_N];
static uint16_t rcFreq[RECENT_N];
static char rcPS[RECENT_N][9];
static byte rcCount = 0;
static bool rcLoaded = false;

static void recentLoad() {
  rcLoaded = true;
  rcCount = EEPROM.readByte(EE_BYTE_X_RECENTN);
  if (rcCount > RECENT_N) rcCount = 0;
  for (byte k = 0; k < rcCount; k++) {
    rcBand[k] = EEPROM.readByte(EE_BYTE_X_RECENT0 + k * 3);
    rcFreq[k] = EEPROM.readUShort(EE_BYTE_X_RECENT0 + k * 3 + 1);
    rcPS[k][0] = 0;
  }
}

static void recentSave() {
  EEPROM.writeByte(EE_BYTE_X_RECENTN, rcCount);
  for (byte k = 0; k < rcCount; k++) {
    EEPROM.writeByte(EE_BYTE_X_RECENT0 + k * 3, rcBand[k]);
    EEPROM.writeUShort(EE_BYTE_X_RECENT0 + k * 3 + 1, rcFreq[k]);
  }
  EEPROM.commit();
}

static void recentPush(byte b, unsigned int f) {
  if (!rcLoaded) recentLoad();
  byte pos = RECENT_N;
  for (byte k = 0; k < rcCount; k++) if (rcBand[k] == b && rcFreq[k] == f) pos = k;
  if (pos == 0) return;                      // already on top
  char ps[9] = "";
  if (pos < rcCount) {
    memcpy(ps, rcPS[pos], 9);
  } else {
    if (rcCount < RECENT_N) rcCount++;
    pos = rcCount - 1;                       // the oldest one drops out
  }
  for (byte k = pos; k > 0; k--) {
    rcBand[k] = rcBand[k - 1];
    rcFreq[k] = rcFreq[k - 1];
    memcpy(rcPS[k], rcPS[k - 1], 9);
  }
  rcBand[0] = b;
  rcFreq[0] = f;
  memcpy(rcPS[0], ps, 9);
  recentSave();
}

// the PS name of the station on top (the one playing), once RDS has it
static void recentNamePS() {
  if (!rcCount || band > BAND_GAP || rcBand[0] != band || rcFreq[0] != bandFrequency(band)) return;
  if (!radio.rds.hasRDS || radio.rds.correctPI == 0) return;
  String ps = String(radio.rds.stationName);
  ps.trim();
  if (ps.length() == 0 || ps.length() > 8) return;
  strncpy(rcPS[0], ps.c_str(), 8);
  rcPS[0][8] = 0;
}

static bool stationValid(byte b, unsigned int f) {
  return frequencyValidForBand(b, f);
}

static void rcRow(byte k, bool on) {
  int y = RC_Y0 + k * RC_H;
  uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, y - 1, y + RC_H - 1);
  tft.drawFastVLine(3, y - 1, RC_H, ui_border);
  tft.drawFastVLine(316, y - 1, RC_H, ui_border);
  if (on) uiSelector(tft, 8, y);
  uint16_t bg = on ? ui_sMid : ui_pMid;
  bool here = (rcBand[k] == band && rcFreq[k] == bandFrequency(band));
  tftPrint(ALEFT, String(k + 1) + "  " + stationText(rcBand[k], rcFreq[k]), 14, y + 2, here ? FreqColor : ActiveColor, bg, 16);
  if (rcPS[k][0]) tftPrint(ARIGHT, rcPS[k], 306, y + 2, RDSColor, bg, 16);
  else if (here) tftPrint(ARIGHT, TR("сейчас", "now"), 306, y + 2, SecondaryColor, bg, 16);
}

static void rcDraw(byte sel) {
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, TR("НЕДАВНИЕ СТАНЦИИ", "RECENT STATIONS"), 10, 6, PrimaryColor, ui_hMid, 16);
  tftPrint(ARIGHT, TR("MODE - назад", "MODE - back"), 310, 6, ActiveColor, ui_hMid, 16);
  if (rcCount == 0) {
    tftPrint(ACENTER, TR("Пока пусто", "Nothing yet"), 160, 90, PrimaryColor, ui_pMid, 28);
    tftPrint(ACENTER, TR("Сюда попадают станции, которые", "Stations you listen to for 3 s"), 160, 130, ActiveColor, ui_pMid, 16);
    tftPrint(ACENTER, TR("вы слушали 3 секунды и дольше", "or longer appear here"), 160, 148, ActiveColor, ui_pMid, 16);
    return;
  }
  for (byte k = 0; k < rcCount; k++) rcRow(k, k == sel);
}

// -2 back, 2 tune the selection, +1 / -1 move, 100 + k: tune row k (touch)
static int rcInput() {
  if (rotary != 0) {
    int r = rotary;
    rotary = 0;
    return (r == -1) ? 1 : -1;
  }
  if (wzPressed(x_pinRot) || wzPressed(x_pinBW)) return 2;
  if (wzPressed(x_pinMode) || wzPressed(x_pinBand)) return -2;
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100) {
    uint16_t x = 0, y = 0;
    bool ok = tft.getTouch(&x, &y);
    unsigned long t0 = millis();
    while (tft.getTouchRawZ() > 100 && millis() - t0 < 5000) delay(10);
    delay(30);
    if (!ok) return 0;
    if (y < 28) return -2;
    if (y >= RC_Y0 && y < RC_Y0 + RECENT_N * RC_H) {
      int k = (y - RC_Y0) / RC_H;
      if (k < rcCount) return 100 + k;
    }
  }
  return 0;
}

static void tuneStation(byte b, unsigned int f) {
  switch (b) {
    case BAND_FM: frequency = f; break;
    case BAND_OIRT: frequency_OIRT = f; break;
    case BAND_LW: frequency_LW = f; break;
    case BAND_MW: frequency_MW = f; break;
    case BAND_SW: frequency_SW = f; break;
  }
  band = b;
  leave = false;
  BuildDisplay();
  SelectBand();
  store = true;
  tuningtimer = millis();
}

static void recentOpen() {
  if (!rcLoaded) recentLoad();
  if (qmActive) qmClose(false);
  if (bigClockActive) bigClockClose(false);
  if (monActive) monClose(false);
  spCloseQuiet();
  wzWaitRelease();
  menu = true;
  menuopen = false;
  byte sel = (rcCount > 1) ? 1 : 0;          // the station before the current one first
  rcDraw(sel);
  int pick = -1;
  unsigned long last = millis();
  while (millis() - last < 30000) {
    int in = rcInput();
    if (in == 0) {
      delay(5);
      continue;
    }
    last = millis();
    extrasClick(false);
    if (in == -2) break;
    if (rcCount == 0) continue;
    if (in == 1 || in == -1) {
      byte old = sel;
      sel = (sel + rcCount + in) % rcCount;
      rcRow(old, false);
      rcRow(sel, true);
    } else if (in == 2) {
      pick = sel;
      break;
    } else if (in >= 100) {
      pick = in - 100;
      break;
    }
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
  menu = false;
  if (pick >= 0 && stationValid(rcBand[pick], rcFreq[pick])) {
    tuneStation(rcBand[pick], rcFreq[pick]);
  } else {
    leave = true;
    BuildDisplay();
    SelectBand();
  }
}


// ---------------------------------------------------------------------------
//  DX hunter (v1.4.1). Every FM station whose RDS PI code holds for 2 s on
//  one frequency goes into a journal (1.5.1: and a station without RDS, see
//  dxhNoRdsStep(), with PI 0): frequency, PI, PS (Latin letters), the
//  best signal, when it was heard first and last, how many times. A station
//  never heard before shows "НОВАЯ СТАНЦИЯ!" on the radio screen - leave the
//  radio on the DX scanner or on a dead frequency during a tropo opening and
//  look in the journal later. Up to 120 stations, the one heard longest ago
//  drops out. Stored in SPIFFS (/dxhunt.bin), not in the settings.
//  Opened from the quick menu ("DX-охотник") or an assigned key: knob = move,
//  knob press / tap = tune the station, MODE / tap on the header = back. The
//  last three rows: sorting, the new-station notice, clearing (press twice).
// ---------------------------------------------------------------------------
#define DXH_N 120
#define DXH_ROWS 8
#define DXH_Y0 30
#define DXH_H 22
#define DXH_FILE "/dxhunt.bin"

struct DxhEnt {
  uint16_t pi, freq;                         // freq: FM in 10 kHz
  char ps[8];
  uint32_t first, last;                      // UTC, 0 = clock not set then
  uint8_t best, hits, pty, res;              // best: dBuV
};
static DxhEnt dxh[DXH_N];                    // most recently heard first
static byte dxhOrd[DXH_N];
static bool dxhAnnPending = false;
static unsigned long dxhSaveAt = 0, dxhChkT = 0, dxhSeenT = 0;
static uint16_t dxhSeenPI = 0, dxhSeenF = 0;
static bool dxhOnTop = false;                // dxh[0] is the station playing now
static uint16_t dxhTunedF = 0;
static unsigned long dxhTunedT = 0, dxhNrSince = 0;
static bool dxhHadPI = false;                // a PI was seen on this visit of the frequency
static bool dxhNrTop = false;                // dxh[0] is the station without RDS playing now
static bool dxhNrNew = false;                //   and it was added on this visit

static void dxhLoad() {
  dxhLoaded = true;
  dxhN = 0;
  if (!SPIFFS.exists(DXH_FILE)) return;
  fs::File f = SPIFFS.open(DXH_FILE, "r");
  if (!f) return;
  uint8_t h[8];
  if (f.read(h, 8) == 8 && h[0] == 'D' && h[1] == 'X' && h[2] == 'H' && h[3] == '1') {
    byte n = h[4] > DXH_N ? DXH_N : h[4];
    dxhNotify = h[5] ? 1 : 0;
    dxhSort = h[6] % 3;
    size_t want = (size_t)n * sizeof(DxhEnt);
    if (f.read((uint8_t *)dxh, want) == want) dxhN = n;
  }
  f.close();
}

static bool dxhSave() {
  dxhSaveAt = 0;
  fs::File f = SPIFFS.open(DXH_FILE, "w");
  if (!f) return false;
  uint8_t h[8] = {'D', 'X', 'H', '1', dxhN, dxhNotify, dxhSort, 0};
  bool ok = f.write(h, 8) == 8;
  size_t want = (size_t)dxhN * sizeof(DxhEnt);
  if (f.write((const uint8_t *)dxh, want) != want) ok = false;
  f.close();
  return ok;
}

// save a little later (several changes, one write); the earliest wish wins
static void dxhSaveSoon(unsigned long ms) {
  unsigned long t = millis() + ms;
  if (t == 0) t = 1;
  if (!dxhSaveAt || (long)(t - dxhSaveAt) < 0) dxhSaveAt = t;
}

// ---- 1.5: settings (EEPROM; 0xFF = default) ----
static void dxhLoadSettings() {
  byte v;
  v = EEPROM.readByte(EE_BYTE_X_DXHON);   x_dxhOn = (v == 0) ? 0 : 1;
  v = EEPROM.readByte(EE_BYTE_X_DXHBEEP); x_dxhBeep = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_DXHHOLD); x_dxhHold = (v <= 3) ? v : 1;
  v = EEPROM.readByte(EE_BYTE_X_DXHMIN);  x_dxhMin = (v <= 3) ? v : 0;
  v = EEPROM.readByte(EE_BYTE_X_DXHSCAN); x_dxhScan = (v == 1) ? 1 : 0;
  v = EEPROM.readByte(EE_BYTE_X_DXHSHOW); x_dxhShow = (v <= 2) ? v : 1;
  v = EEPROM.readByte(EE_BYTE_X_DXHNORDS); x_dxhNoRds = (v <= 3) ? v : 2;
}

static void dxhSaveSettings() {
  EEPROM.writeByte(EE_BYTE_X_DXHON, x_dxhOn);
  EEPROM.writeByte(EE_BYTE_X_DXHBEEP, x_dxhBeep);
  EEPROM.writeByte(EE_BYTE_X_DXHHOLD, x_dxhHold);
  EEPROM.writeByte(EE_BYTE_X_DXHMIN, x_dxhMin);
  EEPROM.writeByte(EE_BYTE_X_DXHSCAN, x_dxhScan);
  EEPROM.writeByte(EE_BYTE_X_DXHSHOW, x_dxhShow);
  EEPROM.writeByte(EE_BYTE_X_DXHNORDS, x_dxhNoRds);
  EEPROM.commit();
}

static void dxhDefaultsWrite() {              // "Сбросить всё" (the journal itself stays)
  EEPROM.writeByte(EE_BYTE_X_DXHON, 1);
  EEPROM.writeByte(EE_BYTE_X_DXHBEEP, 0);
  EEPROM.writeByte(EE_BYTE_X_DXHHOLD, 1);
  EEPROM.writeByte(EE_BYTE_X_DXHMIN, 0);
  EEPROM.writeByte(EE_BYTE_X_DXHSCAN, 0);
  EEPROM.writeByte(EE_BYTE_X_DXHSHOW, 1);
  EEPROM.writeByte(EE_BYTE_X_DXHNORDS, 2);
}

static unsigned long dxhHoldMs() {
  static const uint16_t ms[4] = {1000, 2000, 3000, 5000};
  return ms[x_dxhHold % 4];
}

static unsigned long dxhShowMs() {
  static const uint16_t ms[3] = {2000, 4000, 8000};
  return ms[x_dxhShow % 3];
}

static void dxhClear() {
  dxhN = 0;
  dxhOnTop = false;
  dxhNrTop = dxhNrNew = false;
  dxhSeenPI = 0;
  dxhAnnPending = false;
  dxhSave();
}

static uint32_t dxhNow() {
  return clockValid() ? (uint32_t)rtc.getEpoch() : 0;
}

static String dxhFreq(uint16_t f) {
  String s = String(f / 100) + "." + String((f % 100) / 10);
  if (f % 10) s += String(f % 10);
  return s;
}

static String dxhPS(const DxhEnt &e) {
  if (e.pi == 0 && !e.ps[0]) return TR("без RDS", "no RDS");   // 1.5.1
  char b[9];
  memcpy(b, e.ps, 8);
  b[8] = 0;
  String s(b);
  s.trim();
  return s.length() ? s : String("--------");
}

static String dxhHex(uint16_t v) {
  if (v == 0) return "----";                 // 1.5.1: a station without RDS
  char b[5];
  snprintf(b, sizeof(b), "%04X", v);
  return String(b);
}

// "16:35" today, "03.11" before, "--:--" when the clock was not set
static String dxhWhen(uint32_t t, bool full) {
  if (t < 1700000000UL) return "--:--";
  time_t lt = (time_t)t + localOffset((time_t)t);
  struct tm a;
  localtime_r(&lt, &a);
  String hm = two(a.tm_hour) + ":" + two(a.tm_min);
  String dm = two(a.tm_mday) + "." + two(a.tm_mon + 1);
  if (full) return dm + " " + hm;
  if (clockValid()) {
    time_t nt = rtc.getEpoch();
    nt += localOffset(nt);
    struct tm b;
    localtime_r(&nt, &b);
    if (a.tm_yday == b.tm_yday && a.tm_year == b.tm_year) return hm;
  }
  return dm;
}

static String dxhTimes(byte n) {
  if (!RU()) return String(n) + (n == 1 ? " time" : " times");
  byte d = n % 10, dd = n % 100;
  return String(n) + ((d >= 2 && d <= 4 && (dd < 12 || dd > 14)) ? " раза" : " раз");
}

static String dxhCountText() {
  if (!dxhLoaded) dxhLoad();
  if (!x_dxhOn) return txtOff();             // 1.5: switched off in its settings
  if (!dxhN) return TR("пусто", "empty");
  return String(dxhN) + TR(" станц.", " stations");
}

static void dxhAnnounce() {
  dxhAnnPending = false;
  if (x_dxhBeep && !screenmute) EdgeBeeper();   // 1.5: tone, also with the big clock or the DX scanner
  if (!dxhNotify || !onRadioScreen() || spectrumActive || bigClockActive || qmActive || monActive || noticeUntil) return;
  const DxhEnt &e = dxh[0];
  if (e.pi == 0) showNotice(TR("НОВАЯ СТАНЦИЯ!", "NEW STATION!"), dxhFreq(e.freq) + "  " + TR("без RDS  ", "no RDS  ") + String(msLevelUnits(e.best * 10)) + " " + unitString[unit], dxhShowMs());   // 1.5.1
  else showNotice(TR("НОВАЯ СТАНЦИЯ!", "NEW STATION!"), dxhFreq(e.freq) + "  " + dxhPS(e) + "  PI " + dxhHex(e.pi), dxhShowMs());
}

static byte dxhNoRdsSec() {
  static const byte sec[4] = {0, 5, 10, 20};
  return sec[x_dxhNoRds % 4];
}

// find the entry (PI 0 = a station without RDS) or add it, and move it on top;
// true = it was not in the journal
static bool dxhTakeTop(uint16_t pi, uint16_t f) {
  int k = -1;
  for (byte i = 0; i < dxhN; i++) {
    if (dxh[i].pi == pi && dxh[i].freq == f) {
      k = i;
      break;
    }
  }
  bool isNew = (k < 0);
  DxhEnt e;
  if (isNew) {
    memset(&e, 0, sizeof(e));
    e.pi = pi;
    e.freq = f;
    e.first = dxhNow();
    if (dxhN < DXH_N) dxhN++;
    k = dxhN - 1;                            // full: the one heard longest ago drops out
  } else {
    e = dxh[k];
  }
  for (int i = k; i > 0; i--) dxh[i] = dxh[i - 1];
  if (e.hits < 255) e.hits++;
  dxh[0] = e;
  dxhSaveSoon(isNew ? 10000UL : 60000UL);
  return isNew;
}

static void dxhBestLevel(DxhEnt &e, int lev) {
  e.last = dxhNow();
  if (lev > e.best) {
    e.best = lev;
    dxhSaveSoon(300000UL);
  }
}

// 1.5.1: stations without RDS. The tuner sees a station (the test of its own
// seek: little ultrasonic noise and multipath, centred) and no PI came since
// the frequency was tuned for 5 / 10 / 20 s - on the DX scanner a little less
// than it stays there. If RDS comes after all in the same visit, the entry
// "без RDS" made just now is replaced by the station with its PI.
static void dxhNoRdsStep(unsigned long now, uint16_t f, int lev) {
  if (!x_dxhNoRds || dxhHadPI) return;
  static const byte minLev[4] = {0, 10, 20, 30};
  bool station = (USN < fmscansens * 30) && (WAM < 230) && (OStatus < 80) && (OStatus > -80) && lev >= minLev[x_dxhMin % 4];
  if (!station) {
    dxhNrSince = 0;
    return;
  }
  if (!dxhNrSince) dxhNrSince = now;
  if (dxhNrTop) {                            // logged: keep the time and the best level
    dxhBestLevel(dxh[0], lev);
    return;
  }
  unsigned long wait = dxhNoRdsSec() * 1000UL;
  if (scandxmode) {                          // the scanner stays scanhold seconds (0 = 0.5 s)
    unsigned long dwell = scanhold ? scanhold * 1000UL : 500UL;
    wait = min(wait, dwell > 2200 ? dwell - 700 : 1500UL);
  }
  if (now - dxhTunedT < wait || now - dxhNrSince < min(wait, 2000UL)) return;
  dxhNrNew = dxhTakeTop(0, f);
  dxhNrTop = true;
  dxhBestLevel(dxh[0], lev);
  if (dxhNrNew) dxhAnnounce();
}

// DX in the FM spectrum: save what is actually tuned, regardless of the
// automatic level/no-RDS/RDS-hold thresholds. A missing PI is stored as 0.
static void dxhManualSave() {
  if (!spectrumActive || spAM || band != BAND_FM || spFreqEntry) {
    if (spectrumActive) spShowNotice(TR("DX: только FM", "DX: FM only"));
    return;
  }
  spStopSweep();
  uint16_t f = spListenFreq;
  if (!frequencyValidForBand(BAND_FM, f)) {
    spShowNotice(TR("DX: нет частоты", "DX: invalid freq"));
    return;
  }
  if (!dxhLoaded) dxhLoad();
  uint16_t pi = (radio.rds.hasRDS && radio.rds.correctPI) ? radio.rds.correctPI : 0;
  bool isNew = dxhTakeTop(pi, f);
  DxhEnt &e = dxh[0];
  e.pty = pi && radio.rds.stationTypeCode < 32 ? radio.rds.stationTypeCode : 0;
  if (pi) {
    String ps = radio.rds.stationName;
    ps.trim();
    if (ps.length()) {
      char name[9];
      extrasCellNameStore(ps, name);
      memcpy(e.ps, name, 8);
    }
  }
  int lev = constrain(SStatus / 10, 0, 255);
  dxhBestLevel(e, lev);
  bool saved = dxhSave();

  unsigned long now = millis();
  dxhTunedF = f;
  dxhTunedT = now;
  dxhSeenPI = pi;
  dxhSeenF = f;
  dxhSeenT = now;
  dxhOnTop = pi != 0;
  dxhNrTop = pi == 0;
  dxhNrNew = isNew;
  dxhHadPI = pi != 0;
  dxhNrSince = pi ? 0 : now;
  dxhAnnPending = false;
  if (!saved) spShowNotice(TR("DX: ошибка записи", "DX: save error"));
  else spShowNotice(String(isNew ? "DX + " : "DX = ") + dxhFreq(f));
}

// every 0.5 s from extrasLoop()
static void dxhStep(unsigned long now) {
  if (now - dxhChkT < 500) return;
  dxhChkT = now;
  if (!dxhLoaded) dxhLoad();
  if (dxhSaveAt && (long)(now - dxhSaveAt) >= 0) dxhSave();
  if (menu && !bigClockActive && !monActive) return;   // settings / quick menu: wait (the station stays)
  if (!x_dxhOn || (scandxmode && x_dxhScan) || band != BAND_FM || spectrumActive || seek) {   // 1.5: off / not on the scanner
    dxhSeenPI = 0;
    dxhOnTop = false;
    dxhAnnPending = false;
    dxhTunedF = 0;
    dxhNrTop = dxhNrNew = false;
    return;
  }
  uint16_t f = frequency;
  if (f != dxhTunedF) {                      // a new visit of a frequency
    dxhTunedF = f;
    dxhTunedT = now;
    dxhNrSince = 0;
    dxhHadPI = false;
    dxhNrTop = dxhNrNew = false;
  }
  int lev = SStatus / 10;
  if (lev < 0) lev = 0;
  if (lev > 255) lev = 255;
  uint16_t pi = radio.rds.correctPI;
  if (!radio.rds.hasRDS || pi == 0) {
    dxhSeenPI = 0;
    dxhOnTop = false;
    dxhAnnPending = false;
    dxhNoRdsStep(now, f, lev);               // 1.5.1
    return;
  }
  dxhHadPI = true;
  if (pi != dxhSeenPI || f != dxhSeenF) {    // a new PI or frequency: it has to hold for 2 s first
    dxhSeenPI = pi;
    dxhSeenF = f;
    dxhSeenT = now;
    dxhOnTop = false;
    dxhAnnPending = false;
    return;
  }
  if (now - dxhSeenT < (scandxmode ? 1000UL : dxhHoldMs())) return;   // the DX scanner stays only a few seconds
  static const byte minLev[4] = {0, 10, 20, 30};
  if (!dxhOnTop && lev < minLev[x_dxhMin % 4]) return;   // 1.5: too weak to be logged

  if (!dxhOnTop) {                           // the station is steady: find it or add it, move it on top
    if (dxhNrTop && dxhN && dxh[0].pi == 0 && dxh[0].freq == f) {   // 1.5.1: RDS came after all
      if (dxhNrNew) {                        // "без RDS" made on this visit: it is this station
        for (byte i = 0; i + 1 < dxhN; i++) dxh[i] = dxh[i + 1];
        dxhN--;
      } else if (dxh[0].hits > 1) {
        dxh[0].hits--;                       // an older entry: this visit does not count for it
      }
    }
    dxhNrTop = dxhNrNew = false;
    bool isNew = dxhTakeTop(pi, f);
    dxhOnTop = true;
    dxhAnnPending = isNew;
  }

  DxhEnt &e = dxh[0];
  e.pty = radio.rds.stationTypeCode;
  dxhBestLevel(e, lev);
  String s = radio.rds.stationName;
  s.trim();
  if (s.length()) {
    char ps[9];
    extrasCellNameStore(s, ps);
    if (memcmp(e.ps, ps, 8) != 0) {
      memcpy(e.ps, ps, 8);
      dxhSaveSoon(60000UL);
    }
  }
  if (dxhAnnPending && (e.ps[0] || now - dxhSeenT > 8000)) dxhAnnounce();   // with the PS name when it came
}

static bool dxhBefore(byte a, byte b) {
  if (dxhSort == 1) return dxh[a].freq < dxh[b].freq;
  return dxh[a].best > dxh[b].best;
}

static void dxhOrder() {
  for (byte i = 0; i < dxhN; i++) dxhOrd[i] = i;
  if (dxhSort == 0) return;
  for (byte i = 1; i < dxhN; i++) {          // insertion sort, stable
    byte v = dxhOrd[i];
    int j = i - 1;
    while (j >= 0 && dxhBefore(v, dxhOrd[j])) {
      dxhOrd[j + 1] = dxhOrd[j];
      j--;
    }
    dxhOrd[j + 1] = v;
  }
}

static const char *dxhSortName() {
  switch (dxhSort) {
    case 1: return TR("по частоте", "by frequency");
    case 2: return TR("по сигналу", "by signal");
    default: return TR("недавние сверху", "recent first");
  }
}

static void dxhRow(byte r, int top, int sel, bool confirm) {
  int idx = top + r;
  int y = DXH_Y0 + r * DXH_H;
  uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, y - 1, y + DXH_H - 1);
  tft.drawFastVLine(3, y - 1, DXH_H, ui_border);
  tft.drawFastVLine(316, y - 1, DXH_H, ui_border);
  if (idx >= dxhN + 4) return;
  bool on = (idx == sel);
  if (on) uiSelector(tft, 8, y);
  uint16_t bg = on ? ui_sMid : ui_pMid;
  if (idx < dxhN) {
    const DxhEnt &e = dxh[dxhOrd[idx]];
    bool here = (band == BAND_FM && frequency == e.freq && radio.rds.correctPI == e.pi);
    tftPrint(ARIGHT, dxhFreq(e.freq), 56, y + 1, here ? FreqColor : ActiveColor, bg, 16);
    tftPrint(ALEFT, dxhPS(e), 62, y + 1, e.pi ? RDSColor : SecondaryColor, bg, 16);
    tftPrint(ALEFT, dxhHex(e.pi), 168, y + 1, SecondaryColor, bg, 16);
    tftPrint(ARIGHT, String(msLevelUnits(e.best * 10)) + unitString[unit], 258, y + 1, PrimaryColor, bg, 16);
    tftPrint(ARIGHT, dxhWhen(e.last, false), 308, y + 1, SecondaryColor, bg, 16);
    return;
  }
  switch (idx - dxhN) {
    case 0:
      tftPrint(ALEFT, String(TR("Записывать: ", "Logging: ")) + (x_dxhOn ? txtOn() : txtOff()), 14, y + 1, x_dxhOn ? ActiveColor : SignificantColor, bg, 16);
      break;
    case 1:
      tftPrint(ALEFT, String(TR("Сортировка: ", "Sorting: ")) + dxhSortName(), 14, y + 1, ActiveColor, bg, 16);
      break;
    case 2:
      tftPrint(ALEFT, String(TR("Сообщать о новых: ", "New station notice: ")) + (dxhNotify ? txtOn() : txtOff()), 14, y + 1, ActiveColor, bg, 16);
      break;
    default:
      if (confirm) tftPrint(ALEFT, TR("Нажмите ещё раз - журнал очистится", "Press again to clear the journal"), 14, y + 1, SignificantColor, bg, 16);
      else tftPrint(ALEFT, TR("Очистить журнал", "Clear the journal"), 14, y + 1, ActiveColor, bg, 16);
      break;
  }
}

// line under the list: about the selected station
static void dxhDetail(int sel) {
  int y = DXH_Y0 + DXH_ROWS * DXH_H;
  uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, y - 1, 237);
  tft.drawFastVLine(3, y - 1, 238 - y, ui_border);
  tft.drawFastVLine(316, y - 1, 238 - y, ui_border);
  tft.drawFastHLine(8, y + 1, 304, ui_border);
  String t;
  if (sel < dxhN) {
    const DxhEnt &e = dxh[dxhOrd[sel]];
    t = String(e.pi ? TR("Впервые ", "First ") : TR("Без RDS, впервые ", "No RDS, first ")) + dxhWhen(e.first, true) + ", " + TR("слышно ", "heard ") + dxhTimes(e.hits);   // 1.5.1: no RDS
  } else if (sel == dxhN + 3) {
    t = String(TR("Удалит все станции: ", "Removes all stations: ")) + String(dxhN);
  } else if (sel == dxhN) {
    t = TR("Настройки: Сканер и память, DX-охотник", "Settings: Scanner & memory, DX hunter");
  } else {
    t = TR("Нажмите, чтобы изменить", "Press to change");
  }
  tftPrint(ACENTER, t, 160, y + 5, SecondaryColor, ui_pMid, 16);
}

static void dxhDraw(int top, int sel, bool confirm) {
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, String(TR("DX-ОХОТНИК  ", "DX HUNTER  ")) + String(dxhN), 10, 6, PrimaryColor, ui_hMid, 16);
  tftPrint(ARIGHT, TR("MODE - назад", "MODE - back"), 310, 6, ActiveColor, ui_hMid, 16);
  for (byte r = 0; r < DXH_ROWS; r++) dxhRow(r, top, sel, confirm);
  if (dxhN == 0) {
    tftPrint(ACENTER, TR("Пока никого", "Nobody yet"), 160, 124, PrimaryColor, ui_pMid, 28);   // under the 4 setting rows
    tftPrint(ACENTER, TR("Сюда сами попадают все FM-станции,", "Every FM station lands here by itself,"), 160, 156, ActiveColor, ui_pMid, 16);
    tftPrint(ACENTER, TR("с RDS и без. Новые - с сообщением.", "with RDS or not, new ones with a notice."), 160, 174, ActiveColor, ui_pMid, 16);
    tftPrint(ACENTER, TR("Попробуйте DX-сканер ночью!", "Try the DX scanner at night!"), 160, 192, SecondaryColor, ui_pMid, 16);
  }
  dxhDetail(sel);
}

// -2 back, 2 press, +1 / -1 move, 100 + r: tap on screen row r
static int dxhInput() {
  if (rotary != 0) {
    int r = rotary;
    rotary = 0;
    return (r == -1) ? 1 : -1;
  }
  if (wzPressed(x_pinRot) || wzPressed(x_pinBW)) return 2;
  if (wzPressed(x_pinMode) || wzPressed(x_pinBand)) return -2;
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100) {
    uint16_t x = 0, y = 0;
    bool ok = tft.getTouch(&x, &y);
    unsigned long t0 = millis();
    while (tft.getTouchRawZ() > 100 && millis() - t0 < 5000) delay(10);
    delay(30);
    if (!ok) return 0;
    if (y < 28) return -2;
    if (y >= DXH_Y0 && y < DXH_Y0 + DXH_ROWS * DXH_H) return 100 + (y - DXH_Y0) / DXH_H;
  }
  return 0;
}

static void dxhOpen(bool fromMenu) {
  if (!dxhLoaded) dxhLoad();
  if (qmActive) qmClose(false);
  if (bigClockActive) bigClockClose(false);
  if (monActive) monClose(false);
  spCloseQuiet();
  wzWaitRelease();
  menu = true;
  menuopen = false;
  dxhOrder();
  int sel = 0, top = 0;
  bool confirm = false;
  int pick = -1;
  dxhDraw(top, sel, confirm);
  unsigned long last = millis();
  while (millis() - last < 60000) {
    int in = dxhInput();
    if (in == 0) {
      delay(5);
      continue;
    }
    last = millis();
    extrasClick(false);
    if (in == -2) break;
    int tot = dxhN + 4;
    int oldSel = sel, oldTop = top;
    bool oldConfirm = confirm, full = false;
    if (in >= 100) {
      int t = top + (in - 100);
      if (t >= tot) continue;
      sel = t;
      in = 2;                                // a tap selects and presses
    }
    if (in == 1 || in == -1) {
      sel = (sel + tot + in) % tot;
      confirm = false;
    } else if (in == 2) {
      if (sel < dxhN) {
        pick = dxhOrd[sel];
        break;
      }
      byte a = sel - dxhN;
      if (a == 0) {                          // 1.5: logging on / off
        x_dxhOn = !x_dxhOn;
        dxhSaveSettings();
      } else if (a == 1) {
        dxhSort = (dxhSort + 1) % 3;
        dxhOrder();
        dxhSaveSoon(5000);
        full = true;
      } else if (a == 2) {
        dxhNotify = !dxhNotify;
        dxhSaveSoon(5000);
      } else if (!confirm) {
        confirm = true;
      } else {
        dxhClear();
        confirm = false;
        sel = 0;
        top = 0;
        dxhDraw(top, sel, confirm);
        continue;
      }
    }
    if (sel < top) top = sel;
    if (sel >= top + DXH_ROWS) top = sel - DXH_ROWS + 1;
    if (full || top != oldTop) {
      dxhDraw(top, sel, confirm);
      continue;
    } else {
      dxhRow(oldSel - top, top, sel, confirm);
      if (sel != oldSel || confirm != oldConfirm || in == 2) dxhRow(sel - top, top, sel, confirm);
    }
    tftPrint(ALEFT, String(TR("DX-ОХОТНИК  ", "DX HUNTER  ")) + String(dxhN), 10, 6, PrimaryColor, ui_hMid, 16);
    dxhDetail(sel);
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
  if (dxhSaveAt) dxhSave();
  bool tune = (pick >= 0 && stationValid(BAND_FM, dxh[pick].freq));
  if (fromMenu && !tune) {                   // 1.5: back to its settings page
    menu = true;
    menuopen = false;
    BuildMenu();
    return;
  }
  if (fromMenu) {
    menu = true;
    endMenu();                               // leave the settings as MODE would
  }
  menu = false;
  if (tune) {
    tuneStation(BAND_FM, dxh[pick].freq);
  } else {
    leave = true;
    BuildDisplay();
    SelectBand();
  }
}


// ---------------------------------------------------------------------------
//  Memory (build 22, wishes from a tester)
//  * MEM mode: a tap on the frequency opens the keypad for a CELL NUMBER
//    (1-99); the line above the number shows what is stored there, OK tunes
//    it. With keys it worked already (digits + Enter); boards with a touch
//    screen only had no way to do it (the tap toggled the band).
//  * Main menu -> "Сканер и память" -> "Порядок в памяти": in the cells from
//    "Первая ячейка" to "Последняя ячейка"
//      "Сортировать по частоте" - FM (OIRT, FM) by frequency, then LW, MW,
//         SW, one after the other from the first cell, empty cells at the end;
//      "Убрать пустые ячейки"  - the stations move up in their order, the
//         gaps (e.g. phantom stations deleted after an auto scan) go to the end.
//    Both ask first. Name (PS), PI, bandwidth and mono / stereo of a cell
//    move with it. The listened cell keeps its station.
// ---------------------------------------------------------------------------
static bool memCellEmpty(byte i) {
  return presets[i].band == BAND_FM && presets[i].frequency == EE_PRESETS_FREQUENCY;
}

static String memCellText(byte i) {
  if (memCellEmpty(i)) return TR("пусто", "empty");
  String s = stationText(presets[i].band, presets[i].frequency);
  String ps = cellNameRaw(presets[i].RDSPS);
  ps.trim();
  if (ps.length()) s += "  " + ps;
  return s;
}

// ---------------------------------------------------------------------------
//  v1.4: names of memory cells for the screen. A cell keeps 8 bytes (like an
//  RDS PS). Names are Latin; an RDS name stored as it came (UTF-8, e.g. with
//  accents) stays readable, and bytes that are not valid UTF-8 are read as
//  Windows-1251 (Cyrillic of a test build), not shown as garbage.
// ---------------------------------------------------------------------------
static bool utf8Valid(const uint8_t *p, byte n) {
  for (byte k = 0; k < n; ) {
    uint8_t c = p[k];
    byte len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 0;
    if (len == 0 || k + len > n) return false;
    for (byte j = 1; j < len; j++) if ((p[k + j] & 0xC0) != 0x80) return false;
    k += len;
  }
  return true;
}

static void putUtf8(String &out, uint16_t cp) {
  if (cp < 0x80) {
    out += (char)cp;
  } else if (cp < 0x800) {
    out += (char)(0xC0 | (cp >> 6));
    out += (char)(0x80 | (cp & 0x3F));
  } else {
    out += (char)(0xE0 | (cp >> 12));
    out += (char)(0x80 | ((cp >> 6) & 0x3F));
    out += (char)(0x80 | (cp & 0x3F));
  }
}

static uint16_t cp1251ToUni(uint8_t b) {
  if (b < 0x80) return b;
  if (b >= 0xC0) return 0x410 + (b - 0xC0);
  if (b == 0xA8) return 0x401;
  if (b == 0xB8) return 0x451;
  return '?';
}

// the name of a cell (up to 8 bytes) as UTF-8 for the screen
static String cellNameRaw(const char *p) {
  byte n = 0;
  while (n < 8 && p[n]) n++;
  bool high = false;
  for (byte k = 0; k < n; k++) if ((uint8_t)p[k] >= 0x80) high = true;
  String out;
  if (!high || utf8Valid((const uint8_t *)p, n)) {
    for (byte k = 0; k < n; k++) out += p[k];
  } else {
    for (byte k = 0; k < n; k++) putUtf8(out, cp1251ToUni((uint8_t)p[k]));
  }
  return out;
}

String extrasCellName(byte pos) {
  if (pos >= EE_PRESETS_CNT) return String("");
  return cellNameRaw(presets[pos].RDSPS);
}

// v1.4: names of cells are Latin only (wish of the author). A Cyrillic RDS
// name is transliterated when it is stored ("РАДИО 7" -> "RADIO 7").
static const char* const translit[64] = {
  "A", "B", "V", "G", "D", "E", "ZH", "Z", "I", "Y", "K", "L", "M", "N", "O", "P",
  "R", "S", "T", "U", "F", "KH", "TS", "CH", "SH", "SCH", "", "Y", "", "E", "YU", "YA",
  "a", "b", "v", "g", "d", "e", "zh", "z", "i", "y", "k", "l", "m", "n", "o", "p",
  "r", "s", "t", "u", "f", "kh", "ts", "ch", "sh", "sch", "", "y", "", "e", "yu", "ya"
};

// a UTF-8 name (e.g. the PS on screen) into the 8 bytes of a cell
void extrasCellNameStore(const String &utf8, char *out) {
  const uint8_t *p = (const uint8_t *)utf8.c_str();
  size_t n = utf8.length();
  byte o = 0;
  size_t k = 0;
  while (k < n && o < 8) {
    uint8_t c = p[k];
    byte len = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 1;
    if (len == 2 && k + 1 < n) {
      uint16_t cp = ((c & 0x1F) << 6) | (p[k + 1] & 0x3F);
      const char *t = nullptr;
      if (cp >= 0x410 && cp <= 0x44F) t = translit[cp - 0x410];
      else if (cp == 0x401) t = "E";
      else if (cp == 0x451) t = "e";
      if (t) {                                 // Cyrillic letter -> Latin letters
        for (byte j = 0; t[j] && o < 8; j++) out[o++] = t[j];
        k += 2;
        continue;
      }
    }
    if (o + len > 8) break;                    // other characters as they came, whole ones only
    for (byte j = 0; j < len && k < n; j++) out[o++] = (char)p[k++];
  }
  while (o < 9) out[o++] = 0;
}

// v1.4: the cell of the station that plays, -1 = none. Cached. 1.5: MEM mode
// only (the tuned cell); MAN / AUTO never show a cell name.
static uint16_t memGen = 0;                  // bumped when cells change
static int cellOfStation() {
  static byte cBand = 0xFF;
  static unsigned int cFreq = 0;
  static uint16_t cGen = 0xFFFF;
  static int cPos = -1;
  static byte cMemPos = 0xFF;
  unsigned int f = bandFrequency(band);
  byte mp = (tunemode == TUNE_MEM) ? memorypos : 0xFF;
  if (band == cBand && f == cFreq && memGen == cGen && mp == cMemPos) return cPos;
  cBand = band;
  cFreq = f;
  cGen = memGen;
  cMemPos = mp;
  cPos = -1;
  // 1.5: only in MEM mode, the cell that is tuned. In MAN / AUTO the name of a
  // cell with the same frequency showed up too (the author: inconvenient)
  if (mp < EE_PRESETS_CNT && !memCellEmpty(mp) && presets[mp].band == band && presets[mp].frequency == f && presets[mp].RDSPS[0] && presets[mp].RDSPS[0] != ' ') {
    cPos = mp;
  }
  return cPos;
}

void extrasMemChanged() {
  memGen++;
}

// PS area: the name of the cell instead of the RDS PS (option, MEM page)
// 1.5: with "только без RDS" the cell name is shown only while the station
// has no PS: on AM, on FM without RDS after 1 s, on FM with RDS but no PS yet
// after 5 s. A station with an RDS name keeps it (the author's wish).
static bool cellNameNoPS() {
  static byte lb = 0xFF;
  static unsigned int lf = 0;
  static unsigned long tc = 0;
  unsigned int f = bandFrequency(band);
  if (band != lb || f != lf) {               // tuned: the PS may still come
    lb = band;
    lf = f;
    tc = millis();
  }
  if (band > BAND_GAP) return true;          // AM: no RDS
  String ps = radio.rds.stationName;
  ps.trim();
  if (ps.length()) return false;
  return millis() - tc >= (radio.rds.hasRDS ? 5000UL : 1000UL);
}

bool extrasCellNameShown(String &name) {
  bool noPS = cellNameNoPS();                // first: it notices every retune, named cell or not
  if (!x_showName) return false;
  int c = cellOfStation();
  if (c < 0) return false;
  if (x_showName == 1 && !noPS) return false;
  name = extrasCellName(c);
  name.trim();
  return name.length() > 0;
}

// big clock, signal monitor: the station's name - the cell name (option),
// the RDS PS, or for a station without RDS the cell name in any case
static String stationDisplayName() {
  String n;
  if (extrasCellNameShown(n)) return n;
  if (band < BAND_GAP) {
    n = radio.rds.stationName;
    n.trim();
    if (n.length()) return n;
  }
  int c = cellOfStation();
  if (c >= 0) {
    n = extrasCellName(c);
    n.trim();
  }
  return n;
}

static byte memCount() {
  byte n = 0;
  for (byte i = x_memFrom; i <= x_memTo; i++) if (!memCellEmpty(i)) n++;
  return n;
}

static byte memGaps() {                      // empty cells before the last station of the range
  int last = -1;
  for (int i = x_memTo; i >= x_memFrom; i--) {
    if (!memCellEmpty(i)) {
      last = i;
      break;
    }
  }
  if (last < 0) return 0;
  byte g = 0;
  for (int i = x_memFrom; i < last; i++) if (memCellEmpty(i)) g++;
  return g;
}

static void memWriteCell(byte pos, const mem &m) {
  presets[pos] = m;
  EEPROM.writeByte(pos + EE_PRESETS_BAND_START, m.band);
  EEPROM.writeByte(pos + EE_PRESET_BW_START, m.bw);
  EEPROM.writeByte(pos + EE_PRESET_MS_START, m.ms);
  EEPROM.writeUInt((pos * 4) + EE_PRESETS_FREQUENCY_START, m.frequency);
  for (byte y = 0; y < 9; y++) EEPROM.writeByte((pos * 9) + y + EE_PRESETS_RDSPS_START, m.RDSPS[y]);
  for (byte y = 0; y < 5; y++) EEPROM.writeByte((pos * 5) + y + EE_PRESETS_RDSPI_START, m.RDSPI[y]);
}

static uint32_t memSortKey(const mem &m) {   // FM bands first (OIRT 65.9 .. FM 108 MHz), then AM in kHz
  return ((uint32_t)(m.band > BAND_GAP ? 1 : 0) << 24) | (m.frequency & 0xFFFFFF);
}

// returns the number of stations in the range
static byte memReorder(bool sort) {
  byte a = x_memFrom, b = x_memTo;
  byte n = memCount();
  if (n == 0) return 0;
  mem *t = (mem *)malloc(sizeof(mem) * n);
  if (!t) return 0;
  byte k = 0;
  for (byte i = a; i <= b; i++) if (!memCellEmpty(i)) t[k++] = presets[i];
  if (sort) {                                // insertion sort: stable, at most 99 cells
    for (byte i = 1; i < n; i++) {
      mem v = t[i];
      int j = i - 1;
      while (j >= 0 && memSortKey(t[j]) > memSortKey(v)) {
        t[j + 1] = t[j];
        j--;
      }
      t[j + 1] = v;
    }
  }
  // the listened cell follows its station
  bool track = (tunemode == TUNE_MEM && memorypos >= a && memorypos <= b && !memCellEmpty(memorypos));
  byte tb = presets[memorypos].band;
  unsigned int tf = presets[memorypos].frequency;
  mem empty;
  memset(&empty, 0, sizeof(empty));
  empty.band = BAND_FM;
  empty.frequency = EE_PRESETS_FREQUENCY;
  empty.bw = 0;
  empty.ms = 1;
  for (byte i = 0; i <= b - a; i++) memWriteCell(a + i, i < n ? t[i] : empty);
  EEPROM.commit();
  memGen++;
  free(t);
  if (track) {
    for (byte i = a; i <= b; i++) {
      if (presets[i].band == tb && presets[i].frequency == tf) {
        memorypos = i;
        memoryposprevious = i;
        EEPROM.writeByte(EE_BYTE_MEMORYPOS, memorypos);
        EEPROM.commit();
        break;
      }
    }
  }
  return n;
}

static void memRun(bool sort) {
  wzWaitRelease();
  byte n = memCount();
  String range = String(TR("Ячейки ", "Cells ")) + String(x_memFrom + 1) + "-" + String(x_memTo + 1) + ": " +
                 String(n) + TR(" станц.", " stations");
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, TR("ПАМЯТЬ СТАНЦИЙ", "STATION MEMORY"), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ACENTER, sort ? TR("Сортировать?", "Sort?") : TR("Убрать пустые?", "Close the gaps?"), 160, 40, PrimaryColor, PrimaryColorSmooth, 28);
  tftPrint(ACENTER, range, 160, 80, ActiveColor, ActiveColorSmooth, 16);
  if (sort) {
    tftPrint(ACENTER, TR("По возрастанию частоты: FM, потом", "By frequency: FM, then LW, MW,"), 160, 104, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("ДВ, СВ, КВ - подряд с первой ячейки", "SW - in a row from the first cell"), 160, 122, SecondaryColor, SecondaryColorSmooth, 16);
  } else {
    tftPrint(ACENTER, TR("Станции сдвинутся вверх по порядку,", "The stations move up in order,"), 160, 104, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("пустые ячейки уйдут в конец", "the empty cells go to the end"), 160, 122, SecondaryColor, SecondaryColorSmooth, 16);
  }
  tftPrint(ACENTER, TR("Отменить это нельзя", "This cannot be undone"), 160, 146, GreyoutColor, BackgroundColor, 16);
  if (n == 0) {
    tftPrint(ACENTER, TR("В этих ячейках нет станций", "No stations in these cells"), 160, 186, SignificantColor, SignificantColorSmooth, 16);
    unsigned long t0 = millis();
    while (millis() - t0 < 2500 && wzInput() == 0) delay(5);
  } else {
    if (hardwaremodel == PORTABLE_TOUCH_ILI9341) {
      uiButton(tft, 14, 182, 120, 40);
      tftPrint(ACENTER, TR("Отмена", "Cancel"), 74, 192, ActiveColor, ui_bMid, 16);
      uiButton(tft, 186, 182, 120, 40);
      tftPrint(ACENTER, sort ? TR("Сортировать", "Sort") : TR("Сдвинуть", "Close gaps"), 246, 192, PrimaryColor, ui_bMid, 16);
    } else {
      tftPrint(ACENTER, TR("Нажать энкодер - выполнить", "Press the knob: go"), 160, 186, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ACENTER, TR("MODE - отмена", "MODE - cancel"), 160, 206, GreyoutColor, BackgroundColor, 16);
    }
    for (;;) {
      int in = wzInput();
      if (in == -2) break;
      if (in == 2) {
        byte done = memReorder(sort);
        uiMenuBg(tft, 0, 0);
        tftPrint(ALEFT, TR("ПАМЯТЬ СТАНЦИЙ", "STATION MEMORY"), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
        tftPrint(ACENTER, TR("Готово", "Done"), 160, 70, PrimaryColor, PrimaryColorSmooth, 28);
        String res = String(TR("Станций: ", "Stations: ")) + String(done) + TR(", ячейки ", ", cells ") +
                     String(x_memFrom + 1) + "-" + String(x_memFrom + done);
        tftPrint(ACENTER, res, 160, 112, ActiveColor, ActiveColorSmooth, 16);
        unsigned long t0 = millis();
        while (millis() - t0 < 2000 && wzInput() == 0) delay(5);
        break;
      }
      delay(5);
    }
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
}

// ---- keypad for a cell number --------------------------------------------------
static void memKPInfo() {
  tft.fillRect(8, 29, 304, 17, BackgroundColor);
  String s;
  int col = SecondaryColor, sm = SecondaryColorSmooth;
  if (freq_in == 0) {
    s = TR("Номер 1-99, OK - настроиться", "Number 1-99, OK tunes");
  } else {
    byte i = freq_in - 1;
    s = String(freq_in) + ": " + memCellText(i);
    if (memCellEmpty(i)) {
      col = GreyoutColor;
      sm = BackgroundColor;
    } else {
      col = ActiveColor;
      sm = ActiveColorSmooth;
    }
  }
  tftPrint(ACENTER, s, 160, 29, col, sm, 16);
}

void extrasMemKeypadOpen() {
  memKP = true;
  freqkeypadtune = true;
  freq_in = 0;
  freqKeyFocus = 20;                         // 1.5.1 (v2.20.12 entry screen): OK has the knob focus
  rotary = 0;
  uiMenuBg(tft, 0, 0);
  tftPrint(ACENTER, TR("ЯЧЕЙКА ПАМЯТИ", "MEMORY CELL"), 160, 6, PrimaryColor, PrimaryColorSmooth, 16);
  showFreqKeypad();                          // keys only: no band row for a cell number
  memKPInfo();
}

// 1.5.1: the v2.20.12 entry screen gives a control number (touch, knob push):
// 5..20 are the 16 keys "1 2 3 X / 4 5 6 - / 7 8 9 - / C 0 <- OK"
void extrasMemKeypadFocus(int focus) {
  if (!extrasMemKeypadActive() || focus < 5 || focus > 20) return;
  if (focus != freqKeyFocus) {               // the knob focus follows a tap
    byte prev = freqKeyFocus;
    freqKeyFocus = focus;
    drawFreqInputControl(prev);
    drawFreqInputControl(freqKeyFocus);
  }
  switch (focus - 5) {
    case 0: case 1: case 2: extrasMemKeypadTouch(focus - 4, false, false, false, false); break;
    case 4: case 5: case 6: extrasMemKeypadTouch(focus - 5, false, false, false, false); break;
    case 8: case 9: case 10: extrasMemKeypadTouch(focus - 6, false, false, false, false); break;
    case 13: extrasMemKeypadTouch(0, false, false, false, false); break;
    case 12: extrasMemKeypadTouch(-1, true, false, false, false); break;
    case 14: extrasMemKeypadTouch(-1, false, true, false, false); break;
    case 15: extrasMemKeypadTouch(-1, false, false, true, false); break;
    case 3: extrasMemKeypadTouch(-1, false, false, false, true); break;
  }
}

void extrasMemKeypadReset() {
  memKP = false;
}

bool extrasMemKeypadActive() {
  return memKP && freqkeypadtune;
}

static void memKPClose() {
  memKP = false;
  freqkeypadtune = false;
  freq_in = 0;
}

static void memKPGo() {
  if (freq_in < 1 || freq_in > EE_PRESETS_CNT) return;
  byte i = freq_in - 1;
  if (memCellEmpty(i)) {                     // empty: number in red, the keypad stays
    ShowNum(freq_in, SignificantColor, SignificantColorSmooth);
    return;
  }
  memKPClose();
  if (i != memorypos) memoryposprevious = memorypos;
  memorypos = i;
  leave = true;
  BuildDisplay();
  SelectBand();
  DoMemoryPosTune();
  ShowFreq(0);
  ShowMemoryPos();
}

void extrasMemKeypadTouch(int digit, bool clr, bool back, bool ok, bool cancel) {
  if (digit >= 0) {
    int t = freq_in * 10 + digit;
    if (t <= EE_PRESETS_CNT) freq_in = t;    // 1 .. 99, a third digit is not taken
    ShowNum(freq_in, -1, -1);
    memKPInfo();
  } else if (clr || back) {
    freq_in = clr ? 0 : freq_in / 10;
    ShowNum(freq_in, -1, -1);
    memKPInfo();
  } else if (ok) {
    memKPGo();
  } else if (cancel) {
    memKPClose();
    leave = true;
    BuildDisplay();
    SelectBand();
  }
}

bool extrasMemKeypadKey(int num) {
  if (!extrasMemKeypadActive()) return false;
  if (num >= 0 && num <= 9) extrasMemKeypadTouch(num, false, false, false, false);
  else if (num == 13) memKPGo();
  else if (num == 127) extrasMemKeypadTouch(-1, false, false, false, true);   // v1.4: DX = cancel
  return true;
}


// ---------------------------------------------------------------------------
//  v1.3.5: names of memory cells in Latin letters (wish of a tester).
//  After a station is stored by hand (MEM mode: knob - choose the cell -
//  knob) the name editor opens with the RDS name of the station; or later:
//  "Сканер и память" -> "Память станций" -> "Назвать ячейку". The name
//  (8 characters, like an RDS PS) is shown for the cell in the PS area
//  (option, v1.4), on the big clock, in the cell keypad and in the lists.
//  Latin only (v1.4: a Cyrillic RDS name is stored transliterated).
//    touch:  letter keys, "Пробел", "<-", "Отмена", "OK"; a tap on a
//            character box puts the cursor there
//    knob:   turn = letter at the cursor, press = next character;
//    BW = previous character, MODE (or Enter) = save, BAND = cancel;
//    DP-666 digit keys type digits, DX deletes (v1.4).
// ---------------------------------------------------------------------------
static const char NE_CHARS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.+/";   // knob order
#define NE_KEYS 40                            // the keyboard: NE_CHARS without the space
#define NE_BOX_X 8
#define NE_BOX_P 38
#define NE_BOX_Y 32
#define NE_KEY_X 5
#define NE_KEY_P 31
#define NE_KEY_Y 80
#define NE_BOT_Y 205

static int neCharIdx(char c) {
  for (byte k = 0; k < sizeof(NE_CHARS) - 1; k++) if (NE_CHARS[k] == c) return k;
  return 0;
}

static void neDrawBox(const char *nm, byte i, bool cur) {
  int x = NE_BOX_X + i * NE_BOX_P;
  uiButton(tft, x, NE_BOX_Y, 34, 40);
  if (cur) {
    tft.drawRoundRect(x - 1, NE_BOX_Y - 1, 36, 42, 5, PrimaryColor);
    tft.drawRoundRect(x - 2, NE_BOX_Y - 2, 38, 44, 6, PrimaryColor);
    tft.fillRect(x + 7, NE_BOX_Y + 34, 20, 3, PrimaryColor);   // cursor
  }
  char s[2] = {nm[i], 0};
  if (nm[i] != ' ') tftPrint(ACENTER, s, x + 17, NE_BOX_Y + 5, ActiveColor, ui_bMid, 28);
}

static void neDrawBoxes(const char *nm, byte cur) {
  uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, NE_BOX_Y - 3, NE_BOX_Y + 43);
  tft.drawFastVLine(3, NE_BOX_Y - 3, 46, ui_border);
  tft.drawFastVLine(316, NE_BOX_Y - 3, 46, ui_border);
  for (byte k = 0; k < 8; k++) neDrawBox(nm, k, k == cur);
}

static void neDrawKey(byte k, bool sel) {
  int x = NE_KEY_X + (k % 10) * NE_KEY_P, y = NE_KEY_Y + (k / 10) * NE_KEY_P;
  uiButton(tft, x, y, 29, 28);
  if (sel) {
    tft.drawRoundRect(x, y, 29, 28, 4, PrimaryColor);
    tft.drawRoundRect(x + 1, y + 1, 27, 26, 3, PrimaryColor);
  }
  char s[2] = {NE_CHARS[k + 1], 0};
  tftPrint(ACENTER, s, x + 15, y + 5, sel ? PrimaryColor : ActiveColor, ui_bMid, 16);
}

static void neDrawBottom() {
  bool touch = (hardwaremodel == PORTABLE_TOUCH_ILI9341);
  if (touch) {
    uiButton(tft, 5, NE_BOT_Y, 80, 30);
    tftPrint(ACENTER, TR("Пробел", "Space"), 45, NE_BOT_Y + 6, ActiveColor, ui_bMid, 16);
    uiButton(tft, 89, NE_BOT_Y, 52, 30);
    tftPrint(ACENTER, "<-", 115, NE_BOT_Y + 6, ActiveColor, ui_bMid, 16);
    uiButton(tft, 145, NE_BOT_Y, 82, 30);
    tftPrint(ACENTER, TR("Отмена", "Cancel"), 186, NE_BOT_Y + 6, ActiveColor, ui_bMid, 16);
    uiButton(tft, 231, NE_BOT_Y, 84, 30);
    tftPrint(ACENTER, "OK", 273, NE_BOT_Y + 6, PrimaryColor, ui_bMid, 16);
  } else {
    tftPrint(ACENTER, TR("Ручка - буква, нажать - дальше, BW - назад", "Knob: letter, press: next, BW: back"), 160, NE_BOT_Y, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE - сохранить, BAND - отмена", "MODE: save, BAND: cancel"), 160, NE_BOT_Y + 17, GreyoutColor, BackgroundColor, 16);
  }
}

// 0 nothing, +1 / -1 knob, 10 knob press, 11 BW, 12 MODE / Enter, 13 BAND,
// 20 touch (tx, ty), 30 + d digit key
static int neInput(uint16_t &tx, uint16_t &ty) {
  if (rotary != 0) {
    int r = rotary;
    rotary = 0;
    return (r == -1) ? 1 : -1;               // -1 is "up" in this firmware
  }
  if (wzPressed(x_pinRot)) return 10;
  if (wzPressed(x_pinBW)) return 11;
  if (wzPressed(x_pinMode)) return 12;
  if (wzPressed(x_pinBand)) return 13;
  if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100) {
    uint16_t x = 0, y = 0;
    bool ok = extrasTouchSample(&x, &y);
    unsigned long t0 = millis();
    while (tft.getTouchRawZ() > 100 && millis() - t0 < 5000) delay(10);
    delay(30);
    if (!ok) return 0;
    tx = x;
    ty = y;
    return 20;
  }
#ifdef DEEPELEC_DP_66X
  if (digitalRead(14) == LOW || extrasKeypadPollDue()) {   // keypad interrupt (EXT_IRQ), 1.5.1: or polled
    int num = GetNum();
    if (num >= 0 && num <= 9) return 30 + num;
    if (num == 13) return 12;
    if (num == 127) return 14;                // v1.4: DX = backspace
  }
#endif
  return 0;
}

static bool memNameEdit(byte pos) {
  wzWaitRelease();
  char nm[9];
  // the stored name as editable Latin capitals (Cyrillic transliterated)
  extrasCellNameStore(cellNameRaw(presets[pos].RDSPS), nm);
  bool any = false;
  for (byte k = 0; k < 8; k++) {
    char c = nm[k];
    if (c == 0) any = true;
    if (any) c = ' ';
    if (c >= 'a' && c <= 'z') c -= 32;        // the keyboard has capitals only
    if (c != ' ' && neCharIdx(c) == 0) c = ' ';   // characters the keyboard does not have
    nm[k] = c;
  }
  nm[8] = 0;
  byte cur = 0;
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, String(TR("ИМЯ ЯЧЕЙКИ ", "NAME OF CELL ")) + String(pos + 1), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ARIGHT, stationText(presets[pos].band, presets[pos].frequency), 312, 6, ActiveColor, ActiveColorSmooth, 16);
  neDrawBoxes(nm, cur);
  int selKey = neCharIdx(nm[cur]) - 1;          // -1: space (no key)
  for (byte k = 0; k < NE_KEYS; k++) neDrawKey(k, k == selKey);
  neDrawBottom();

  bool save = false;
  for (;;) {
    uint16_t tx = 0, ty = 0;
    int in = neInput(tx, ty);
    if (in == 0) {
      delay(5);
      continue;
    }
    extrasClick(in == 1 || in == -1);
    byte oldCur = cur;
    char oldCh = nm[cur];
    bool done = false;
    if (in == 1 || in == -1) {
      int n = sizeof(NE_CHARS) - 1;
      nm[cur] = NE_CHARS[(neCharIdx(nm[cur]) + in + n) % n];
    } else if (in == 10) {
      if (cur < 7) cur++;
    } else if (in == 11) {
      if (cur > 0) cur--;
    } else if (in == 12) {
      save = true;
      done = true;
    } else if (in == 13) {
      done = true;
    } else if (in == 14) {                   // DX: delete
      if (nm[cur] != ' ') nm[cur] = ' ';
      else if (cur > 0) nm[--cur] = ' ';
    } else if (in >= 30) {
      nm[cur] = '0' + (in - 30);
      if (cur < 7) cur++;
    } else if (in == 20) {
      if (ty < 28) {
        done = true;                           // header: back without saving
      } else if (ty >= NE_BOX_Y - 4 && ty < NE_BOX_Y + 44) {
        int b = ((int)tx - NE_BOX_X + 2) / NE_BOX_P;
        if (b >= 0 && b < 8) cur = b;
      } else if (ty >= NE_KEY_Y - 2 && ty < NE_KEY_Y + 4 * NE_KEY_P) {
        int row = ((int)ty - NE_KEY_Y + 2) / NE_KEY_P, col = ((int)tx - NE_KEY_X + 1) / NE_KEY_P;
        if (row > 3) row = 3;
        if (col < 0) col = 0;
        if (col > 9) col = 9;
        nm[cur] = NE_CHARS[row * 10 + col + 1];
        if (cur < 7) cur++;
      } else if (ty >= NE_BOT_Y - 4) {
        if (tx < 87) {                         // space
          nm[cur] = ' ';
          if (cur < 7) cur++;
        } else if (tx < 143) {                 // backspace
          if (nm[cur] != ' ' ) nm[cur] = ' ';
          else if (cur > 0) nm[--cur] = ' ';
        } else if (tx < 229) {
          done = true;                         // cancel
        } else {
          save = true;
          done = true;
        }
      }
    }
    if (done) break;
    if (cur != oldCur || nm[cur] != oldCh || nm[oldCur] != oldCh) neDrawBoxes(nm, cur);
    int newKey = neCharIdx(nm[cur]) - 1;
    if (newKey != selKey) {
      if (selKey >= 0) neDrawKey(selKey, false);
      if (newKey >= 0) neDrawKey(newKey, true);
      selKey = newKey;
    }
  }

  if (save) {
    int len = 8;
    while (len > 0 && nm[len - 1] == ' ') len--;
    for (byte y = 0; y < 9; y++) {
      presets[pos].RDSPS[y] = (y < len) ? nm[y] : '\0';
      EEPROM.writeByte((pos * 9) + y + EE_PRESETS_RDSPS_START, presets[pos].RDSPS[y]);
    }
    EEPROM.commit();
    memGen++;
    if (tunemode == TUNE_MEM && pos == memorypos) radio.rds.stationName = extrasCellName(pos);
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
  return save;
}

// choose a stored cell: knob / tap on a row; MODE, BAND or a tap on the header = back
static int memPickCell() {
  wzWaitRelease();
  byte idx[EE_PRESETS_CNT];
  byte n = 0, sel = 0;
  for (byte i = 0; i < EE_PRESETS_CNT; i++) {
    if (memCellEmpty(i)) continue;
    if (i == memorypos) sel = n;
    idx[n++] = i;
  }
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, TR("КАКУЮ ЯЧЕЙКУ НАЗВАТЬ", "CELL TO NAME"), 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tftPrint(ARIGHT, TR("MODE - назад", "MODE - back"), 312, 6, GreyoutColor, BackgroundColor, 16);
  if (n == 0) {
    tftPrint(ACENTER, TR("В памяти нет станций", "No stations in memory"), 160, 110, SignificantColor, SignificantColorSmooth, 16);
    unsigned long t0 = millis();
    while (millis() - t0 < 2500 && wzInput() == 0) delay(5);
    return -1;
  }
  const byte rows = 8;
  int top = -1;
  for (;;) {
    int newTop = (sel / rows) * rows;
    if (newTop != top) {                       // page of 8 rows
      top = newTop;
      uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, 30, 236);
    }
    for (byte r = 0; r < rows; r++) {
      int k = top + r, y = 32 + r * 25;
      uiPanelRows(tft, 3, 28, 314, 210, ui_pTop, ui_pMid, ui_pBot, y - 1, y + 22);
      if (k >= n) continue;
      byte i = idx[k];
      if (k == sel) uiSelector(tft, 8, y);
      tftPrint(ALEFT, String(i + 1), 14, y + 2, PrimaryColor, PrimaryColorSmooth, 16);
      tftPrint(ALEFT, stationText(presets[i].band, presets[i].frequency), 48, y + 2, ActiveColor, ActiveColorSmooth, 16);
      tftPrint(ARIGHT, cellNameRaw(presets[i].RDSPS), 306, y + 2, RDSColor, RDSColorSmooth, 16);
    }
    tft.drawFastVLine(3, 30, 206, ui_border);
    tft.drawFastVLine(316, 30, 206, ui_border);
    for (;;) {
      if (rotary != 0) {
        int r = rotary;
        rotary = 0;
        extrasClick(true);
        sel = (r == -1) ? (sel + 1) % n : (sel + n - 1) % n;
        break;
      }
      if (wzPressed(x_pinRot) || wzPressed(x_pinBW)) {
        extrasClick(false);
        return idx[sel];
      }
      if (wzPressed(x_pinMode) || wzPressed(x_pinBand)) return -1;
      if (hardwaremodel == PORTABLE_TOUCH_ILI9341 && tft.getTouchRawZ() > 100) {
        uint16_t x = 0, y = 0;
        bool ok = extrasTouchSample(&x, &y);
        unsigned long t0 = millis();
        while (tft.getTouchRawZ() > 100 && millis() - t0 < 5000) delay(10);
        delay(30);
        if (!ok) continue;
        extrasClick(false);
        if (y < 28) return -1;
        int r = ((int)y - 32) / 25;
        if (r >= 0 && r < rows && top + r < n) return idx[top + r];
      }
      delay(5);
    }
  }
}

// ---------------------------------------------------------------------------
//  v1.4: editors of a time (alarm) and of the clock (time and date, wish of
//  a tester: no RDS CT, no Wi-Fi). Big fields; knob = value, press = next
//  field, BW = previous, MODE / Enter = save, BAND = cancel; DP-666 digit
//  keys type the value (DX deletes); touch: tap a field, -, +, Отмена, OK.
//  The clock keeps UTC: the time typed in is local (time zone and summer
//  time of the menu), like the clock on the screen.
// ---------------------------------------------------------------------------
#define TE_Y 40
#define TE_DY 116
static const int teX[5] = {58, 182, 34, 120, 206};     // field boxes: hours, minutes, day, month, year
static const int teW[5] = {80, 80, 66, 66, 84};

static byte daysInMonth(int m, int y) {
  static const byte d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) return 31;            // month still being typed
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return d[(m - 1) % 12];
}

static void teDrawField(byte f, int v, bool cur) {
  bool date = f >= 2;
  int y = date ? TE_DY : TE_Y, h = date ? 38 : 64;
  uiButton(tft, teX[f], y, teW[f], h);
  if (cur) {
    tft.drawRoundRect(teX[f] - 1, y - 1, teW[f] + 2, h + 2, 5, PrimaryColor);
    tft.drawRoundRect(teX[f] - 2, y - 2, teW[f] + 4, h + 4, 6, PrimaryColor);
  }
  String t = (f == 4) ? String(v) : two(v);
  tftPrint(ACENTER, t, teX[f] + teW[f] / 2, y + (date ? 4 : 8), cur ? PrimaryColor : ActiveColor, ui_bMid, date ? 28 : 48);
}

static bool timeFieldsEdit(const char *title, byte n, int *v, const int *lo, const int *hi) {
  wzWaitRelease();
  bool touch = (hardwaremodel == PORTABLE_TOUCH_ILI9341);
  uiMenuBg(tft, 0, 0);
  tftPrint(ALEFT, title, 10, 6, PrimaryColor, PrimaryColorSmooth, 16);
  tft.fillRoundRect(155, TE_Y + 18, 10, 10, 2, ActiveColor);     // ':'
  tft.fillRoundRect(155, TE_Y + 38, 10, 10, 2, ActiveColor);
  if (n > 2) {
    tft.fillRect(106, TE_DY + 28, 6, 6, ActiveColor);             // '.'
    tft.fillRect(192, TE_DY + 28, 6, 6, ActiveColor);
  }
  byte cur = 0;
  for (byte f = 0; f < n; f++) teDrawField(f, v[f], f == cur);
  int by = (n > 2) ? 162 : 120;
  if (touch) {
    uiButton(tft, 20, by, 90, 34);
    tftPrint(ACENTER, "-", 65, by + 3, ActiveColor, ui_bMid, 28);
    uiButton(tft, 210, by, 90, 34);
    tftPrint(ACENTER, "+", 255, by + 3, ActiveColor, ui_bMid, 28);
    uiButton(tft, 20, 204, 130, 30);
    tftPrint(ACENTER, TR("Отмена", "Cancel"), 85, 210, ActiveColor, ui_bMid, 16);
    uiButton(tft, 170, 204, 130, 30);
    tftPrint(ACENTER, "OK", 235, 210, PrimaryColor, ui_bMid, 16);
  } else {
    tftPrint(ACENTER, TR("Ручка - значение, нажать - дальше, BW - назад", "Knob: value, press: next, BW: back"), 160, 196, SecondaryColor, SecondaryColorSmooth, 16);
    tftPrint(ACENTER, TR("MODE - сохранить, BAND - отмена", "MODE: save, BAND: cancel"), 160, 214, GreyoutColor, BackgroundColor, 16);
  }

  bool save = false;
  byte typed = 0;                             // digits typed into the field
  for (;;) {
    uint16_t tx = 0, ty = 0;
    int in = neInput(tx, ty);
    if (in == 0) {
      delay(5);
      continue;
    }
    extrasClick(in == 1 || in == -1);
    byte old = cur;
    int oldV = v[cur];
    bool done = false;
    int step = 0;
    if (in == 1 || in == -1) {
      step = in;
    } else if (in == 10) {
      cur = (cur + 1) % n;
    } else if (in == 11) {
      cur = (cur + n - 1) % n;
    } else if (in == 12) {
      save = true;
      done = true;
    } else if (in == 13) {
      done = true;
    } else if (in == 14) {                   // DX: start the field again
      typed = 0;
      v[cur] = lo[cur];
    } else if (in >= 30) {
      int d = in - 30;
      int nv = typed ? v[cur] * 10 + d : d;
      typed++;
      if (nv <= hi[cur]) v[cur] = nv;
      if (typed >= (cur == 4 ? 4 : 2)) {
        if (v[cur] < lo[cur]) v[cur] = lo[cur];
        cur = (cur + 1) % n;
      }
    } else if (in == 20) {
      if (ty < 28) {
        done = true;
      } else if (touch && ty >= 200) {
        if (tx < 160) done = true; else { save = true; done = true; }
      } else if (touch && ty >= by - 4 && ty < by + 40 && (tx < 120 || tx > 200)) {
        step = (tx < 160) ? -1 : 1;
      } else {
        for (byte f = 0; f < n; f++) {
          bool date = f >= 2;
          int y = date ? TE_DY : TE_Y, h = date ? 38 : 64;
          if (tx >= teX[f] - 6 && tx < teX[f] + teW[f] + 6 && ty >= y - 6 && ty < y + h + 6) cur = f;
        }
      }
    }
    if (step) {
      int range = hi[cur] - lo[cur] + 1;
      v[cur] = lo[cur] + ((v[cur] - lo[cur] + step) % range + range) % range;
    }
    if (n > 2 && !(typed && cur >= 3)) {      // a day the month does not have (not while typing it)
      byte dm = daysInMonth(v[3], v[4]);
      if (v[2] > dm) {
        v[2] = dm;
        teDrawField(2, v[2], cur == 2);
      }
    }
    if (cur != old || done) {                // a field left half typed (e.g. month "0")
      if (v[old] < lo[old]) v[old] = lo[old];
      if (v[old] > hi[old]) v[old] = hi[old];
      if (n > 2 && v[2] > daysInMonth(v[3], v[4])) v[2] = daysInMonth(v[3], v[4]);
    }
    if (done) break;
    if (cur != old) {
      typed = 0;
      teDrawField(old, v[old], false);
      if (n > 2 && old != 2) teDrawField(2, v[2], cur == 2);
      teDrawField(cur, v[cur], true);
    } else if (v[cur] != oldV) {
      teDrawField(cur, v[cur], true);
    }
  }
  rotary = 0;
  touch_detect = false;
  firstTouchHandled = false;
  return save;
}

static String localTimeText() {
  time_t utc = rtc.getEpoch();
  time_t lt = utc + localOffset(utc);
  struct tm t;
  localtime_r(&lt, &t);
  return two(t.tm_hour) + ":" + two(t.tm_min);
}

static bool alarmTimeEdit() {
  int v[2] = {x_alarmHour, x_alarmMin};
  static const int lo[2] = {0, 0}, hi[2] = {23, 59};
  if (!timeFieldsEdit(TR("ВРЕМЯ БУДИЛЬНИКА", "ALARM TIME"), 2, v, lo, hi)) return false;
  x_alarmHour = v[0];
  x_alarmMin = v[1];
  saveAlarm();
  lastAlarmMinute = -1;
  bellDirty = true;
  return true;
}

static bool clockSetEdit() {
  int v[5] = {12, 0, 1, 1, 2026};
  if (clockValid()) {
    time_t utc = rtc.getEpoch();
    time_t lt = utc + localOffset(utc);
    struct tm t;
    localtime_r(&lt, &t);
    v[0] = t.tm_hour;
    v[1] = t.tm_min;
    v[2] = t.tm_mday;
    v[3] = t.tm_mon + 1;
    v[4] = t.tm_year + 1900;
  }
  static const int lo[5] = {0, 0, 1, 1, 2024}, hi[5] = {23, 59, 31, 12, 2099};
  if (!timeFieldsEdit(TR("УСТАНОВКА ЧАСОВ", "SET THE CLOCK"), 5, v, lo, hi)) return false;
  struct tm t;
  memset(&t, 0, sizeof(t));
  t.tm_hour = v[0];
  t.tm_min = v[1];
  t.tm_mday = v[2];
  t.tm_mon = v[3] - 1;
  t.tm_year = v[4] - 1900;
  time_t local = mktime(&t);                  // no TZ is set: read as UTC
  long off = (long)NTPoffset * 3600L;
  if (autoDST && isDST(local)) off += 3600;
  time_t utc = local - off;
  rtc.setTime(utc);
  struct tm g;
  gmtime_r(&utc, &g);
  rx8010_setTime(&g);                         // the clock chip keeps UTC as well
  rtcset = true;
  rds_clockold = "";
  bellDirty = true;
  return true;
}

void extrasAfterMemoryStore(byte pos) {
  if (!x_askName || pos >= EE_PRESETS_CNT || memCellEmpty(pos)) return;
  memNameEdit(pos);
  leave = true;
  BuildDisplay();
  SelectBand();
  if (tunemode == TUNE_MEM) {
    radio.rds.stationName = extrasCellName(pos);
    ShowFreq(0);
  }
}
