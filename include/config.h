#pragma once

#include <stdint.h>

// ============================================================================
// Tischkicker Tor-Analysator — Single Source of Truth (GPIO & Konstanten)
// Target: Seeed XIAO ESP32-S3 Sense (Arduino Core 3.x / pioarduino 55.03.30-2)
// ============================================================================

// --- Audio: Tor T1 (Onboard PDM-Mikrofon, I2S_NUM_0) ---
constexpr int PIN_PDM_CLK      = 42;  // Sense-Board intern
constexpr int PIN_PDM_DATA     = 41;  // Sense-Board intern

// --- Audio: Tor T2 + Speaker (WM8960 Audio Codec Board, I2S_NUM_1 Full-Duplex Slave) ---
// WM8960 läuft mit festem 24.0-MHz-Oszillator als I2S-Master (kein MCLK-Pin nötig).
constexpr int PIN_I2S_DACDAT   = 1;   // D0 (ESP32 -> WM8960 DDAT / Speaker)
constexpr int PIN_I2S_BCLK     = 2;   // D1 (WM8960 BCLK)
constexpr int PIN_I2S_LRCLK    = 3;   // D2 (Strapping-Pin; WM8960 DLRC + ALRC gebrückt)
constexpr int PIN_I2S_ADCDAT   = 4;   // D3 (WM8960 ADAT / Ext. Mic T2 -> ESP32)

// --- I2C (WM8960 Control) ---
constexpr int     PIN_I2C_SDA      = 5;     // D4
constexpr int     PIN_I2C_SCL      = 6;     // D5
constexpr uint8_t WM8960_I2C_ADDR  = 0x1A;

// --- Gemeinsamer SPI-Bus (Onboard microSD + RB-TFT1.8) ---
constexpr int PIN_SPI_SCK      = 7;   // D8  (SD SCK + Display SCL)
constexpr int PIN_SPI_MISO     = 8;   // D9  (SD MISO — fest auf Sense-Board verdrahtet)
constexpr int PIN_SPI_MOSI     = 9;   // D10 (SD MOSI + Display SDA)

// --- Onboard microSD-Slot (XIAO Sense, für Trainings-/Testdaten) ---
// Hinweis: GPIO21 ist auf dem Sense-Board fest mit SD_CS verbunden (shared mit LED_BUILTIN).
// GPIO21 darf daher NICHT als Blink-LED angesteuert werden!
constexpr int         PIN_SD_CS       = 21;
constexpr uint32_t    SD_SPI_FREQ_HZ  = 4000000;
constexpr const char* SD_DATASET_ROOT       = "/dataset";
constexpr const char* SD_ROM_BANNER_PATH    = "/rom/banner.rgb";
constexpr const char* SD_ROM_BOOT_WAV_PATH  = "/rom/boot.wav";
constexpr const char* SD_ROM_JUBEL_WAV_PATH = "/rom/jubel.wav";

// --- SPI Display: Joy-IT RB-TFT1.8 (ST7735R, 128x160, 4-Draht-SPI, 3.3 V) ---
constexpr int PIN_TFT_SCK      = PIN_SPI_SCK;   // D8  (Display-Beschriftung: SCL)
constexpr int PIN_TFT_MOSI     = PIN_SPI_MOSI;  // D10 (Display-Beschriftung: SDA)
constexpr int PIN_TFT_DC       = 43;            // D6  (Display RS/DC; frei da WM8960 ohne MCLK)
constexpr int PIN_TFT_CS       = 44;            // D7  (Display CS)
constexpr int PIN_TFT_RST      = -1;            // Display RES fest an 3V3 (Software-Reset)
constexpr int TFT_WIDTH        = 128;
constexpr int TFT_HEIGHT       = 160;

// --- Steuerung (Handy-Webinterface + Serial; BOOT-Taste unter Sense-Board verdeckt) ---
constexpr int         PIN_BTN_BOOT     = 0;
constexpr const char* WIFI_AP_SSID     = "Tischkicker-AI";
constexpr const char* WIFI_AP_PASSWORD = "kicker123";
constexpr uint16_t    WEB_SERVER_PORT  = 80;
constexpr uint16_t    DNS_SERVER_PORT  = 53;

// --- Serial, Audio & TinyML Parameter ---
constexpr uint32_t SERIAL_BAUD_RATE       = 115200;
constexpr uint32_t AUDIO_SAMPLE_RATE      = 16000;
constexpr uint8_t  AUDIO_BITS_PER_SAMPLE  = 16;
constexpr uint32_t AUDIO_WINDOW_MS        = 1000;
constexpr uint32_t AUDIO_WINDOW_SAMPLES   = (AUDIO_SAMPLE_RATE * AUDIO_WINDOW_MS) / 1000;
constexpr uint32_t AUDIO_STRIDE_MS        = 250;
constexpr uint32_t RECORD_CLIP_MS         = 1500;
constexpr uint32_t RECORD_CLIP_SAMPLES    = (AUDIO_SAMPLE_RATE * RECORD_CLIP_MS) / 1000;
constexpr uint32_t PRE_TRIGGER_MS         = 300;
constexpr uint32_t PRE_TRIGGER_SAMPLES    = (AUDIO_SAMPLE_RATE * PRE_TRIGGER_MS) / 1000;
constexpr float    AUTO_TRIGGER_RMS       = 0.045f;
constexpr uint32_t AUTO_TRIGGER_HOLD_MS   = 1200;
constexpr float    PDM_DC_ALPHA           = 0.995f;  // DC-Blocker (~80-100 Hz)
constexpr float    RMS_ENERGY_GATE        = 0.008f;  // Kalibriert: silence ~0.0013, goal ~0.0183
constexpr float    GOAL_CONFIDENCE_MIN    = 0.80f;
constexpr uint32_t GOAL_ARB_WINDOW_MS     = 500;
constexpr uint32_t GOAL_COOLDOWN_MS       = 2500;
constexpr uint32_t SPK_MUTE_TAIL_MS       = 500;
