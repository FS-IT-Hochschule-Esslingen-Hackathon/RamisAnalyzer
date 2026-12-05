#include <Arduino.h>
#include "audio_io.h"
#include "config.h"
#include "display_ui.h"
#include "sd_storage.h"
#include "web_ui.h"

namespace {

constexpr float DEFAULT_SPEAKER_DB = -3.0f;

SdStatus sdStatus = {false, 0, 0, 0, 0, false};
bool wm8960Found = false;
bool audioReady = false;
float currentSpeakerDb = DEFAULT_SPEAKER_DB;
uint32_t cachedClipsGoal = 0;
uint32_t cachedClipsPostHit = 0;
uint32_t cachedClipsPlayNoise = 0;
uint32_t cachedClipsSilence = 0;

void printHelp() {
    Serial.println();
    Serial.println("Befehle: [s] SD-Test | [i] I2C-Scan | [d] Display-Test | [t] 440Hz-Ton | [+/-] Speaker dB");
}

void refreshDisplay() {
    displayShowM1Test(wm8960Found, sdStatus.mounted && sdStatus.rwOk, sdStatus.cardSizeMb, currentSpeakerDb);
}

void refreshClipCounts() {
    if (sdStatus.mounted) {
        cachedClipsGoal = sdCountClipsInClass("goal");
        cachedClipsPostHit = sdCountClipsInClass("post_hit");
        cachedClipsPlayNoise = sdCountClipsInClass("play_noise");
        cachedClipsSilence = sdCountClipsInClass("silence");
    } else {
        cachedClipsGoal = 0;
        cachedClipsPostHit = 0;
        cachedClipsPlayNoise = 0;
        cachedClipsSilence = 0;
    }
}

String runSdTest() {
    const bool rwOk = sdRunSelfTest(&sdStatus);
    bool dirsOk = false;
    if (rwOk) {
        dirsOk = sdEnsureDatasetDirs();
        Serial.printf("[SD] Type=%s | Size=%llu MB | DatasetDirs=%s\n",
                      sdCardTypeName(sdStatus.cardType),
                      static_cast<unsigned long long>(sdStatus.cardSizeMb),
                      dirsOk ? "OK" : "FAIL");
    }
    refreshClipCounts();
    refreshDisplay();
    if (rwOk && dirsOk) {
        return "SD-Test OK (" + String(sdCardTypeName(sdStatus.cardType)) + ", " +
               String(static_cast<unsigned long long>(sdStatus.cardSizeMb)) + " MB).";
    }
    return rwOk ? "SD R/W OK, aber Dataset-Ordner fehlgeschlagen." : "SD-Test fehlgeschlagen!";
}

String runI2cScan() {
    audioScanI2C(&wm8960Found);
    refreshDisplay();
    return wm8960Found ? "I2C-Scan: WM8960 (0x1A) gefunden."
                       : "I2C-Scan: WM8960 (0x1A) nicht gefunden.";
}

String runPlayTone() {
    if (!audioReady && wm8960Found) {
        audioReady = audioInitWM8960AndI2S1(currentSpeakerDb);
    }
    if (audioReady) {
        const bool ok = audioPlayTestTone(440.0f, 500, 0.55f);
        return ok ? "440 Hz Testton abgespielt." : "Fehler beim Abspielen des Testtons.";
    }
    Serial.println("[Audio] Nicht bereit (WM8960 0x1A fehlt oder Init fehlgeschlagen).");
    return "Audio nicht bereit (WM8960 0x1A fehlt oder Init fehlgeschlagen).";
}

String adjustSpeakerDb(float deltaDb) {
    currentSpeakerDb += deltaDb;
    if (currentSpeakerDb > 0.0f) {
        currentSpeakerDb = 0.0f;
    } else if (currentSpeakerDb < -40.0f) {
        currentSpeakerDb = -40.0f;
    }
    audioSetSpeakerVolumeDB(currentSpeakerDb);
    refreshDisplay();
    Serial.printf("[Audio] Speaker Volume: %.0f dB\n", currentSpeakerDb);
    return "Speaker-Lautstaerke: " + String(currentSpeakerDb, 0) + " dB";
}

void handleSerialCommand(char cmd) {
    switch (cmd) {
        case 's':
        case 'S':
            runSdTest();
            break;

        case 'i':
        case 'I':
            runI2cScan();
            break;

        case 'd':
        case 'D':
            refreshDisplay();
            Serial.println("[Display] RB-TFT1.8 Testbild aktualisiert.");
            break;

        case 't':
        case 'T':
            runPlayTone();
            break;

        case '+':
            adjustSpeakerDb(3.0f);
            break;

        case '-':
            adjustSpeakerDb(-3.0f);
            break;

        default:
            break;
    }
}

}  // namespace

