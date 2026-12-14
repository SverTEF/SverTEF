// ============================================================================
//  DP-666 RU extras
//  Sleep timer, night mode, Russian clock/date, band spectrum, quick menu,
//  big clock, key lock,
//  sound profiles, own colour theme, theme coloured menus, key remapping.
//
//  Part of the "DP-666 RU" build of TEF6686_ESP32 (PE5PVB et al.), GPL-3.0.
// ============================================================================
#ifndef EXTRAS_H
#define EXTRAS_H

#include <Arduino.h>
#include <time.h>
#include <TFT_eSPI.h>

extern bool spectrumActive;   // spectrum screen is shown
extern bool nightActive;      // night palette + dimmed backlight in effect

// key slots that can be given another action (menu "Клавиши")
enum { KEYSLOT_MODE_SHORT = 0, KEYSLOT_MODE_LONG, KEYSLOT_BW_LONG, KEYSLOT_BAND_LONG, KEYSLOT_ROT_LONG, KEYSLOT_ZERO_LONG, KEYSLOT_DX, KEYSLOT_ENTER, KEYSLOT_COUNT };

// ---- Backlight (all backlight writes go through here) ----------------------
void setBacklightPWM(int pwm);

// ---- Life cycle hooks -------------------------------------------------------
void extrasEarlyBoot();          // first line of setup()
void extrasInit();               // after EEPROM settings are read in setup()
void extrasAfterSetup(int pinMode, int pinBand, int pinBW, int pinRot);   // last line of setup(); runs the first setup once
void extrasLoop();               // once per loop()
void extrasPrepareDeepSleep();   // right before esp_deep_sleep_start()
void extrasDefaults();           // inside DefaultSettings()
void extrasUserActivity();       // touch / keypad activity
void extrasOnBuildScreen();      // after the main / RDS screen was rebuilt

// ---- Theme / clock hooks ----------------------------------------------------
void extrasApplyNightPalette();  // end of doTheme(): night palette + menu colours
void extrasCustomTheme();        // doTheme() case 14: the user's own colours
void extrasClockStrings(time_t localTime, bool timeValid, String &clockStr, String &dateStr);
bool extrasForceClockArea();     // show clock area even when time is not set

// ---- Menu graphics drawn in the colours of the current theme ----------------
// (replace the fixed blue bitmaps; the offsets work like pushImage())
void uiMenuBg(TFT_eSPI &g, int ox, int oy);             // 320x240 settings background
void uiPopupBg(TFT_eSPI &g, int ox, int oy);            // 292x170 value popup
void uiSelector(TFT_eSPI &g, int x, int y);
void extrasFreqFontPreview();
String extrasSquelchText();                           // v1.4: Off / Auto / level (DP-666) / On
void extrasSquelchStep(bool up);                      // v1.4: next squelch setting (saved)
int extrasManualSquelch();
bool extrasKeypadPollDue();                       // 1.5.1: read the DP-666 keypad chip every 60 ms too
bool extrasDxAction();
void extrasEnterAction();                      // Enter on radio/spectrum: assigned action, never empty frequency input
String extrasCellName(byte pos);                      // v1.4: name of a memory cell as UTF-8 (Cyrillic)
void extrasCellNameStore(const String &utf8, char *out);   // v1.4: UTF-8 name -> 8 bytes of a cell
void extrasMemChanged();                              // v1.4: memory cells changed (name cache)
bool extrasCellNameShown(String &name);
extern bool msLayout;                                 // v1.4: main screen with the FM spectrum
bool extrasMsWanted();                                // v1.4: the option is on and the band is FM
bool extrasMsHideRds();                               // v1.4: the frequency is shown, the RDS block is not
void extrasMsBuild();                                 // v1.4: BuildDisplay(): spectrum strip
bool extrasMsShowFreq();                              // v1.4: ShowFreq()/ShowNum(): frequency in the field
void extrasMsTap();
bool extrasMsHold(int pin);
bool extrasMsKnobRefresh();                           // v1.4: knob long press refreshes the spectrum (option)                           // v1.4: knob held 1 s: refresh the spectrum                                   // v1.4: tap on the spectrum: refresh
// v1.4: the RDS block of the main screen moves into the frequency field with the
// spectrum; y 400 = off the screen (not drawn while the frequency is shown)
inline int msRdsY(int yNormal, int yMs) { return !msLayout ? yNormal : (extrasMsHideRds() ? 400 : yMs); }
inline int msX(int xNormal, int xMs) { return msLayout ? xMs : xNormal; }
inline int msLblY(int y) { return msLayout ? 400 : y; }               // "PS:", "PTY:", "PI:", "ID:" labels
inline int msBoxY(int y) { return !msLayout ? y : (y == 147 ? 106 : (y == 165 ? 136 : (y == 145 ? 104 : y))); }
void extrasStandbyWake();                             // v1.4: keys released, wake on a knob turn
bool extrasEndMenuKeepsRDS();                         // v1.4: endMenu() keeps the RDS once (mod screens)
bool extrasTuneModeTap();
void extrasTuneModeTapped();                          // v1.4: first tap handled (double-tap timing)                             // v1.4: tap on MAN/AUTO/MEM; true = double tap handled (BAND)               // v1.4: PS area shows this cell name                                // v1.4: DX key (DP-666): assigned action, false = original                            // v1.4: manual squelch level, 0.1 dBuV                         // v1.4: sample of the frequency font in its popup             // 304x19 selected line
void uiButton(TFT_eSPI &g, int x, int y, int w, int h); // touch button
int uiOnFrameColor();                                   // text colour on FrameColor buttons

