#include "audio_io.h"

#include <Arduino.h>
#include <SparkFun_WM8960_Arduino_Library.h>
#include <Wire.h>
#include <driver/i2s_pdm.h>
#include <driver/i2s_std.h>
#include <math.h>
#include "config.h"

namespace {

constexpr uint32_t I2C_CLOCK_HZ       = 100000;
constexpr float    SPK_MIN_DB         = -40.0f;
constexpr float    SPK_MAX_DB         = 0.0f;
constexpr float    MIC_MIN_DB         = -17.25f;
constexpr float    MIC_MAX_DB         = 30.0f;
constexpr float    T1_MIN_DB          = -18.0f;
constexpr float    T1_MAX_DB          = 24.0f;
constexpr size_t   TONE_CHUNK_FRAMES  = 256;  // 256 stereo frames = 1024 bytes in internal SRAM
constexpr size_t   RX_DMA_CHUNK       = 256;

WM8960 codec;
bool wireInitialized = false;
bool i2s1Initialized = false;
bool pdmT1Initialized = false;
bool wm8960Ready = false;

i2s_chan_handle_t i2s1TxHandle = nullptr;
i2s_chan_handle_t i2s1RxHandle = nullptr;
i2s_chan_handle_t i2s0PdmHandle = nullptr;

// Internal DMA-capable SRAM staging buffers (never PSRAM)
int16_t pdmDmaBuf[RX_DMA_CHUNK];
int16_t i2s1RxDmaBuf[RX_DMA_CHUNK * 2];

float t1PrevX = 0.0f;
float t1PrevY = 0.0f;
float t2PrevX = 0.0f;
float t2PrevY = 0.0f;
float t1GainLinear = 1.0f;

float clampSpeakerDb(float dB) {
    if (dB < SPK_MIN_DB) return SPK_MIN_DB;
    if (dB > SPK_MAX_DB) return SPK_MAX_DB;
    return dB;
}

float clampMicDb(float dB) {
    if (dB < MIC_MIN_DB) return MIC_MIN_DB;
    if (dB > MIC_MAX_DB) return MIC_MAX_DB;
    return dB;
}

int16_t applyDcBlocker(int32_t rawSample, float* prevX, float* prevY) {
    const float x = static_cast<float>(rawSample);
    const float y = x - *prevX + PDM_DC_ALPHA * (*prevY);
    *prevX = x;
    *prevY = y;
    if (y > 32767.0f) return 32767;
    if (y < -32768.0f) return -32768;
    return static_cast<int16_t>(y);
}

void ensureWire() {
    if (!wireInitialized) {
        Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
        Wire.setClock(I2C_CLOCK_HZ);
        wireInitialized = true;
    }
}

bool configureWM8960(float initialSpeakerDb) {
    ensureWire();

    if (!codec.begin(Wire)) {
        Serial.println("[Audio] ERROR: WM8960 begin() failed (no ACK at 0x1A).");
        return false;
    }

    bool ok = true;
    ok &= codec.enableVREF();
    ok &= codec.setVMID(WM8960_VMIDSEL_2X50KOHM);
    delay(100);

    // Fixed 24.0 MHz on-board oscillator -> PLL -> 12.288 MHz SYSCLK -> 16.000 kHz exact
    ok &= codec.setPLLPRESCALE(WM8960_PLLPRESCALE_DIV_2);  // 24 MHz / 2 = 12 MHz
    ok &= codec.setSMD(WM8960_PLL_MODE_FRACTIONAL);
    ok &= codec.setPLLN(8);
    ok &= codec.setPLLK(0x31, 0x26, 0xE9);                 // R = 8.192 -> f2 = 98.304 MHz
    ok &= codec.setSYSCLKDIV(WM8960_SYSCLK_DIV_BY_2);      // SYSCLK = 98.304 / (4 * 2) = 12.288 MHz
    ok &= codec.enablePLL();
    delay(10);

    ok &= codec.setCLKSEL(WM8960_CLKSEL_PLL);
    ok &= codec.setADCDIV(3);                              // 12.288 MHz / (3 * 256) = 16.0 kHz
    ok &= codec.setDACDIV(3);                              // 12.288 MHz / (3 * 256) = 16.0 kHz
    ok &= codec.setBCLKDIV(12);                            // 12.288 MHz / 24 = 512 kHz (32 * 16 kHz)
    ok &= codec.setDCLKDIV(WM8960_DCLKDIV_16);             // Class-D amp clock = 768 kHz

    // I2S Master mode: 16-bit Philips I2S; share DLRC internally and float ALRC pin
    ok &= codec.setWL(WM8960_WL_16BIT);
    ok &= codec.setALRCGPIO();
    ok &= codec.enableMasterMode();

    // Ext. Mic Input (LIN1 + RIN1 + MICBIAS 0.9*AVDD, 0 dB Boost + 0 dB PGA gegen Uebersteuerung)
    ok &= codec.enableMicBias();
    ok &= codec.setMicBiasVoltage(WM8960_MIC_BIAS_VOLTAGE_0_9_AVDD);
    ok &= codec.enableLMIC();
    ok &= codec.enableRMIC();
    ok &= codec.connectLMN1();
    ok &= codec.connectRMN1();
    ok &= codec.disableLINMUTE();
    ok &= codec.disableRINMUTE();
    ok &= codec.setLINVOLDB(-6.0f);
    ok &= codec.setRINVOLDB(-6.0f);
    ok &= codec.setLMICBOOST(WM8960_MIC_BOOST_GAIN_0DB);
    ok &= codec.setRMICBOOST(WM8960_MIC_BOOST_GAIN_0DB);
    ok &= codec.connectLMIC2B();
    ok &= codec.connectRMIC2B();
    ok &= codec.enableAINL();
    ok &= codec.enableAINR();
    ok &= codec.enableAdcLeft();
    ok &= codec.enableAdcRight();
    ok &= codec.setAdcLeftDigitalVolumeDB(0.0f);
    ok &= codec.setAdcRightDigitalVolumeDB(0.0f);

    // DAC & Output Mixer -> Speakers (SL+/SL- & SR+/SR-)
    ok &= codec.enableDacLeft();
    ok &= codec.enableDacRight();
    // Use raw 255 (0 dB) directly to avoid SparkFun setDac*DigitalVolumeDB() offset bug
    ok &= codec.setDacLeftDigitalVolume(255);
    ok &= codec.setDacRightDigitalVolume(255);
    ok &= codec.disableDacMute();

    ok &= codec.enableLOMIX();
    ok &= codec.enableROMIX();
    ok &= codec.enableLD2LO();
    ok &= codec.enableRD2RO();

    ok &= codec.setSpeakerDcGain(WM8960_SPEAKER_BOOST_GAIN_0DB);
    ok &= codec.setSpeakerAcGain(WM8960_SPEAKER_BOOST_GAIN_0DB);
    ok &= codec.setSpeakerVolumeDB(clampSpeakerDb(initialSpeakerDb));
    ok &= codec.enableSpeakers();

    if (!ok) {
        Serial.println("[Audio] ERROR: One or more WM8960 I2C register writes failed.");
        return false;
    }

    wm8960Ready = true;
    Serial.printf("[Audio] WM8960 initialized (24 MHz PLL -> 16 kHz I2S Master, SPK=%.1f dB).\n",
                  clampSpeakerDb(initialSpeakerDb));
    return true;
}

bool configureI2S1Slave() {
    if (i2s1Initialized) {
        return true;
    }

    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_SLAVE);
    chanCfg.auto_clear = true;

