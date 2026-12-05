#pragma once

#include <stdint.h>

/**
 * @brief Scans the I2C bus (PIN_I2C_SDA / PIN_I2C_SCL) for connected devices.
 * @param wm8960FoundOut Optional output set to true if WM8960_I2C_ADDR (0x1A) ACKs.
 * @return True if at least one I2C device responded.
 */
bool audioScanI2C(bool* wm8960FoundOut = nullptr);

/**
 * @brief Configures WM8960 (24 MHz PLL -> 16 kHz I2S Master, DAC -> Left Speaker SL+/SL-)
 *        and initializes ESP32-S3 I2S_NUM_1 as Full-Duplex Slave.
 * @param initialSpeakerDb Initial speaker output volume in dB (clamped to [-40, 0]).
 * @return True if WM8960 and I2S1 initialized without errors.
 */
bool audioInitWM8960AndI2S1(float initialSpeakerDb = -12.0f);

/**
 * @brief Plays a mono sine wave (duplicated to L/R stereo frames) over I2S_NUM_1 TX.
 * @param freqHz     Tone frequency in Hz (default 440 Hz).
 * @param durationMs Duration in milliseconds (default 500 ms).
 * @param amplitude  Normalized amplitude [0.0, 1.0] (default 0.25f).
 * @return True if all PCM frames were written cleanly.
 */
bool audioPlayTestTone(float freqHz = 440.0f, uint32_t durationMs = 500, float amplitude = 0.25f);

/**
 * @brief Sets WM8960 speaker output volume in dB (clamped to [-40.0, 0.0] for M1 safety).
 */
bool audioSetSpeakerVolumeDB(float dB);
