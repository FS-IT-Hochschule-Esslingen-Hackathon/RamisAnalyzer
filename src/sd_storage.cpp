#include "sd_storage.h"

#include <FS.h>
#include <SD.h>
#include <SPI.h>
#include <string.h>
#include "config.h"

namespace {

bool spiInitialized = false;
bool sdMounted = false;

constexpr const char* DATASET_LABELS[] = {
    "goal",
    "post_hit",
    "play_noise",
    "silence",
};

void fillSdStatus(SdStatus* out, bool rwOk) {
    if (out == nullptr) return;
    out->mounted = sdMounted;
    out->rwOk = rwOk;
    if (!sdMounted) {
        out->cardType = CARD_NONE;
        out->cardSizeMb = 0;
        out->totalMb = 0;
        out->usedMb = 0;
        return;
    }
    out->cardType = SD.cardType();
    out->cardSizeMb = SD.cardSize() / (1024ULL * 1024ULL);
    out->totalMb = SD.totalBytes() / (1024ULL * 1024ULL);
    out->usedMb = SD.usedBytes() / (1024ULL * 1024ULL);
}

void writeLe16(uint8_t* dst, uint16_t val) {
    dst[0] = static_cast<uint8_t>(val & 0xFF);
    dst[1] = static_cast<uint8_t>((val >> 8) & 0xFF);
}

void writeLe32(uint8_t* dst, uint32_t val) {
    dst[0] = static_cast<uint8_t>(val & 0xFF);
    dst[1] = static_cast<uint8_t>((val >> 8) & 0xFF);
    dst[2] = static_cast<uint8_t>((val >> 16) & 0xFF);
    dst[3] = static_cast<uint8_t>((val >> 24) & 0xFF);
}

}  // namespace

void spiBusInitShared() {
    if (spiInitialized) {
        return;
    }
    pinMode(PIN_SD_CS, OUTPUT);
    digitalWrite(PIN_SD_CS, HIGH);
    pinMode(PIN_TFT_CS, OUTPUT);
    digitalWrite(PIN_TFT_CS, HIGH);

    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
    spiInitialized = true;
}

const char* sdCardTypeName(uint8_t cardType) {
    switch (cardType) {
        case CARD_NONE: return "NONE";
        case CARD_MMC:  return "MMC";
        case CARD_SD:   return "SDSC";
        case CARD_SDHC: return "SDHC";
        default:        return "UNKNOWN";
    }
}

bool sdInit(SdStatus* statusOut) {
    spiBusInitShared();

    if (sdMounted) {
        fillSdStatus(statusOut, true);
        return true;
    }

    if (!SD.begin(PIN_SD_CS, SPI, SD_SPI_FREQ_HZ)) {
        sdMounted = false;
        fillSdStatus(statusOut, false);
        Serial.println("[SD] ERROR: SD.begin() failed (no card, not FAT32, or contact issue).");
        return false;
    }

    if (SD.cardType() == CARD_NONE) {
        SD.end();
        sdMounted = false;
        fillSdStatus(statusOut, false);
        Serial.println("[SD] ERROR: No SD card inserted.");
        return false;
    }

    sdMounted = true;
    fillSdStatus(statusOut, false);
    Serial.printf("[SD] Mounted %s (%llu MB total, %llu MB used).\n",
                  sdCardTypeName(SD.cardType()),
                  static_cast<unsigned long long>(SD.totalBytes() / (1024ULL * 1024ULL)),
                  static_cast<unsigned long long>(SD.usedBytes() / (1024ULL * 1024ULL)));
    return true;
}

bool sdEnsureDatasetDirs() {
    if (!sdMounted && !sdInit()) {
        return false;
    }

    if (!SD.exists(SD_DATASET_ROOT) && !SD.mkdir(SD_DATASET_ROOT)) {
        Serial.printf("[SD] ERROR: Failed to create %s\n", SD_DATASET_ROOT);
        return false;
    }

    for (const char* label : DATASET_LABELS) {
        String dirPath = String(SD_DATASET_ROOT) + "/" + label;
        if (!SD.exists(dirPath.c_str()) && !SD.mkdir(dirPath.c_str())) {
            Serial.printf("[SD] ERROR: Failed to create %s\n", dirPath.c_str());
            return false;
        }
    }
    return true;
}

