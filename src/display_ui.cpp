#include "display_ui.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <SPI.h>
#include "config.h"
#include "sd_storage.h"

namespace {

Adafruit_ST7735 tft(&SPI, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
bool isInitialized = false;

}  // namespace

void displayInit() {
    spiBusInitShared();
    if (!isInitialized) {
        tft.initR(INITR_BLACKTAB);
        tft.setRotation(1);  // Landscape: 160x128
        isInitialized = true;
    }
    tft.fillScreen(ST77XX_BLACK);
}

void displayShowM1Test(bool wm8960Found, bool sdOk, uint64_t sdSizeMb, float speakerDb) {
    if (!isInitialized) {
        displayInit();
    }

    tft.fillScreen(ST77XX_BLACK);

    // Header bar
    tft.fillRect(0, 0, TFT_HEIGHT, 20, ST77XX_BLUE);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setCursor(10, 6);
    tft.print("Tischkicker Ready");

    // Centered test score
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(16, 32);
    tft.print("T1 0 : 0 T2");

    // RGB color verification strip (checks RGB vs BGR tab alignment)
    constexpr int barY = 58;
    constexpr int barH = 9;
    constexpr int barW = 44;
    tft.fillRect(10, barY, barW, barH, ST77XX_RED);
    tft.fillRect(58, barY, barW, barH, ST77XX_GREEN);
    tft.fillRect(106, barY, barW, barH, ST77XX_BLUE);

    // WM8960, SD & Speaker status
    tft.setTextSize(1);
    tft.setCursor(10, 76);
    tft.setTextColor(wm8960Found ? ST77XX_GREEN : ST77XX_RED);
    tft.print("WM8960 0x1A: ");
    tft.print(wm8960Found ? "OK" : "NOT FOUND");

    tft.setCursor(10, 92);
    tft.setTextColor(sdOk ? ST77XX_GREEN : ST77XX_RED);
    if (sdOk) {
        tft.printf("microSD: OK (%llu MB)", static_cast<unsigned long long>(sdSizeMb));
    } else {
        tft.print("microSD: FAIL");
    }

    tft.setCursor(10, 108);
    tft.setTextColor(ST77XX_CYAN);
    tft.printf("SPK Vol: %.0f dB (M1)", speakerDb);
}