void setup() {
    spiBusInitShared();

    Serial.begin(SERIAL_BAUD_RATE);
    const uint32_t serialStartMs = millis();
    while (!Serial && (millis() - serialStartMs < 3000)) {
        delay(10);
    }

    Serial.println();
    Serial.println("=== Tischkicker Tor-Analysator: M1 Hardware-Bringup (Onboard SD + WebUI) ===");
    Serial.printf("PSRAM: %lu Bytes | Free Heap: %lu Bytes\n",
                  static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreeHeap()));

    // 1. Onboard microSD-Test & Dataset-Ordner (/dataset/...)
    runSdTest();

    // 2. I2C-Scan (WM8960 @ 0x1A)
    audioScanI2C(&wm8960Found);

    // 3. RB-TFT1.8 (ST7735R, gemeinsamer SPI-Bus)
    displayInit();
    refreshDisplay();
    Serial.println("[Display] RB-TFT1.8 Testbild gezeichnet.");

    // 4. WM8960 + I2S_NUM_1 + 440 Hz Speaker-Test
    if (wm8960Found) {
        audioReady = audioInitWM8960AndI2S1(currentSpeakerDb);
        if (audioReady) {
            audioPlayTestTone(440.0f, 500, 0.55f);
        }
    } else {
        Serial.println("[Audio] WM8960 (0x1A) nicht gefunden — I2C (D4/D5), VIN=5V & GND pruefen.");
    }

    // 5. Handy-Webinterface (Wi-Fi SoftAP + Captive Portal)
    WebUiCallbacks webCallbacks;
    webCallbacks.onSdTest = []() { return runSdTest(); };
    webCallbacks.onI2cScan = []() { return runI2cScan(); };
    webCallbacks.onDisplayRefresh = []() {
        refreshDisplay();
        return String("Display aktualisiert.");
    };
    webCallbacks.onPlayTone = []() { return runPlayTone(); };
    webCallbacks.onAdjustVolume = [](float deltaDb) { return adjustSpeakerDb(deltaDb); };
    webCallbacks.onRecordClip = [](const String& label, const String& channel) {
        return "Aufnahme (" + label + ", " + channel + ") wird in M2 aktiviert — Klasse & Kanal sind gespeichert.";
    };
    webCallbacks.onScoreUndo = []() { return String("Scoreboard-Logik folgt in M5 (aktuell 0:0)."); };
    webCallbacks.onScoreReset = []() { return String("Scoreboard-Logik folgt in M5 (aktuell 0:0)."); };
    webCallbacks.onRefreshState = [](WebUiState* out) {
        if (!out) {
            return;
        }
        out->sdOk = sdStatus.mounted && sdStatus.rwOk;
        out->sdSizeMb = sdStatus.cardSizeMb;
        out->wm8960Found = wm8960Found;
        out->audioReady = audioReady;
        out->speakerDb = currentSpeakerDb;
        out->clipsGoal = cachedClipsGoal;
        out->clipsPostHit = cachedClipsPostHit;
        out->clipsPlayNoise = cachedClipsPlayNoise;
        out->clipsSilence = cachedClipsSilence;
    };
    webUiInit(webCallbacks);

    printHelp();
}

void loop() {
    webUiLoop();

    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c != '\r' && c != '\n' && c != ' ') {
            handleSerialCommand(c);
        }
    }
}