    esp_err_t err = i2s_new_channel(&chanCfg, &i2s1TxHandle, &i2s1RxHandle);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_new_channel(I2S_NUM_1) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    i2s_std_config_t stdCfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = static_cast<gpio_num_t>(PIN_I2S_BCLK),
            .ws = static_cast<gpio_num_t>(PIN_I2S_LRCLK),
            .dout = static_cast<gpio_num_t>(PIN_I2S_DACDAT),
            .din = static_cast<gpio_num_t>(PIN_I2S_ADCDAT),
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };

    err = i2s_channel_init_std_mode(i2s1TxHandle, &stdCfg);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_init_std_mode(TX) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    err = i2s_channel_init_std_mode(i2s1RxHandle, &stdCfg);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_init_std_mode(RX) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    err = i2s_channel_enable(i2s1TxHandle);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_enable(TX) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    err = i2s_channel_enable(i2s1RxHandle);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_enable(RX) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    i2s1Initialized = true;
    Serial.println("[Audio] I2S_NUM_1 Full-Duplex Slave enabled (16 kHz, 16-bit Stereo).");
    return true;
}

}  // namespace

bool audioScanI2C(bool* wm8960FoundOut) {
    ensureWire();

    bool anyFound = false;
    bool wmFound = false;

    Serial.printf("[I2C] Scanning SDA=GPIO%d, SCL=GPIO%d...\n", PIN_I2C_SDA, PIN_I2C_SCL);
    for (uint8_t addr = 0x03; addr <= 0x77; ++addr) {
        Wire.beginTransmission(addr);
        const uint8_t err = Wire.endTransmission();
        if (err == 0) {
            anyFound = true;
            if (addr == WM8960_I2C_ADDR) {
                wmFound = true;
                Serial.printf("[I2C] Found device at 0x%02X (WM8960)\n", addr);
            } else {
                Serial.printf("[I2C] Found device at 0x%02X\n", addr);
            }
        }
    }

    if (!anyFound) {
        Serial.println("[I2C] No I2C devices found.");
    }
    if (wm8960FoundOut != nullptr) {
        *wm8960FoundOut = wmFound;
    }
    return anyFound;
}

