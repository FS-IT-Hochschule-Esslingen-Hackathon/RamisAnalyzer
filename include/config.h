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
constexpr int PIN_I2S_BCLK     = 1;   // D0
constexpr int PIN_I2S_LRCLK    = 2;   // D1 (DLRC + ALRC gebrückt)
constexpr int PIN_I2S_ADCDAT   = 3;   // D2 (Strapping-Pin; Ext. Mic T2 -> ESP32)
constexpr int PIN_I2S_DACDAT   = 4;   // D3 (ESP32 -> Speaker)

// --- I2C (WM8960 Control) ---
constexpr int     PIN_I2C_SDA      = 5;     // D4
constexpr int     PIN_I2C_SCL      = 6;     // D5
constexpr uint8_t WM8960_I2C_ADDR  = 0x1A;

// --- SPI Display: Joy-IT RB-TFT1.8 (ST7735R, 128x160, 4-Draht-SPI, 3.3 V) ---
constexpr int PIN_TFT_SCK      = 7;   // D8  (Display-Beschriftung: SCL)
constexpr int PIN_TFT_MOSI     = 9;   // D10 (Display-Beschriftung: SDA)
constexpr int PIN_TFT_DC       = 8;   // D9  (Display-Beschriftung: RS/DC)
constexpr int PIN_TFT_CS       = 44;  // D7  (Display-Beschriftung: CS)
constexpr int PIN_TFT_RST      = 43;  // D6  (Display-Beschriftung: RES; frei da kein MCLK)
constexpr int TFT_WIDTH        = 128;
constexpr int TFT_HEIGHT       = 160;

// --- Status & Steuerung ---
constexpr int PIN_STATUS_LED   = 21;  // LED_BUILTIN (active-LOW auf XIAO ESP32-S3)
constexpr int PIN_BTN_BOOT     = 0;   // BOOT-Taster (nur nach Booten für UNDO/RESET)

// --- Serial, Audio & TinyML Parameter ---
constexpr uint32_t SERIAL_BAUD_RATE       = 115200;
constexpr uint32_t AUDIO_SAMPLE_RATE      = 16000;
constexpr uint8_t  AUDIO_BITS_PER_SAMPLE  = 16;
constexpr uint32_t AUDIO_WINDOW_MS        = 1000;
constexpr uint32_t AUDIO_WINDOW_SAMPLES   = (AUDIO_SAMPLE_RATE * AUDIO_WINDOW_MS) / 1000;
constexpr uint32_t AUDIO_STRIDE_MS        = 250;
constexpr float    PDM_DC_ALPHA           = 0.995f;  // DC-Blocker (~80-100 Hz)
constexpr float    RMS_ENERGY_GATE        = 0.015f;  // Am Kicker kalibrieren
constexpr float    GOAL_CONFIDENCE_MIN    = 0.80f;
constexpr uint32_t GOAL_ARB_WINDOW_MS     = 500;
constexpr uint32_t GOAL_COOLDOWN_MS       = 2500;
constexpr uint32_t SPK_MUTE_TAIL_MS       = 500;
