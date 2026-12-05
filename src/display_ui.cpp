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

void displayShowRecorderStatus(const char* activeClass,
                               const char* channelTag,
                               bool autoTrigger,
                               bool isRecording,
                               uint32_t nGoal,
                               uint32_t nPost,
                               uint32_t nPlay,
                               uint32_t nSil,
                               float rmsT1,
                               float rmsT2) {
    if (!isInitialized) {
        displayInit();
    }

    tft.fillScreen(ST77XX_BLACK);

    // Header
    tft.fillRect(0, 0, TFT_HEIGHT, 18, isRecording ? ST77XX_RED : ST77XX_BLUE);
    tft.setTextColor(ST77XX_WHITE);
    tft.setTextSize(1);
    tft.setCursor(8, 5);
    tft.print(isRecording ? "AUFNAHME (1,5 s)..." : "RECORDER M2/M3");

    // Active class + channel
    tft.setCursor(8, 24);
    tft.setTextColor(ST77XX_YELLOW);
    tft.printf("Klasse: %-10s [%s]", activeClass ? activeClass : "goal", channelTag ? channelTag : "both");

    // Clip counts
    tft.setCursor(8, 38);
    tft.setTextColor(ST77XX_WHITE);
    tft.printf("G:%lu P:%lu N:%lu S:%lu",
               static_cast<unsigned long>(nGoal),
               static_cast<unsigned long>(nPost),
               static_cast<unsigned long>(nPlay),
               static_cast<unsigned long>(nSil));

    // Live RMS bars for T1 & T2
    auto drawBar = [](int y, const char* lbl, float rms, uint16_t color) {
        tft.setCursor(8, y);
        tft.setTextColor(ST77XX_WHITE);
        tft.print(lbl);
        constexpr int bx = 30;
        constexpr int bw = 120;
        constexpr int bh = 10;
        tft.drawRect(bx, y, bw, bh, ST77XX_WHITE);
        int fillW = static_cast<int>(rms * 600.0f);
        if (fillW > bw - 2) fillW = bw - 2;
        if (fillW > 0) {
            tft.fillRect(bx + 1, y + 1, fillW, bh - 2, color);
        }
    };
    drawBar(56, "T1", rmsT1, ST77XX_GREEN);
    drawBar(72, "T2", rmsT2, ST77XX_CYAN);

    // Auto-trigger + Web-UI IP
    tft.setCursor(8, 92);
    tft.setTextColor(autoTrigger ? ST77XX_GREEN : ST77XX_ORANGE);
    tft.printf("AUTO-TRIGGER: %s", autoTrigger ? "EIN" : "AUS");

    tft.setCursor(8, 108);
    tft.setTextColor(ST77XX_CYAN);
    tft.print("Web: 192.168.4.1");
}
