#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

struct SdStatus {
    bool mounted;
    uint8_t cardType;
    uint64_t cardSizeMb;
    uint64_t totalMb;
    uint64_t usedMb;
    bool rwOk;
};

/**
 * @brief Initializes the shared SPI bus once with both SD_CS and TFT_CS deselected (HIGH).
 */
void spiBusInitShared();

/**
 * @brief Mounts the onboard microSD card on the shared SPI bus.
 */
bool sdInit(SdStatus* statusOut = nullptr);

/**
 * @brief Creates /dataset/{goal,post_hit,play_noise,silence} directories if missing.
 */
bool sdEnsureDatasetDirs();

/**
 * @brief Runs a non-destructive write/read-back/delete test on the microSD card.
 */
bool sdRunSelfTest(SdStatus* statusOut = nullptr);

/**
 * @brief Builds the next unused sequential WAV path under /dataset/<label>/<label>_<channel>_XXXX.wav.
 */
String sdBuildNextClipPath(const char* label, const char* channelTag);

/**
 * @brief Writes a 16-kHz, 16-bit mono PCM buffer as a standard RIFF/WAVE file to the microSD card.
 */
bool sdWriteWav16kMono(const char* path, const int16_t* samples, size_t sampleCount);

/**
 * @brief Counts existing .wav clips in /dataset/<label>.
 */
uint32_t sdCountClipsInClass(const char* label);

/**
 * @brief Returns a human-readable card type string (NONE, MMC, SDSC, SDHC, UNKNOWN).
 */
const char* sdCardTypeName(uint8_t cardType);