bool sdRunSelfTest(SdStatus* statusOut) {
    if (!sdInit(statusOut)) {
        return false;
    }

    const char* testPath = "/sd_m1_test.txt";
    const char* payload = "XIAO_SD_OK";

    File wf = SD.open(testPath, FILE_WRITE);
    if (!wf) {
        fillSdStatus(statusOut, false);
        Serial.println("[SD] ERROR: Self-test open(FILE_WRITE) failed.");
        return false;
    }
    const size_t written = wf.print(payload);
    wf.close();

    File rf = SD.open(testPath, FILE_READ);
    String readBack;
    if (rf) {
        readBack = rf.readString();
        rf.close();
    }
    const bool deleted = SD.remove(testPath);
    const bool rwOk = (written == strlen(payload)) && (readBack == payload) && deleted;

    fillSdStatus(statusOut, rwOk);
    Serial.printf("[SD] Read/Write/Delete self-test: %s\n", rwOk ? "OK" : "FAILED");
    return rwOk;
}

String sdBuildNextClipPath(const char* label, const char* channelTag) {
    if (!sdMounted && !sdInit()) {
        return String();
    }
    sdEnsureDatasetDirs();

    for (uint32_t idx = 1; idx <= 9999; ++idx) {
        char buf[96];
        snprintf(buf, sizeof(buf), "%s/%s/%s_%s_%04lu.wav",
                 SD_DATASET_ROOT,
                 label,
                 label,
                 channelTag,
                 static_cast<unsigned long>(idx));
        if (!SD.exists(buf)) {
            return String(buf);
        }
    }
    return String();
}

bool sdWriteWav16kMono(const char* path, const int16_t* samples, size_t sampleCount) {
    if ((!sdMounted && !sdInit()) || path == nullptr || samples == nullptr || sampleCount == 0) {
        return false;
    }

    const uint32_t dataBytes = static_cast<uint32_t>(sampleCount * sizeof(int16_t));
    const uint32_t byteRate = AUDIO_SAMPLE_RATE * sizeof(int16_t);

    uint8_t header[44];
    memcpy(header + 0, "RIFF", 4);
    writeLe32(header + 4, 36 + dataBytes);
    memcpy(header + 8, "WAVE", 4);
    memcpy(header + 12, "fmt ", 4);
    writeLe32(header + 16, 16);
    writeLe16(header + 20, 1);  // PCM
    writeLe16(header + 22, 1);  // Mono
    writeLe32(header + 24, AUDIO_SAMPLE_RATE);
    writeLe32(header + 28, byteRate);
    writeLe16(header + 32, sizeof(int16_t));
    writeLe16(header + 34, AUDIO_BITS_PER_SAMPLE);
    memcpy(header + 36, "data", 4);
    writeLe32(header + 40, dataBytes);

    File f = SD.open(path, FILE_WRITE);
    if (!f) {
        Serial.printf("[SD] ERROR: Failed to open %s for WAV write.\n", path);
        return false;
    }

    const size_t hdrWritten = f.write(header, sizeof(header));
    const size_t pcmWritten = f.write(reinterpret_cast<const uint8_t*>(samples), dataBytes);
    f.close();

    const bool ok = (hdrWritten == sizeof(header)) && (pcmWritten == dataBytes);
    if (!ok) {
        Serial.printf("[SD] ERROR: Incomplete WAV write to %s (%u/%u bytes).\n",
                      path,
                      static_cast<unsigned>(pcmWritten),
                      static_cast<unsigned>(dataBytes));
    }
    return ok;
}

uint32_t sdCountClipsInClass(const char* label) {
    if (!sdMounted || label == nullptr || label[0] == '\0') {
        return 0;
    }

    const String dirPath = String(SD_DATASET_ROOT) + "/" + label;
    File dir = SD.open(dirPath);
    if (!dir || !dir.isDirectory()) {
        if (dir) {
            dir.close();
        }
        return 0;
    }

    uint32_t count = 0;
    while (true) {
        File entry = dir.openNextFile();
        if (!entry) {
            break;
        }
        if (!entry.isDirectory()) {
            String name = entry.name();
            name.toLowerCase();
            if (name.endsWith(".wav")) {
                ++count;
            }
        }
        entry.close();
    }
    dir.close();
    return count;
}
