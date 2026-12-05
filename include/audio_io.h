#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Scans the I2C bus (PIN_I2C_SDA / PIN_I2C_SCL) for connected devices.
 * @param wm8960FoundOut Optional output set to true if WM8960_I2C_ADDR (0x1A) ACKs.
 * @return True if at least one I2C device responded.
 */
bool audioScanI2C(bool* wm8960FoundOut = nullptr);

/**
 * @brief Configures WM8960 (24 MHz PLL -> 16 kHz I2S Master, Ext. Mic + Speaker)
 *        and initializes ESP32-S3 I2S_NUM_1 as Full-Duplex Slave.
 * @param initialSpeakerDb Initial speaker output volume in dB (clamped to [-40, 0]).
 * @return True if WM8960 and I2S1 initialized without errors.
 */
bool audioInitWM8960AndI2S1(float initialSpeakerDb = -3.0f);

/**
 * @brief Initializes the onboard PDM microphone (T1) on I2S_NUM_0 (16 kHz, 16-bit Mono).
 */
bool audioInitPdmT1();

/**
 * @brief Plays a mono sine wave (duplicated to L/R stereo frames) over I2S_NUM_1 TX.
 * @param freqHz     Tone frequency in Hz (default 440 Hz).
 * @param durationMs Duration in milliseconds (default 500 ms).
 * @param amplitude  Normalized amplitude [0.0, 1.0] (default 0.55f).
 * @return True if all PCM frames were written cleanly.
 */
bool audioPlayTestTone(float freqHz = 440.0f, uint32_t durationMs = 500, float amplitude = 0.55f);

/**
 * @brief Plays a 16-kHz 16-bit mono PCM buffer over I2S_NUM_1 TX (duplicated to L/R).
 */
bool audioPlayPcmMono(const int16_t* samples, size_t count);

/**
 * @brief Sets WM8960 speaker output volume in dB (clamped to [-40.0, 0.0]).
 */
bool audioSetSpeakerVolumeDB(float dB);

/**
 * @brief Sets WM8960 analog PGA mic gain in dB (clamped to [-17.25, 30.0]).
 */
bool audioSetMicGainDB(float dB);

/**
 * @brief Sets software gain for T1 (PDM mic) in dB (clamped to [-18.0, 24.0]).
 */
void audioSetT1GainDB(float dB);

/**
 * @brief Reads up to maxSamples from T1 (PDM) into dst (safe for PSRAM dst) with DC-blocker applied.
 * @return Number of samples read.
 */
size_t audioReadT1(int16_t* dst, size_t maxSamples, uint32_t timeoutMs = 100);

/**
 * @brief Reads up to maxSamples mono samples from T2 (WM8960 I2S1 RX) into dstMono with DC-blocker applied.
 * @return Number of samples read.
 */
size_t audioReadT2(int16_t* dstMono, size_t maxSamples, uint32_t timeoutMs = 100);

/**
 * @brief Computes normalized RMS [0.0, 1.0] of an int16 PCM buffer.
 */
float audioComputeRms(const int16_t* samples, size_t count);