bool audioInitWM8960AndI2S1(float initialSpeakerDb) {
    if (!configureWM8960(initialSpeakerDb)) {
        return false;
    }
    return configureI2S1Slave();
}

bool audioPlayTestTone(float freqHz, uint32_t durationMs, float amplitude) {
    if (!i2s1Initialized || i2s1TxHandle == nullptr) {
        Serial.println("[Audio] ERROR: I2S_NUM_1 not initialized.");
        return false;
    }

    if (amplitude < 0.0f) amplitude = 0.0f;
    if (amplitude > 0.9f) amplitude = 0.9f;

    const uint32_t totalFrames = (AUDIO_SAMPLE_RATE * durationMs) / 1000;
    const uint32_t fadeFrames = (AUDIO_SAMPLE_RATE * 10) / 1000;  // 10 ms fade-in/out
    const float phaseInc = (2.0f * static_cast<float>(M_PI) * freqHz) / static_cast<float>(AUDIO_SAMPLE_RATE);

    int16_t stereoChunk[TONE_CHUNK_FRAMES * 2];
    float phase = 0.0f;
    uint32_t framesSent = 0;
    size_t totalBytesWritten = 0;

    while (framesSent < totalFrames) {
        const uint32_t remaining = totalFrames - framesSent;
        const size_t chunkFrames = (remaining < TONE_CHUNK_FRAMES) ? remaining : TONE_CHUNK_FRAMES;

        for (size_t i = 0; i < chunkFrames; ++i) {
            const uint32_t idx = framesSent + i;
            float env = 1.0f;
            if (idx < fadeFrames) {
                env = static_cast<float>(idx) / static_cast<float>(fadeFrames);
            } else if (idx > totalFrames - fadeFrames) {
                env = static_cast<float>(totalFrames - idx) / static_cast<float>(fadeFrames);
            }

            const int16_t sample = static_cast<int16_t>(sinf(phase) * amplitude * env * 32767.0f);
            stereoChunk[2 * i] = sample;
            stereoChunk[2 * i + 1] = sample;

            phase += phaseInc;
            if (phase >= 2.0f * static_cast<float>(M_PI)) {
                phase -= 2.0f * static_cast<float>(M_PI);
            }
        }

        size_t bytesWritten = 0;
        const esp_err_t err = i2s_channel_write(
            i2s1TxHandle,
            stereoChunk,
            chunkFrames * 2 * sizeof(int16_t),
            &bytesWritten,
            pdMS_TO_TICKS(500));

        if (err != ESP_OK) {
            Serial.printf("[Audio] ERROR: i2s_channel_write failed: %s\n", esp_err_to_name(err));
            return false;
        }
        totalBytesWritten += bytesWritten;
        framesSent += chunkFrames;
    }

    // Flush with 32 ms of silence so no stale sample lingers in DMA
    memset(stereoChunk, 0, sizeof(stereoChunk));
    for (int k = 0; k < 2; ++k) {
        size_t bytesWritten = 0;
        i2s_channel_write(i2s1TxHandle, stereoChunk, sizeof(stereoChunk), &bytesWritten, pdMS_TO_TICKS(200));
    }

    Serial.printf("[Audio] Played %.0f Hz test tone (%lu ms, %u bytes written).\n",
                  freqHz,
                  static_cast<unsigned long>(durationMs),
                  static_cast<unsigned>(totalBytesWritten));
    return true;
}

