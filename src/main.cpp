#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <ice447-project-1_inferencing.h>
#include <string.h>
#include "audio_io.h"
#include "config.h"
#include "display_ui.h"
#include "sd_storage.h"
#include "web_ui.h"

namespace {

constexpr float DEFAULT_SPEAKER_DB = -3.0f;
constexpr float DEFAULT_MIC_GAIN_DB = -6.0f;
constexpr size_t AUDIO_CHUNK_SAMPLES = 256;  // 16 ms @ 16 kHz
constexpr size_t UNDO_HISTORY_MAX = 64;

SdStatus sdStatus = {false, 0, 0, 0, 0, false};
bool wm8960Found = false;
bool audioReady = false;
bool pdmT1Ready = false;
float currentSpeakerDb = DEFAULT_SPEAKER_DB;
float currentT1GainDb = 0.0f;
float currentMicGainDb = DEFAULT_MIC_GAIN_DB;

// Mode & Match state
String appMode = "match";  // "match" | "recorder"
uint16_t scoreT1 = 0;
uint16_t scoreT2 = 0;
uint8_t undoHistory[UNDO_HISTORY_MAX];
size_t undoDepth = 0;
String lastEventText = "Bereit.";
uint32_t lastInferMs = 0;
uint32_t lastInferRunMs = 0;
uint32_t cooldownUntilMs = 0;
uint32_t goalHighlightUntilMs = 0;
volatile uint32_t muteUntilMs = 0;
volatile bool isPlayingAudio = false;
volatile bool playJubelRequested = false;

// Recorder state
uint32_t cachedClipsGoal = 0;
uint32_t cachedClipsPostHit = 0;
uint32_t cachedClipsPlayNoise = 0;
uint32_t cachedClipsSilence = 0;
String activeClass = "goal";
String activeChannel = "both";
bool autoTriggerEnabled = false;
volatile bool isRecording = false;
volatile bool recUsePreTrigger = false;
volatile size_t recFilled = 0;
volatile bool recCaptureDone = false;
bool serialPlotterMode = false;

volatile float liveRmsT1 = 0.0f;
volatile float liveRmsT2 = 0.0f;
uint32_t lastDisplayMs = 0;
uint32_t lastAutoRecMs = 0;
String lastDisplayedState = "";

// PSRAM buffers (allocated in setup() via ps_malloc)
int16_t* rbT1 = nullptr;
int16_t* rbT2 = nullptr;
int16_t* snapT1 = nullptr;
int16_t* snapT2 = nullptr;
int16_t* clipT1 = nullptr;
int16_t* clipT2 = nullptr;
int16_t* preT1 = nullptr;
int16_t* preT2 = nullptr;
int16_t* jubelPcm = nullptr;
size_t jubelSamples = 0;

size_t rbWriteIdx = 0;
size_t preWriteIdx = 0;
portMUX_TYPE audioMux = portMUX_INITIALIZER_UNLOCKED;

int16_t chunkT1[AUDIO_CHUNK_SAMPLES];
int16_t chunkT2[AUDIO_CHUNK_SAMPLES];

const char* currentMatchStateLabel() {
    const uint32_t now = millis();
    if (isPlayingAudio || now < muteUntilMs) {
        return "PLAYING";
    }
    if (now < cooldownUntilMs) {
        return "COOLDOWN";
    }
    return "READY";
}

void printHelp() {
    Serial.println();
    Serial.println("Befehle: [m] Modus MATCH/RECORDER | [1]/[2] Test-Tor | [u] UNDO | [x] RESET | [j] Jubel");
    Serial.println("         [r] Aufnahme 1.5s | [a] Auto-Trigger | [p] RMS-Plotter | [s] SD | [t] 440Hz | [+/-] Vol");
}

void refreshDisplay() {
    if (appMode == "recorder") {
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
        return;
    }

    const bool highlight = millis() < goalHighlightUntilMs;
    displayShowScoreboard(
        scoreT1, scoreT2, currentMatchStateLabel(), lastEventText.c_str(), highlight);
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

void copyRingBufferLinear(const int16_t* ring, size_t writeIdx, size_t capacity, int16_t* dst) {
    const size_t firstPart = capacity - writeIdx;
    memcpy(dst, ring + writeIdx, firstPart * sizeof(int16_t));
    if (writeIdx > 0) {
        memcpy(dst + firstPart, ring, writeIdx * sizeof(int16_t));
    }
}

bool runChannelInference(const int16_t* pcm16k, float* goalProbOut, uint32_t* inferMsOut) {
    *goalProbOut = 0.0f;
    *inferMsOut = 0;
    if (pcm16k == nullptr) {
        return false;
    }

    signal_t signal;
    signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    signal.get_data = [pcm16k](size_t offset, size_t length, float* outPtr) -> int {
        return numpy::int16_to_float(pcm16k + offset, outPtr, length);
    };

    const uint32_t t0 = millis();
    ei_impulse_result_t result = {0};
    const EI_IMPULSE_ERROR err = run_classifier(&signal, &result, false);
    *inferMsOut = millis() - t0;

    if (err != EI_IMPULSE_OK) {
        Serial.printf("[AI] run_classifier error: %d\n", static_cast<int>(err));
        return false;
    }

    for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ++ix) {
        if (strcmp(result.classification[ix].label, "goal") == 0) {
            *goalProbOut = result.classification[ix].value;
            break;
        }
    }
    return true;
}

String registerGoal(int team, float confidence) {
    if (team == 1) {
        ++scoreT1;
    } else {
        ++scoreT2;
    }
    if (undoDepth < UNDO_HISTORY_MAX) {
        undoHistory[undoDepth++] = static_cast<uint8_t>(team);
    }

    const int pct = static_cast<int>(confidence * 100.0f + 0.5f);
    char ev[40];
    snprintf(ev, sizeof(ev), "TOR T%d! (%d%%)", team, pct);
    lastEventText = ev;

    const uint32_t now = millis();
    cooldownUntilMs = now + GOAL_COOLDOWN_MS;
    goalHighlightUntilMs = now + GOAL_COOLDOWN_MS;
    playJubelRequested = true;

    Serial.printf("[GOAL] %s | Score: T1 %u : %u T2\n", ev, scoreT1, scoreT2);
    refreshDisplay();
    return String(ev) + " -> " + String(scoreT1) + ":" + String(scoreT2);
}

String undoLastGoal() {
    if (undoDepth == 0) {
        return "Kein Tor zum Rueckgaengigmachen.";
    }
    const uint8_t lastTeam = undoHistory[--undoDepth];
    if (lastTeam == 1 && scoreT1 > 0) --scoreT1;
    if (lastTeam == 2 && scoreT2 > 0) --scoreT2;
    lastEventText = "UNDO T" + String(lastTeam);
    goalHighlightUntilMs = 0;
    refreshDisplay();
    Serial.printf("[SCORE] UNDO -> T1 %u : %u T2\n", scoreT1, scoreT2);
    return "UNDO: " + String(scoreT1) + ":" + String(scoreT2);
}

String resetScore() {
    scoreT1 = 0;
    scoreT2 = 0;
    undoDepth = 0;
    cooldownUntilMs = 0;
    goalHighlightUntilMs = 0;
    lastEventText = "Spielstand 0:0";
    refreshDisplay();
    Serial.println("[SCORE] RESET -> 0 : 0");
    return "Scoreboard zurueckgesetzt (0:0).";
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
    return "Audio nicht bereit (WM8960 0x1A fehlt).";
}

String adjustSpeakerDb(float deltaDb) {
    currentSpeakerDb += deltaDb;
    if (currentSpeakerDb > 0.0f) currentSpeakerDb = 0.0f;
    if (currentSpeakerDb < -40.0f) currentSpeakerDb = -40.0f;
    audioSetSpeakerVolumeDB(currentSpeakerDb);
    Serial.printf("[Audio] Speaker Volume: %.0f dB\n", currentSpeakerDb);
    return "Speaker-Lautstaerke: " + String(currentSpeakerDb, 0) + " dB";
}

String adjustT1GainDb(float deltaDb) {
    currentT1GainDb += deltaDb;
    if (currentT1GainDb > 24.0f) currentT1GainDb = 24.0f;
    if (currentT1GainDb < -18.0f) currentT1GainDb = -18.0f;
    audioSetT1GainDB(currentT1GainDb);
    Serial.printf("[Audio] T1 Gain: %.0f dB\n", currentT1GainDb);
    return "T1 Gain: " + String(currentT1GainDb, 0) + " dB";
}

String adjustMicGainDb(float deltaDb) {
    currentMicGainDb += deltaDb;
    if (currentMicGainDb > 30.0f) currentMicGainDb = 30.0f;
    if (currentMicGainDb < -17.25f) currentMicGainDb = -17.25f;
    audioSetMicGainDB(currentMicGainDb);
    Serial.printf("[Audio] T2 Gain: %.1f dB\n", currentMicGainDb);
    return "T2 Gain: " + String(currentMicGainDb, 0) + " dB";
}

String recordClipNow(const String& label, const String& channel, bool usePreTrigger) {
    if (!sdStatus.mounted) {
        return "Aufnahme fehlgeschlagen: microSD nicht gemountet.";
    }
    if (clipT1 == nullptr || clipT2 == nullptr) {
        return "Aufnahme fehlgeschlagen: PSRAM-Puffer fehlt.";
    }
    if (isRecording) {
        return "Aufnahme laeuft bereits.";
    }

    activeClass = label;
    activeChannel = channel;
    const bool wantT1 = (channel == "both" || channel == "t1");
    const bool wantT2 = (channel == "both" || channel == "t2");

    if (usePreTrigger && preT1 != nullptr && preT2 != nullptr) {
        portENTER_CRITICAL(&audioMux);
        if (wantT1) copyRingBufferLinear(preT1, preWriteIdx, PRE_TRIGGER_SAMPLES, clipT1);
        if (wantT2) copyRingBufferLinear(preT2, preWriteIdx, PRE_TRIGGER_SAMPLES, clipT2);
        recFilled = PRE_TRIGGER_SAMPLES;
        portEXIT_CRITICAL(&audioMux);
    } else {
        recFilled = 0;
    }

    recUsePreTrigger = usePreTrigger;
    recCaptureDone = false;
    isRecording = true;
    refreshDisplay();

    const uint32_t waitStart = millis();
    while (!recCaptureDone && (millis() - waitStart < 3000)) {
        webUiLoop();
        delay(5);
    }
    isRecording = false;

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
    refreshDisplay();
    return anyOk ? savedMsg : "Fehler beim Schreiben der WAV-Datei auf microSD!";
}

void audioIoTask(void* /*param*/) {
    while (true) {
        if (playJubelRequested) {
            playJubelRequested = false;
            isPlayingAudio = true;
            if (audioReady) {
                if (jubelPcm != nullptr && jubelSamples > 0) {
                    audioPlayPcmMono(jubelPcm, jubelSamples);
                } else {
                    audioPlayTestTone(880.0f, 350, 0.55f);
                }
            }
            muteUntilMs = millis() + SPK_MUTE_TAIL_MS;
            isPlayingAudio = false;
        }

        size_t n1 = 0;
        size_t n2 = 0;
        if (pdmT1Ready) {
            n1 = audioReadT1(chunkT1, AUDIO_CHUNK_SAMPLES, 30);
        }
        if (audioReady) {
            n2 = audioReadT2(chunkT2, AUDIO_CHUNK_SAMPLES, 30);
        }

        const size_t step = (n1 > 0) ? n1 : n2;
        if (step > 0) {
            if (n1 > 0) {
                const float r1 = audioComputeRms(chunkT1, n1);
                liveRmsT1 = (r1 > liveRmsT1 * 0.82f) ? r1 : (liveRmsT1 * 0.82f);
            }
            if (n2 > 0) {
                const float r2 = audioComputeRms(chunkT2, n2);
                liveRmsT2 = (r2 > liveRmsT2 * 0.82f) ? r2 : (liveRmsT2 * 0.82f);
            }

            if (isRecording && !recCaptureDone && clipT1 != nullptr && clipT2 != nullptr) {
                const size_t rem = RECORD_CLIP_SAMPLES - recFilled;
                const size_t copyN = (step < rem) ? step : rem;
                for (size_t i = 0; i < copyN; ++i) {
                    clipT1[recFilled + i] = (i < n1) ? chunkT1[i] : 0;
                    clipT2[recFilled + i] = (i < n2) ? chunkT2[i] : 0;
                }
                recFilled += copyN;
                if (recFilled >= RECORD_CLIP_SAMPLES) {
                    recCaptureDone = true;
                }
            } else {
                portENTER_CRITICAL(&audioMux);
                for (size_t i = 0; i < step; ++i) {
                    const int16_t s1 = (i < n1) ? chunkT1[i] : 0;
                    const int16_t s2 = (i < n2) ? chunkT2[i] : 0;
                    if (rbT1 && rbT2) {
                        rbT1[rbWriteIdx] = s1;
                        rbT2[rbWriteIdx] = s2;
                        rbWriteIdx = (rbWriteIdx + 1) % AUDIO_WINDOW_SAMPLES;
                    }
                    if (preT1 && preT2) {
                        preT1[preWriteIdx] = s1;
                        preT2[preWriteIdx] = s2;
                        preWriteIdx = (preWriteIdx + 1) % PRE_TRIGGER_SAMPLES;
                    }
                }
                portEXIT_CRITICAL(&audioMux);
            }
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
}

void handleSerialCommand(char cmd) {
    switch (cmd) {
        case 'm':
        case 'M':
            appMode = (appMode == "match") ? "recorder" : "match";
            Serial.printf("[MODE] %s\n", appMode.c_str());
            refreshDisplay();
            break;
        case '1':
            if (appMode == "match") registerGoal(1, 1.0f);
            else { activeClass = "goal"; refreshDisplay(); }
            break;
        case '2':
            if (appMode == "match") registerGoal(2, 1.0f);
            else { activeClass = "post_hit"; refreshDisplay(); }
            break;
        case 'u':
        case 'U':
            undoLastGoal();
            break;
        case 'x':
        case 'X':
            resetScore();
            break;
        case 'j':
        case 'J':
            playJubelRequested = true;
            Serial.println("[Audio] Jubel angefordert.");
            break;
        case 'r':
        case 'R':
            Serial.println(recordClipNow(activeClass, activeChannel, false));
            break;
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
        case 'W': {
            String args = Serial.readStringUntil('\n');
            args.trim();
            const int sp = args.indexOf(' ');
            if (sp <= 0) {
                Serial.println("ERR_ARGS");
                break;
            }
            const String path = args.substring(0, sp);
            const size_t total = static_cast<size_t>(args.substring(sp + 1).toInt());
            if (!sdStatus.mounted || !path.startsWith("/rom/") || total == 0) {
                Serial.println("ERR_PATH");
                break;
            }
            SD.mkdir("/rom");
            File f = SD.open(path, FILE_WRITE);
            if (!f) {
                Serial.println("ERR_OPEN");
                break;
            }
            Serial.println("READY");
            Serial.flush();
            size_t written = 0;
            size_t sinceAck = 0;
            uint8_t buf[256];
            uint32_t lastRx = millis();
            while (written < total && (millis() - lastRx < 5000)) {
                const int avail = Serial.available();
                if (avail > 0) {
                    const size_t toRead = min(static_cast<size_t>(avail), min(sizeof(buf), total - written));
                    const size_t got = Serial.readBytes(buf, toRead);
                    if (got > 0) {
                        f.write(buf, got);
                        written += got;
                        sinceAck += got;
                        lastRx = millis();
                        if (sinceAck >= 256 || written == total) {
                            sinceAck = 0;
                            Serial.write('.');
                            Serial.flush();
                        }
                    }
                } else {
                    delay(1);
                }
            }
            f.close();
            Serial.printf("\nWRITTEN %lu\n", static_cast<unsigned long>(written));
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
    while (!Serial && (millis() - serialStartMs < 2500)) {
        delay(10);
    }

    Serial.println();
    Serial.println("=== Tischkicker Tor-Analysator: M4+M5 Live Match + SD Boot Media ===");
    Serial.printf("PSRAM: %lu Bytes | Free Heap: %lu Bytes\n",
                  static_cast<unsigned long>(ESP.getPsramSize()),
                  static_cast<unsigned long>(ESP.getFreeHeap()));

    // Allocate PSRAM buffers
    rbT1 = static_cast<int16_t*>(ps_malloc(AUDIO_WINDOW_SAMPLES * sizeof(int16_t)));
    rbT2 = static_cast<int16_t*>(ps_malloc(AUDIO_WINDOW_SAMPLES * sizeof(int16_t)));
    snapT1 = static_cast<int16_t*>(ps_malloc(AUDIO_WINDOW_SAMPLES * sizeof(int16_t)));
    snapT2 = static_cast<int16_t*>(ps_malloc(AUDIO_WINDOW_SAMPLES * sizeof(int16_t)));
    clipT1 = static_cast<int16_t*>(ps_malloc(RECORD_CLIP_SAMPLES * sizeof(int16_t)));
    clipT2 = static_cast<int16_t*>(ps_malloc(RECORD_CLIP_SAMPLES * sizeof(int16_t)));
    preT1 = static_cast<int16_t*>(ps_malloc(PRE_TRIGGER_SAMPLES * sizeof(int16_t)));
    preT2 = static_cast<int16_t*>(ps_malloc(PRE_TRIGGER_SAMPLES * sizeof(int16_t)));
    if (rbT1) memset(rbT1, 0, AUDIO_WINDOW_SAMPLES * sizeof(int16_t));
    if (rbT2) memset(rbT2, 0, AUDIO_WINDOW_SAMPLES * sizeof(int16_t));
    if (preT1) memset(preT1, 0, PRE_TRIGGER_SAMPLES * sizeof(int16_t));
    if (preT2) memset(preT2, 0, PRE_TRIGGER_SAMPLES * sizeof(int16_t));

    // 1. SD, I2C, Display, Audio
    runSdTest();
    audioScanI2C(&wm8960Found);
    displayInit();
    pdmT1Ready = audioInitPdmT1();
    if (wm8960Found) {
        audioReady = audioInitWM8960AndI2S1(currentSpeakerDb);
    }

    // 2. Boot Banner (/rom/banner.rgb) + Startup Sound (/rom/boot.wav aus PSRAM, ohne UART-Luecken)
    uint16_t* bannerBuf = static_cast<uint16_t*>(ps_malloc(TFT_HEIGHT * TFT_WIDTH * sizeof(uint16_t)));
    const bool hasBanner = (bannerBuf != nullptr) &&
                           sdReadBannerRgb565(SD_ROM_BANNER_PATH, "/banner.rgb", bannerBuf);
    displayShowBootBanner(hasBanner ? bannerBuf : nullptr);
    if (bannerBuf) free(bannerBuf);

    if (audioReady) {
        int16_t* bootPcm = nullptr;
        size_t bootSamples = 0;
        const bool loadedBoot = sdLoadWav16kMonoToPsram(
            SD_ROM_BOOT_WAV_PATH, "/boot.wav", &bootPcm, &bootSamples);
        Serial.flush();
        if (loadedBoot && bootPcm != nullptr && bootSamples > 0) {
            audioPlayPcmMono(bootPcm, bootSamples);
            free(bootPcm);
        } else {
            if (bootPcm) free(bootPcm);
            audioPlayTestTone(440.0f, 300, 0.55f);
        }
    }

    // 3. Preload jubel.wav into PSRAM so gameplay has zero SD/SPI latency
    sdLoadWav16kMonoToPsram(SD_ROM_JUBEL_WAV_PATH, "/jubel.wav", &jubelPcm, &jubelSamples);

    // 4. Start Core 0 Audio I/O task + Scoreboard + Web-UI
    xTaskCreatePinnedToCore(audioIoTask, "audio_io", 4096, nullptr, 3, nullptr, 0);
    refreshDisplay();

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
    webCallbacks.onSetMode = [](const String& mode) {
        appMode = mode;
        refreshDisplay();
        return "Modus: " + mode;
    };
    webCallbacks.onManualGoal = [](int team) { return registerGoal(team, 1.0f); };
    webCallbacks.onPlayJubel = []() {
        playJubelRequested = true;
        return String("Torjubel wird abgespielt.");
    };
    webCallbacks.onScoreUndo = []() { return undoLastGoal(); };
    webCallbacks.onScoreReset = []() { return resetScore(); };
    webCallbacks.onRefreshState = [](WebUiState* out) {
        if (!out) return;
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
        out->appMode = appMode;
        out->matchState = currentMatchStateLabel();
        out->lastEvent = lastEventText;
        out->lastInferMs = lastInferMs;
        out->scoreT1 = scoreT1;
        out->scoreT2 = scoreT2;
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

    const uint32_t now = millis();
    if (serialPlotterMode && (now - lastDisplayMs >= 50)) {
        Serial.printf("T1:%.4f,T2:%.4f\n", liveRmsT1, liveRmsT2);
    }

    if (appMode == "match") {
        const String stateNow = currentMatchStateLabel();
        if (stateNow != lastDisplayedState) {
            lastDisplayedState = stateNow;
            refreshDisplay();
        }

        if (!isPlayingAudio && now >= muteUntilMs && now >= cooldownUntilMs &&
            (now - lastInferRunMs >= AUDIO_STRIDE_MS)) {
            lastInferRunMs = now;

            if (rbT1 && rbT2 && snapT1 && snapT2) {
                portENTER_CRITICAL(&audioMux);
                const size_t wIdx = rbWriteIdx;
                copyRingBufferLinear(rbT1, wIdx, AUDIO_WINDOW_SAMPLES, snapT1);
                copyRingBufferLinear(rbT2, wIdx, AUDIO_WINDOW_SAMPLES, snapT2);
                portEXIT_CRITICAL(&audioMux);

                const float rms1 = audioComputeRms(snapT1, AUDIO_WINDOW_SAMPLES);
                const float rms2 = audioComputeRms(snapT2, AUDIO_WINDOW_SAMPLES);

                float p1 = 0.0f;
                float p2 = 0.0f;
                uint32_t ms1 = 0;
                uint32_t ms2 = 0;

                if (pdmT1Ready && rms1 >= RMS_ENERGY_GATE) {
                    runChannelInference(snapT1, &p1, &ms1);
                }
                if (audioReady && rms2 >= RMS_ENERGY_GATE) {
                    runChannelInference(snapT2, &p2, &ms2);
                }
                if (ms1 + ms2 > 0) {
                    lastInferMs = (ms1 > ms2) ? ms1 : ms2;
                }

                if (p1 >= GOAL_CONFIDENCE_MIN || p2 >= GOAL_CONFIDENCE_MIN) {
                    int winner = 1;
                    float winConf = p1;
                    if (p1 >= GOAL_CONFIDENCE_MIN && p2 >= GOAL_CONFIDENCE_MIN) {
                        winner = (rms1 >= rms2) ? 1 : 2;
                        winConf = (winner == 1) ? p1 : p2;
                    } else if (p2 >= GOAL_CONFIDENCE_MIN) {
                        winner = 2;
                        winConf = p2;
                    }
                    registerGoal(winner, winConf);
                }
            }
        }
    } else {
        // RECORDER mode
        if (autoTriggerEnabled && !isRecording && (now - lastAutoRecMs >= AUTO_TRIGGER_HOLD_MS)) {
            float lvl = 0.0f;
            if (activeChannel == "t1") lvl = liveRmsT1;
            else if (activeChannel == "t2") lvl = liveRmsT2;
            else lvl = (liveRmsT1 > liveRmsT2) ? liveRmsT1 : liveRmsT2;

            if (lvl >= AUTO_TRIGGER_RMS) {
                lastAutoRecMs = now;
                Serial.println(recordClipNow(activeClass, activeChannel, true));
                lastAutoRecMs = millis();
            }
        }
        if (!isRecording && (now - lastDisplayMs >= 450)) {
            lastDisplayMs = now;
            refreshDisplay();
        }
    }
}
