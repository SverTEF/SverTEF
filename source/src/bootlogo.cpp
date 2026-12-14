// SverTEF MOD: boot animation of the SverTEF logo (instead of the FM-DX
// splash). The tuner loads its patch on the other core meanwhile.
//   0.00 s  the bars of the spectrum fir tree rise from the middle outwards and
//           settle with a small overshoot, like a spectrum that finds a station
//   0.56 s  the blue tuning marker drops onto the top of the tree
//   0.72 s  a blue needle runs over the wordmark and leaves "SverTEF MOD" behind
//   1.50 s  "на основе FM-DX v2.20.13" fades in; the animation ends at 2.1 s
// Drawn straight to the screen (no sprite), each frame changes only what moved.
#include "bootlogo.h"
#include "constants.h"
#include <TFT_eSPI.h>

extern TFT_eSPI tft;
extern int BackgroundColor, ActiveColor, GreyoutColor;
extern byte language;
void tftPrint(int8_t offset, const String & text, int16_t x, int16_t y, int color, int smoothcolor, uint8_t fontsize);

#define BL_ORANGE 0xFD40                 // brand colours: (255,170,0), (90,190,255),
#define BL_BLUE   0x5DFF                 // the trunk (154,98,0) and the base line (58,68,82)
#define BL_TRUNK  0x9B00
#define BL_BASEL  0x3A2A

static const uint8_t blH[9] = {13, 23, 34, 46, 60, 46, 34, 23, 13};
static const uint16_t BAR_STEP = 70, BAR_LEN = 380;
static const uint16_t MARK_T = 560, MARK_LEN = 300;
static const uint16_t WIPE_T = 720, WIPE_LEN = 800;
static const uint16_t CRED_T = 1500, CRED_LEN = 300;
static const uint16_t END_T = 2100;

static float clamp01(float x) {
  return x < 0 ? 0 : (x > 1 ? 1 : x);
}

static float easeOutBack(float x) {      // overshoots to about 1.2, then settles
  const float s = 1.9f;
  x -= 1;
  return 1 + (s + 1) * x * x * x + s * x * x;
}

static float easeInOut(float x) {
  return x < 0.5f ? 4 * x * x * x : 1 - (-2 * x + 2) * (-2 * x + 2) * (-2 * x + 2) / 2;
}

static int barX(byte i) {
  return BL_TX0 + i * (BL_BW + BL_GAP);
}

static int markerX() {
  return barX(4) + BL_BW / 2;
}

// columns xa .. xb-1 of the wordmark, blended over the background
static void drawMaskCols(int xa, int xb) {
  if (xa < BL_MX) xa = BL_MX;
  if (xb > BL_MX + BL_MW) xb = BL_MX + BL_MW;
  if (xa >= xb) return;
  tft.startWrite();
  for (int x = xa; x < xb; x++) {
    uint16_t col = x < BL_XTEF ? ActiveColor : (x < BL_XMOD ? BL_ORANGE : BL_BLUE);
    int cx = x - BL_MX;
    for (int y = 0; y < BL_MH; y++) {
      uint32_t n = (uint32_t)y * BL_MW + cx;
      uint8_t b = pgm_read_byte(&bootlogoMask[n >> 1]);
      uint8_t a = (n & 1) ? (b & 0x0F) : (b >> 4);
      if (a) tft.drawPixel(x, BL_MY + y, a == 15 ? col : tft.alphaBlend(a * 17, col, BackgroundColor));
    }
  }
  tft.endWrite();
}

static const char *creditText() {
  return language == LANGUAGE_RUS ? "\xD0\xBD\xD0\xB0 \xD0\xBE\xD1\x81\xD0\xBD\xD0\xBE\xD0\xB2\xD0\xB5 FM-DX " BASE_VERSION   // "на основе"
                                  : "based on FM-DX " BASE_VERSION;
}

void SverLogoIntro() {                   // the base line and the trunk; the rest comes with the animation
  tft.fillRoundRect(BL_TX0 - 4, BL_BASE + 1, 9 * (BL_BW + BL_GAP) - BL_GAP + 8, 2, 1, BL_BASEL);
  tft.fillRoundRect(barX(4), BL_BASE + 4, BL_BW, 8, 1, BL_TRUNK);
}

void SverLogoPlay() {
  int barH[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
  int markY = -1;
  int markCol = -1;
  int shown = BL_MX;                     // wordmark columns drawn so far
  int needle = -1;
  int credStep = 0;
  const int markY1 = BL_BASE - 60 - 9;   // final top of the marker
  const int ny0 = BL_MY - 5, ny1 = BL_MY + BL_MH + 4;   // the needle
  uint32_t t0 = millis();
  for (;;) {
    uint32_t t = millis() - t0;
    bool last = t >= END_T;
    if (last) t = END_T;

    // bars
    for (byte i = 0; i < 9; i++) {
      int d = i > 4 ? i - 4 : 4 - i;
      float k = clamp01(((float)t - BAR_STEP * d) / BAR_LEN);
      int h = k > 0 ? (int)lroundf(blH[i] * easeOutBack(k)) : 0;
      if (h == barH[i]) continue;
      if (h < barH[i]) tft.fillRect(barX(i), BL_BASE - barH[i], BL_BW, barH[i] - h, BackgroundColor);
      if (h > 0) tft.fillRoundRect(barX(i), BL_BASE - h, BL_BW, h, 1, BL_ORANGE);
      barH[i] = h;
    }

    // tuning marker: drops 12 px and fades in
    float km = clamp01(((float)t - MARK_T) / MARK_LEN);
    if (km > 0) {
      float u = 1 - km;
      int y = markY1 - (int)lroundf(12 * u * u * u);
      int col = tft.alphaBlend((uint8_t)(255 * clamp01(km * 3)), BL_BLUE, BackgroundColor);
      if (y != markY || col != markCol) {
        if (markY >= 0) tft.fillRect(markerX() - 5, markY, 11, 7, BackgroundColor);
        tft.fillTriangle(markerX() - 5, y, markerX() + 5, y, markerX(), y + 6, col);
        markY = y;
        markCol = col;
      }
    }

    // wordmark behind the needle
    float kw = clamp01(((float)t - WIPE_T) / WIPE_LEN);
    if (kw > 0) {
      int nx = BL_MX - 4 + (int)lroundf((BL_MW + 12) * easeInOut(kw));
      if (needle >= 0 && needle != nx) {   // the old needle goes, the text under it comes
        tft.fillRect(needle, ny0, 2, ny1 - ny0, BackgroundColor);
        drawMaskCols(needle, needle + 2);
      }
      if (nx > shown) {
        drawMaskCols(shown, nx);
        shown = nx;
      }
      if (!last && nx < BL_MX + BL_MW + 4) {
        tft.fillRect(nx, ny0, 2, ny1 - ny0, BL_BLUE);
        needle = nx;
      } else {
        needle = -1;
      }
    }

    // credit line, in 4 steps
    float kc = clamp01(((float)t - CRED_T) / CRED_LEN);
    int step = (int)(kc * 4);
    if (step > credStep) {
      credStep = step;
      int col = tft.alphaBlend((uint8_t)(64 * step - 1), GreyoutColor, BackgroundColor);
      tftPrint(ALEFT, creditText(), BL_WX + 2, BL_BASE - 2, col, BackgroundColor, 16);
    }

    if (last) break;
    delay(8);
  }
  if (needle >= 0) {
    tft.fillRect(needle, ny0, 2, ny1 - ny0, BackgroundColor);
    drawMaskCols(needle, needle + 2);
  }
  drawMaskCols(shown, BL_MX + BL_MW);
}