bool audioPlayPcmMono(const int16_t* samples, size_t count) {
    if (!i2s1Initialized || i2s1TxHandle == nullptr || samples == nullptr || count == 0) {
        return false;
    }

    int16_t stereoChunk[TONE_CHUNK_FRAMES * 2];
    size_t sent = 0;

    while (sent < count) {
        const size_t chunk = (count - sent < TONE_CHUNK_FRAMES) ? (count - sent) : TONE_CHUNK_FRAMES;
        for (size_t i = 0; i < chunk; ++i) {
            const int16_t s = samples[sent + i];
            stereoChunk[2 * i] = s;
            stereoChunk[2 * i + 1] = s;
        }
        size_t bytesWritten = 0;
        const esp_err_t err = i2s_channel_write(
            i2s1TxHandle, stereoChunk, chunk * 2 * sizeof(int16_t), &bytesWritten, pdMS_TO_TICKS(500));
        if (err != ESP_OK) {
            Serial.printf("[Audio] ERROR: audioPlayPcmMono write failed: %s\n", esp_err_to_name(err));
            return false;
        }
        sent += chunk;
    }

    memset(stereoChunk, 0, sizeof(stereoChunk));
    size_t bw = 0;
    i2s_channel_write(i2s1TxHandle, stereoChunk, sizeof(stereoChunk), &bw, pdMS_TO_TICKS(200));
    return true;
}

bool audioSetSpeakerVolumeDB(float dB) {
    if (!wm8960Ready) {
        return false;
    }
    const float clamped = clampSpeakerDb(dB);
    return codec.setSpeakerVolumeDB(clamped);
}

bool audioSetMicGainDB(float dB) {
    if (!wm8960Ready) {
        return false;
    }
    const float clamped = clampMicDb(dB);
    return codec.setLINVOLDB(clamped) && codec.setRINVOLDB(clamped);
}

void audioSetT1GainDB(float dB) {
    float clamped = dB;
    if (clamped < T1_MIN_DB) clamped = T1_MIN_DB;
    if (clamped > T1_MAX_DB) clamped = T1_MAX_DB;
    t1GainLinear = powf(10.0f, clamped / 20.0f);
}

