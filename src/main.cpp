#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <string.h>
#include "audio_io.h"
#include "config.h"
#include "display_ui.h"
#include "sd_storage.h"
#include "web_ui.h"

namespace {

constexpr float DEFAULT_SPEAKER_DB = -3.0f;
constexpr float DEFAULT_MIC_GAIN_DB = 0.0f;
constexpr size_t LOOP_AUDIO_CHUNK = 256;  // 16 ms @ 16 kHz

SdStatus sdStatus = {false, 0, 0, 0, 0, false};
bool wm8960Found = false;
bool audioReady = false;
bool pdmT1Ready = false;
float currentSpeakerDb = DEFAULT_SPEAKER_DB;
float currentT1GainDb = 0.0f;
float currentMicGainDb = DEFAULT_MIC_GAIN_DB;

uint32_t cachedClipsGoal = 0;
uint32_t cachedClipsPostHit = 0;
uint32_t cachedClipsPlayNoise = 0;
uint32_t cachedClipsSilence = 0;

String activeClass = "goal";
String activeChannel = "both";
bool autoTriggerEnabled = false;
bool isRecording = false;
bool serialPlotterMode = false;

float liveRmsT1 = 0.0f;
float liveRmsT2 = 0.0f;
uint32_t lastDisplayMs = 0;
uint32_t lastAutoRecMs = 0;

// PSRAM buffers (allocated in setup() via ps_malloc)
int16_t* clipT1 = nullptr;
int16_t* clipT2 = nullptr;
int16_t* preT1 = nullptr;
int16_t* preT2 = nullptr;
size_t preWriteIdx = 0;

int16_t chunkT1[LOOP_AUDIO_CHUNK];
int16_t chunkT2[LOOP_AUDIO_CHUNK];

void printHelp() {
    Serial.println();
    Serial.println("Befehle: [r] Aufnahme 1.5s | [1-4] Klasse | [a] Auto-Trigger | [p] RMS-Plotter");
    Serial.println("         [s] SD-Test | [i] I2C-Scan | [d] Display | [t] 440Hz-Ton | [+/-] Speaker dB");
}

void refreshDisplay() {
    displayShowRecorderStatus(activeClass.c_str(),
                              activeChannel.c_str(),
                              autoTriggerEnabled,
                              isRecording,
                              cachedClipsGoal,
                              cachedClipsPostHit,
                              cachedClipsPlayNoise,
                              cachedClipsSilence,
                              liveRmsT1,
                              liveRmsT2);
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
    Serial.printf("[Audio] Speaker Volume: %.0f dB\n", currentSpeakerDb);
    return "Speaker-Lautstaerke: " + String(currentSpeakerDb, 0) + " dB";
}

String adjustT1GainDb(float deltaDb) {
    currentT1GainDb += deltaDb;
    if (currentT1GainDb > 24.0f) {
        currentT1GainDb = 24.0f;
    } else if (currentT1GainDb < -18.0f) {
        currentT1GainDb = -18.0f;
    }
    audioSetT1GainDB(currentT1GainDb);
    Serial.printf("[Audio] T1 Gain: %.0f dB\n", currentT1GainDb);
    return "T1 Gain: " + String(currentT1GainDb, 0) + " dB";
}

String adjustMicGainDb(float deltaDb) {
    currentMicGainDb += deltaDb;
    if (currentMicGainDb > 30.0f) {
        currentMicGainDb = 30.0f;
    } else if (currentMicGainDb < -17.25f) {
        currentMicGainDb = -17.25f;
    }
    audioSetMicGainDB(currentMicGainDb);
    Serial.printf("[Audio] T2 Mic-Gain: %.1f dB\n", currentMicGainDb);
    return "T2 Mic-Gain: " + String(currentMicGainDb, 0) + " dB";
}

void copyPreTriggerToClip(const int16_t* preBuf, int16_t* clipBuf) {
    if (!preBuf || !clipBuf) {
        return;
    }
    const size_t firstPart = PRE_TRIGGER_SAMPLES - preWriteIdx;
    memcpy(clipBuf, preBuf + preWriteIdx, firstPart * sizeof(int16_t));
    if (preWriteIdx > 0) {
        memcpy(clipBuf + firstPart, preBuf, preWriteIdx * sizeof(int16_t));
    }
}

String recordClipNow(const String& label, const String& channel, bool usePreTrigger) {
    if (!sdStatus.mounted) {
        return "Aufnahme fehlgeschlagen: microSD nicht gemountet.";
    }
    if (clipT1 == nullptr || clipT2 == nullptr) {
        return "Aufnahme fehlgeschlagen: PSRAM-Puffer fehlt.";
    }

    activeClass = label;
    activeChannel = channel;
    const bool wantT1 = (channel == "both" || channel == "t1");
    const bool wantT2 = (channel == "both" || channel == "t2");

    isRecording = true;
    refreshDisplay();

    size_t filled = 0;
    if (usePreTrigger && preT1 != nullptr && preT2 != nullptr) {
        if (wantT1) copyPreTriggerToClip(preT1, clipT1);
        if (wantT2) copyPreTriggerToClip(preT2, clipT2);
        filled = PRE_TRIGGER_SAMPLES;
    }

    while (filled < RECORD_CLIP_SAMPLES) {
        const size_t remaining = RECORD_CLIP_SAMPLES - filled;
        const size_t need = (remaining < LOOP_AUDIO_CHUNK) ? remaining : LOOP_AUDIO_CHUNK;

        size_t got1 = 0;
        size_t got2 = 0;
        if (wantT1 && pdmT1Ready) {
            got1 = audioReadT1(clipT1 + filled, need, 100);
        }
        if (wantT2 && audioReady) {
            got2 = audioReadT2(clipT2 + filled, need, 100);
        }

        size_t step = need;
        if (wantT1 && pdmT1Ready && got1 < step) step = got1;
        if (wantT2 && audioReady && got2 < step) step = got2;
        if (step == 0) {
            // Fallback so recording never deadlocks if one mic is unavailable
            if (wantT1) memset(clipT1 + filled, 0, need * sizeof(int16_t));
            if (wantT2) memset(clipT2 + filled, 0, need * sizeof(int16_t));
            step = need;
            delay(16);
        }
        filled += step;
        webUiLoop();
    }

    String savedMsg = "Gespeichert:";
    bool anyOk = false;

    if (wantT1) {
        const String path1 = sdBuildNextClipPath(label.c_str(), "t1");
        if (path1.length() > 0 && sdWriteWav16kMono(path1.c_str(), clipT1, RECORD_CLIP_SAMPLES)) {
            Serial.printf("[REC] T1 gespeichert: %s\n", path1.c_str());
            savedMsg += " " + path1;
            anyOk = true;
        }
    }
    if (wantT2) {
        const String path2 = sdBuildNextClipPath(label.c_str(), "t2");
        if (path2.length() > 0 && sdWriteWav16kMono(path2.c_str(), clipT2, RECORD_CLIP_SAMPLES)) {
            Serial.printf("[REC] T2 gespeichert: %s\n", path2.c_str());
            savedMsg += " " + path2;
            anyOk = true;
        }
    }

    refreshClipCounts();
    isRecording = false;
    refreshDisplay();

    return anyOk ? savedMsg : "Fehler beim Schreiben der WAV-Datei auf microSD!";
}

void handleSerialCommand(char cmd) {
    switch (cmd) {
        case 'r':
        case 'R':
            Serial.println(recordClipNow(activeClass, activeChannel, false));
            break;

        case '1': activeClass = "goal"; Serial.println("[REC] Klasse: goal"); refreshDisplay(); break;
        case '2': activeClass = "post_hit"; Serial.println("[REC] Klasse: post_hit"); refreshDisplay(); break;
        case '3': activeClass = "play_noise"; Serial.println("[REC] Klasse: play_noise"); refreshDisplay(); break;
        case '4': activeClass = "silence"; Serial.println("[REC] Klasse: silence"); refreshDisplay(); break;

        case 'a':
        case 'A':
            autoTriggerEnabled = !autoTriggerEnabled;
            Serial.printf("[REC] Auto-Trigger: %s\n", autoTriggerEnabled ? "EIN" : "AUS");
            refreshDisplay();
            break;

        case 'p':
        case 'P':
            serialPlotterMode = !serialPlotterMode;
            Serial.printf("[Audio] RMS-Plotter: %s\n", serialPlotterMode ? "EIN" : "AUS");
            break;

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
            Serial.println("[Display] RB-TFT1.8 aktualisiert.");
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

        case 'L': {
            const char* labels[] = {"goal", "post_hit", "play_noise", "silence"};
            for (const char* lbl : labels) {
                const String dirPath = String(SD_DATASET_ROOT) + "/" + lbl;
                File dir = SD.open(dirPath);
                if (!dir || !dir.isDirectory()) {
                    if (dir) dir.close();
                    continue;
                }
                while (true) {
                    File entry = dir.openNextFile();
                    if (!entry) break;
                    if (!entry.isDirectory()) {
                        String name = entry.name();
                        String lower = name;
                        lower.toLowerCase();
                        if (lower.endsWith(".wav")) {
                            const int slash = name.lastIndexOf('/');
                            const String base = (slash >= 0) ? name.substring(slash + 1) : name;
                            Serial.printf("FILE %s/%s %lu\n",
                                          dirPath.c_str(),
                                          base.c_str(),
                                          static_cast<unsigned long>(entry.size()));
                        }
                    }
                    entry.close();
                }
                dir.close();
            }
            Serial.println("END_LIST");
            break;
        }

        case 'G': {
            String path = Serial.readStringUntil('\n');
            path.trim();
            File f = SD.open(path, FILE_READ);
            if (!f || f.isDirectory()) {
                if (f) f.close();
                Serial.println("ERR_OPEN");
                break;
            }
            const size_t totalSize = f.size();
            Serial.printf("BEGIN %lu\n", static_cast<unsigned long>(totalSize));
            uint8_t buf[512];
            while (f.available()) {
                const size_t n = f.read(buf, sizeof(buf));
                if (n > 0) {
                    Serial.write(buf, n);
                }
            }
            f.close();
            Serial.flush();
            Serial.println();
            Serial.println("END_FILE");
            break;
        }

        case 'X': {
            String path = Serial.readStringUntil('\n');
            path.trim();
            if (!path.startsWith(String(SD_DATASET_ROOT) + "/")) {
                Serial.printf("DELETE_FAIL %s\n", path.c_str());
                break;
            }
            const bool ok = SD.remove(path);
            refreshClipCounts();
            refreshDisplay();
            Serial.printf("%s %s\n", ok ? "DELETED" : "DELETE_FAIL", path.c_str());
            break;
        }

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
    Serial.println("=== Tischkicker Tor-Analysator: M2 Dual-Audio WAV-Recorder ===");
    Serial.printf("PSRAM: %lu Bytes | Free Heap: %lu Bytes\n",
                  static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreeHeap()));

    // PSRAM-Puffer fuer 1.5s Clips + 0.3s Pre-Trigger-Ringpuffer
    clipT1 = static_cast<int16_t*>(ps_malloc(RECORD_CLIP_SAMPLES * sizeof(int16_t)));
    clipT2 = static_cast<int16_t*>(ps_malloc(RECORD_CLIP_SAMPLES * sizeof(int16_t)));
    preT1 = static_cast<int16_t*>(ps_malloc(PRE_TRIGGER_SAMPLES * sizeof(int16_t)));
    preT2 = static_cast<int16_t*>(ps_malloc(PRE_TRIGGER_SAMPLES * sizeof(int16_t)));
    if (preT1) memset(preT1, 0, PRE_TRIGGER_SAMPLES * sizeof(int16_t));
    if (preT2) memset(preT2, 0, PRE_TRIGGER_SAMPLES * sizeof(int16_t));
    Serial.printf("[PSRAM] Recorder-Puffer: %s\n",
                  (clipT1 && clipT2 && preT1 && preT2) ? "OK" : "FAIL");

    // 1. Onboard microSD-Test & Dataset-Ordner (/dataset/...)
    runSdTest();

    // 2. I2C-Scan (WM8960 @ 0x1A)
    audioScanI2C(&wm8960Found);

    // 3. RB-TFT1.8 (ST7735R, gemeinsamer SPI-Bus)
    displayInit();

    // 4. Audio-Init: T1 (PDM I2S0) + T2/Speaker (WM8960 I2S1 Full-Duplex)
    pdmT1Ready = audioInitPdmT1();
    if (wm8960Found) {
        audioReady = audioInitWM8960AndI2S1(currentSpeakerDb);
        if (audioReady) {
            audioPlayTestTone(440.0f, 300, 0.55f);
        }
    } else {
        Serial.println("[Audio] WM8960 (0x1A) nicht gefunden — I2C (D4/D5), VIN=5V & GND pruefen.");
    }

    refreshDisplay();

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
    webCallbacks.onAdjustT1Gain = [](float deltaDb) { return adjustT1GainDb(deltaDb); };
    webCallbacks.onAdjustMicGain = [](float deltaDb) { return adjustMicGainDb(deltaDb); };
    webCallbacks.onRecordClip = [](const String& label, const String& channel) {
        return recordClipNow(label, channel, false);
    };
    webCallbacks.onDeleteFile = [](const String& path) -> String {
        if (!sdStatus.mounted || !path.startsWith(String(SD_DATASET_ROOT) + "/") || path.indexOf("..") >= 0) {
            return "Ungueltiger Dateipfad.";
        }
        const bool ok = SD.remove(path);
        refreshClipCounts();
        refreshDisplay();
        return ok ? String("Geloescht: " + path) : String("Loeschen fehlgeschlagen: " + path);
    };
    webCallbacks.onAutoTriggerChanged = [](bool enabled) {
        autoTriggerEnabled = enabled;
        lastAutoRecMs = millis();
        refreshDisplay();
    };
    webCallbacks.onScoreUndo = []() { return String("Scoreboard-Logik folgt in M5 (aktuell 0:0)."); };
    webCallbacks.onScoreReset = []() { return String("Scoreboard-Logik folgt in M5 (aktuell 0:0)."); };
    webCallbacks.onRefreshState = [](WebUiState* out) {
        if (!out) {
            return;
        }
        activeClass = out->selectedClass;
        activeChannel = out->selectedChannel;
        autoTriggerEnabled = out->autoTrigger;

        out->sdOk = sdStatus.mounted && sdStatus.rwOk;
        out->sdSizeMb = sdStatus.cardSizeMb;
        out->wm8960Found = wm8960Found;
        out->audioReady = audioReady;
        out->speakerDb = currentSpeakerDb;
        out->t1GainDb = currentT1GainDb;
        out->micGainDb = currentMicGainDb;
        out->rmsT1 = liveRmsT1;
        out->rmsT2 = liveRmsT2;
        out->isRecording = isRecording;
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

    // Kontinuierlich 16-ms-Bloecke von T1 & T2 lesen (Pre-Trigger + Live-RMS)
    size_t n1 = 0;
    size_t n2 = 0;
    float rms1 = 0.0f;
    float rms2 = 0.0f;

    if (pdmT1Ready) {
        n1 = audioReadT1(chunkT1, LOOP_AUDIO_CHUNK, 30);
        if (n1 > 0) {
            rms1 = audioComputeRms(chunkT1, n1);
            liveRmsT1 = (rms1 > liveRmsT1 * 0.82f) ? rms1 : (liveRmsT1 * 0.82f);
        }
    }
    if (audioReady) {
        n2 = audioReadT2(chunkT2, LOOP_AUDIO_CHUNK, 30);
        if (n2 > 0) {
            rms2 = audioComputeRms(chunkT2, n2);
            liveRmsT2 = (rms2 > liveRmsT2 * 0.82f) ? rms2 : (liveRmsT2 * 0.82f);
        }
    }

    // In Pre-Trigger-Ringpuffer schreiben
    const size_t ringStep = (n1 > 0) ? n1 : n2;
    if (ringStep > 0 && preT1 != nullptr && preT2 != nullptr) {
        for (size_t i = 0; i < ringStep; ++i) {
            preT1[preWriteIdx] = (i < n1) ? chunkT1[i] : 0;
            preT2[preWriteIdx] = (i < n2) ? chunkT2[i] : 0;
            preWriteIdx = (preWriteIdx + 1) % PRE_TRIGGER_SAMPLES;
        }
    }

    if (serialPlotterMode && ringStep > 0) {
        Serial.printf("T1:%.4f,T2:%.4f\n", rms1, rms2);
    }

    // Auto-Trigger bei Schuss (mit 0.3s Pre-Trigger)
    if (autoTriggerEnabled && !isRecording && (millis() - lastAutoRecMs >= AUTO_TRIGGER_HOLD_MS)) {
        float triggerLevel = 0.0f;
        if (activeChannel == "t1") {
            triggerLevel = rms1;
        } else if (activeChannel == "t2") {
            triggerLevel = rms2;
        } else {
            triggerLevel = (rms1 > rms2) ? rms1 : rms2;
        }
        if (triggerLevel >= AUTO_TRIGGER_RMS) {
            lastAutoRecMs = millis();
            Serial.printf("[AUTO] Trigger (RMS=%.4f) -> nehme %s (%s) auf...\n",
                          triggerLevel, activeClass.c_str(), activeChannel.c_str());
            Serial.println(recordClipNow(activeClass, activeChannel, true));
            lastAutoRecMs = millis();
        }
    }

    if (!isRecording && (millis() - lastDisplayMs >= 450)) {
        lastDisplayMs = millis();
        refreshDisplay();
    }
}