// ---- Mod menu: hub (MODHUB) + its pages --------------------------------------
bool extrasIsModPage(byte page); // true for every page handled by this module
bool extrasMenuBack();           // MODE in a mod sub page: back to the hub
const char* extrasIndexLabel();  // label of the entry on the main menu page
const char* extrasIndexScanLabel();     // main menu item 8: FM DX scanner + auto memory (SCANHUB)
const char* extrasIndexSpectrumLabel(); // main menu item 9: spectrum settings (SPECTRUMSET)
void uiSelectFont(byte f);
void extrasRdsLogo(uint16_t color);     // build 20: RDS indicator in the top bar, logo or letters
const uint8_t* stereoIcon();      // stereo indicator chosen by the user (32x22)
void extrasClick(bool knob);     // v1.3.1: optional click on keys (and the knob)
void extrasDrawMascot(int x, int y);   // small vector snowflake, 22x22
const char* extrasPageHeader();  // short header shown in the sub menu
void extrasDrawLine(byte item);  // list style (draws into FullLineSprite)
void extrasDrawButton(byte item);// touch style (draws into PSSprite)
void extrasOpenItem();           // DoMenu(): item opened
void extrasChangeValue(bool up); // MenuUpDown() while item open
void extrasCloseItem();          // item closed (OK / MODE)

// ---- Buttons (radio screen) --------------------------------------------------
void extrasModeAction(bool longPress);  // MODE short / long
bool extrasLongPress(byte slot);        // BW / BAND / encoder long: true = handled here
bool extrasKeypad(int num);             // keypad digit: true = consumed (lock, key 0 long ...)
bool extrasBlockRotary();               // knob turned: true = consumed (lock, big clock)

// ---- Input routing: quick menu, spectrum, big clock and key lock first ------
bool extrasInterceptRotary(bool up);
bool extrasInterceptPress(int pin = -1);
bool extrasInterceptMode(int pin);      // MODE: close / exit, hold 2 s = unlock
bool extrasInterceptBand(int pin);      // BAND: close / exit
bool extrasInterceptBW(int pin);
void extrasScreenOffByHand();   // screen off by hand: the idle clock leaves it dark
bool extrasTouchTakesOver();     // radio screens + mod screens: tap on release, long touch = quick menu
void extrasTouchPoll();
bool extrasTouchSample(uint16_t *x, uint16_t *y);   // build 22: settled reading (two samples agree)

// ---- Memory (build 22) ---------------------------------------------------------
void extrasMemKeypadOpen();      // MEM mode: tap on the frequency = keypad for the cell number
bool extrasMemKeypadActive();
bool extrasMemKeypadKey(int num);        // keypad digit / 13 (enter) while it is open: true = handled
void extrasMemKeypadTouch(int digit, bool clr, bool back, bool ok, bool cancel);
void extrasMemKeypadFocus(int focus);    // 1.5.1: a key of the v2.20.12 entry screen (5..20)
void extrasMemKeypadReset();
void extrasMigrateEeprom();
bool extrasModScreenOpen();             // a mod screen is open (spectrum, big clock, quick menu, monitor)
bool extrasCtAllowed();                 // 1.5.1: the RDS time (CT) may set the clock
bool extrasNtpAllowed();                // 1.5.1: NTP over Wi-Fi may set the clock              // 1.5.1: a press in an open item showed a next page (true)             // 1.5.1: the SverTEF settings block moved (v2.20.12 bytes)            // 1.5.1: the frequency entry opens
void extrasAfterMemoryStore(byte pos);  // v1.3.5: a station was stored by hand: name editor (if on)

// ---- Spectrum ---------------------------------------------------------------
bool spectrumStart();
void spectrumExit();
void spectrumRotary(bool up);
void spectrumPress();
bool spectrumFrequencyInput(int value = 0);
bool spectrumFrequencyReturn();
void spectrumBW();
void spectrumTouch(uint16_t x, uint16_t y);

#endif