bool audioInitPdmT1() {
    if (pdmT1Initialized) {
        return true;
    }

    i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    esp_err_t err = i2s_new_channel(&chanCfg, nullptr, &i2s0PdmHandle);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_new_channel(I2S_NUM_0 PDM) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    i2s_pdm_rx_config_t pdmCfg = {
        .clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE),
        .slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {
            .clk = static_cast<gpio_num_t>(PIN_PDM_CLK),
            .din = static_cast<gpio_num_t>(PIN_PDM_DATA),
            .invert_flags = {
                .clk_inv = false,
            },
        },
    };

    err = i2s_channel_init_pdm_rx_mode(i2s0PdmHandle, &pdmCfg);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_init_pdm_rx_mode failed: %s\n", esp_err_to_name(err));
        return false;
    }

    err = i2s_channel_enable(i2s0PdmHandle);
    if (err != ESP_OK) {
        Serial.printf("[Audio] ERROR: i2s_channel_enable(PDM) failed: %s\n", esp_err_to_name(err));
        return false;
    }

    pdmT1Initialized = true;
    Serial.println("[Audio] I2S_NUM_0 PDM RX (T1) enabled (16 kHz, 16-bit Mono).");
    return true;
}

size_t audioReadT1(int16_t* dst, size_t maxSamples, uint32_t timeoutMs) {
    if (!pdmT1Initialized || i2s0PdmHandle == nullptr || dst == nullptr || maxSamples == 0) {
        return 0;
    }

    size_t totalRead = 0;
    while (totalRead < maxSamples) {
        const size_t chunk = (maxSamples - totalRead < RX_DMA_CHUNK) ? (maxSamples - totalRead) : RX_DMA_CHUNK;
        size_t bytesRead = 0;
        const esp_err_t err = i2s_channel_read(
            i2s0PdmHandle, pdmDmaBuf, chunk * sizeof(int16_t), &bytesRead, pdMS_TO_TICKS(timeoutMs));
        if (err != ESP_OK || bytesRead == 0) {
            break;
        }
        const size_t samplesRead = bytesRead / sizeof(int16_t);
        for (size_t i = 0; i < samplesRead; ++i) {
            const int16_t dcFree = applyDcBlocker(pdmDmaBuf[i], &t1PrevX, &t1PrevY);
            float scaled = static_cast<float>(dcFree) * t1GainLinear;
            if (scaled > 32767.0f) scaled = 32767.0f;
            if (scaled < -32768.0f) scaled = -32768.0f;
            dst[totalRead + i] = static_cast<int16_t>(scaled);
        }
        totalRead += samplesRead;
        if (samplesRead < chunk) {
            break;
        }
    }
    return totalRead;
}

size_t audioReadT2(int16_t* dstMono, size_t maxSamples, uint32_t timeoutMs) {
    if (!i2s1Initialized || i2s1RxHandle == nullptr || dstMono == nullptr || maxSamples == 0) {
        return 0;
    }

    size_t totalRead = 0;
    while (totalRead < maxSamples) {
        const size_t chunk = (maxSamples - totalRead < RX_DMA_CHUNK) ? (maxSamples - totalRead) : RX_DMA_CHUNK;
        size_t bytesRead = 0;
        const esp_err_t err = i2s_channel_read(
            i2s1RxHandle, i2s1RxDmaBuf, chunk * 2 * sizeof(int16_t), &bytesRead, pdMS_TO_TICKS(timeoutMs));
        if (err != ESP_OK || bytesRead == 0) {
            break;
        }
        const size_t framesRead = bytesRead / (2 * sizeof(int16_t));
        for (size_t i = 0; i < framesRead; ++i) {
            int32_t mix = static_cast<int32_t>(i2s1RxDmaBuf[2 * i]) + static_cast<int32_t>(i2s1RxDmaBuf[2 * i + 1]);
            if (mix > 32767) mix = 32767;
            if (mix < -32768) mix = -32768;
            dstMono[totalRead + i] = applyDcBlocker(mix, &t2PrevX, &t2PrevY);
        }
        totalRead += framesRead;
        if (framesRead < chunk) {
            break;
        }
    }
    return totalRead;
}

float audioComputeRms(const int16_t* samples, size_t count) {
    if (samples == nullptr || count == 0) {
        return 0.0f;
    }
    double sumSq = 0.0;
    for (size_t i = 0; i < count; ++i) {
        const double norm = static_cast<double>(samples[i]) / 32768.0;
        sumSq += norm * norm;
    }
    return static_cast<float>(sqrt(sumSq / static_cast<double>(count)));
}
