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

namespace {

uint16_t readLe16From(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readLe32From(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

File openPrimaryOrFallback(const char* primaryPath, const char* fallbackPath, String* usedPathOut) {
    if (!sdMounted && !sdInit()) {
        return File();
    }
    if (primaryPath && SD.exists(primaryPath)) {
        File f = SD.open(primaryPath, FILE_READ);
        if (f && !f.isDirectory()) {
            if (usedPathOut) *usedPathOut = primaryPath;
            return f;
        }
        if (f) f.close();
    }
    if (fallbackPath && SD.exists(fallbackPath)) {
        File f = SD.open(fallbackPath, FILE_READ);
        if (f && !f.isDirectory()) {
            if (usedPathOut) *usedPathOut = fallbackPath;
            return f;
        }
        if (f) f.close();
    }
    return File();
}

struct WavInfo {
    uint16_t channels;
    uint32_t sampleRate;
    uint16_t bitsPerSample;
    uint32_t dataOffset;
    uint32_t dataBytes;
};

bool parseWavHeader(File& f, WavInfo* out) {
    uint8_t riff[12];
    if (f.read(riff, 12) != 12) return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) return false;

    bool gotFmt = false;
    bool gotData = false;
    uint16_t audioFmt = 0;

    while (f.available() >= 8) {
        uint8_t chdr[8];
        if (f.read(chdr, 8) != 8) break;
        const uint32_t chunkSize = readLe32From(chdr + 4);
        const uint32_t chunkStart = f.position();

        if (memcmp(chdr, "fmt ", 4) == 0 && chunkSize >= 16) {
            uint8_t fmt[16];
            if (f.read(fmt, 16) != 16) return false;
            audioFmt = readLe16From(fmt + 0);
            out->channels = readLe16From(fmt + 2);
            out->sampleRate = readLe32From(fmt + 4);
            out->bitsPerSample = readLe16From(fmt + 14);
            gotFmt = true;
        } else if (memcmp(chdr, "data", 4) == 0) {
            out->dataOffset = chunkStart;
            out->dataBytes = chunkSize;
            gotData = true;
            break;
        }

        const uint32_t nextPos = chunkStart + chunkSize + (chunkSize & 1U);
        if (!f.seek(nextPos)) break;
    }

    return gotFmt && gotData && audioFmt == 1 && out->bitsPerSample == 16 &&
           (out->channels == 1 || out->channels == 2) && out->sampleRate > 0;
}

}  // namespace

bool sdReadBannerRgb565(const char* primaryPath, const char* fallbackPath, uint16_t* pixelBuf160x128) {
    if (pixelBuf160x128 == nullptr) {
        return false;
    }
    String usedPath;
    File f = openPrimaryOrFallback(primaryPath, fallbackPath, &usedPath);
    if (!f) {
        Serial.println("[SD] Banner RGB565 nicht gefunden (Fallback-Screen aktiv).");
        return false;
    }
    constexpr size_t expectedBytes = static_cast<size_t>(TFT_HEIGHT) * TFT_WIDTH * sizeof(uint16_t);
    const size_t got = f.read(reinterpret_cast<uint8_t*>(pixelBuf160x128), expectedBytes);
    f.close();
    const bool ok = (got == expectedBytes);
    Serial.printf("[SD] Banner %s: %s (%u/%u B)\n",
                  usedPath.c_str(),
                  ok ? "OK" : "FAIL",
                  static_cast<unsigned>(got),
                  static_cast<unsigned>(expectedBytes));
    return ok;
}

bool sdStreamWav16kMono(const char* primaryPath,
                        const char* fallbackPath,
                        const std::function<bool(const int16_t* samples, size_t count)>& onChunk) {
    if (!onChunk) {
        return false;
    }
    String usedPath;
    File f = openPrimaryOrFallback(primaryPath, fallbackPath, &usedPath);
    if (!f) {
        Serial.printf("[SD] WAV nicht gefunden (%s).\n", primaryPath ? primaryPath : "");
        return false;
    }

    WavInfo info = {0, 0, 0, 0, 0};
    if (!parseWavHeader(f, &info)) {
        Serial.printf("[SD] ERROR: Ungueltiger WAV-Header in %s.\n", usedPath.c_str());
        f.close();
        return false;
    }

    f.seek(info.dataOffset);
    const size_t frameBytes = info.channels * sizeof(int16_t);
    const size_t totalInFrames = info.dataBytes / frameBytes;

    // Fast path: already 16 kHz, 16-bit Mono
    if (info.sampleRate == AUDIO_SAMPLE_RATE && info.channels == 1) {
        int16_t buf[512];
        size_t remaining = totalInFrames;
        while (remaining > 0) {
            const size_t n = (remaining < 512) ? remaining : 512;
            const size_t br = f.read(reinterpret_cast<uint8_t*>(buf), n * sizeof(int16_t));
            if (br == 0) break;
            if (!onChunk(buf, br / sizeof(int16_t))) {
                f.close();
                return false;
            }
            remaining -= (br / sizeof(int16_t));
        }
        f.close();
        return true;
    }

    // Fallback: mix stereo -> mono and downsample/resample to 16 kHz on the fly
    constexpr size_t IN_CHUNK = 512;
    int16_t inBuf[IN_CHUNK * 2];
    int16_t outBuf[512];
    size_t outIdx = 0;
    double phase = 0.0;
    const double step = static_cast<double>(info.sampleRate) / static_cast<double>(AUDIO_SAMPLE_RATE);

    size_t framesLeft = totalInFrames;
    size_t baseFrame = 0;
    while (framesLeft > 0) {
        const size_t n = (framesLeft < IN_CHUNK) ? framesLeft : IN_CHUNK;
        const size_t br = f.read(reinterpret_cast<uint8_t*>(inBuf), n * frameBytes);
        const size_t gotFrames = br / frameBytes;
        if (gotFrames == 0) break;

        while (phase < static_cast<double>(baseFrame + gotFrames)) {
            const size_t localIdx = static_cast<size_t>(phase) - baseFrame;
            int32_t sample = 0;
            if (info.channels == 2) {
                sample = (static_cast<int32_t>(inBuf[2 * localIdx]) +
                          static_cast<int32_t>(inBuf[2 * localIdx + 1])) /
                         2;
            } else {
                sample = inBuf[localIdx];
            }
            outBuf[outIdx++] = static_cast<int16_t>(sample);
            if (outIdx == 512) {
                if (!onChunk(outBuf, outIdx)) {
                    f.close();
                    return false;
                }
                outIdx = 0;
            }
            phase += step;
        }
        baseFrame += gotFrames;
        framesLeft -= gotFrames;
    }
    if (outIdx > 0 && !onChunk(outBuf, outIdx)) {
        f.close();
        return false;
    }
    f.close();
    return true;
}

bool sdLoadWav16kMonoToPsram(const char* primaryPath,
                             const char* fallbackPath,
                             int16_t** pcmOut,
                             size_t* sampleCountOut) {
    if (pcmOut == nullptr || sampleCountOut == nullptr) {
        return false;
    }
    *pcmOut = nullptr;
    *sampleCountOut = 0;

    String usedPath;
    File f = openPrimaryOrFallback(primaryPath, fallbackPath, &usedPath);
    if (!f) {
        Serial.printf("[SD] WAV nicht gefunden (%s).\n", primaryPath ? primaryPath : "");
        return false;
    }

    WavInfo info = {0, 0, 0, 0, 0};
    if (!parseWavHeader(f, &info)) {
        Serial.printf("[SD] ERROR: Ungueltiger WAV-Header in %s.\n", usedPath.c_str());
        f.close();
        return false;
    }
    f.close();

    const size_t totalInFrames = info.dataBytes / (info.channels * sizeof(int16_t));
    const size_t estOutSamples = static_cast<size_t>(
        (static_cast<uint64_t>(totalInFrames) * AUDIO_SAMPLE_RATE) / info.sampleRate) + 16;

    int16_t* buf = static_cast<int16_t*>(ps_malloc(estOutSamples * sizeof(int16_t)));
    if (buf == nullptr) {
        Serial.println("[SD] ERROR: ps_malloc fuer WAV fehlgeschlagen.");
        return false;
    }

    size_t count = 0;
    const bool ok = sdStreamWav16kMono(primaryPath, fallbackPath, [&](const int16_t* chunk, size_t n) {
        const size_t copyN = (count + n <= estOutSamples) ? n : (estOutSamples - count);
        if (copyN > 0) {
            memcpy(buf + count, chunk, copyN * sizeof(int16_t));
            count += copyN;
        }
        return true;
    });

    if (!ok || count == 0) {
        free(buf);
        return false;
    }

    *pcmOut = buf;
    *sampleCountOut = count;
    Serial.printf("[SD] %s in PSRAM geladen (%u Samples, %.2f s).\n",
                  usedPath.c_str(),
                  static_cast<unsigned>(count),
                  static_cast<float>(count) / static_cast<float>(AUDIO_SAMPLE_RATE));
    return true;
}
