# Agent Handoff — Direkt-Briefing für den Bau-Agenten

Dieses Dokument enthält alle technischen Vorgaben, damit du als umsetzender Coding-Agent sofort mit dem Bau des **Tischkicker Tor-Analysators** (**ohne SD-Karte**; Tore **T1** & **T2**, **WM8960 Audio Codec Board** + **Speaker**, **Joy-IT RB-TFT1.8** via 4-Draht-SPI) starten kannst.

---

## 1. Arbeitsregeln & Kontext

1. **Lies zuerst:** [README.md](README.md), [ARCHITECTURE_HARDWARE.md](ARCHITECTURE_HARDWARE.md), [TINYML_PIPELINE.md](TINYML_PIPELINE.md) und [BUILD_PLAN.md](BUILD_PLAN.md).
2. **Eigenes Projektverzeichnis:** Lege das PlatformIO-Bauprojekt als eigenen Ordner an (z. B. `Tischkicker-Firmware/`), kopiere nicht blind andere Board-Ordner zusammen.
3. **Verifikationspflicht:** Führe jeden Meilenstein (`M0`–`M5`) aus `BUILD_PLAN.md` der Reihe nach aus. Behaupte niemals, etwas funktioniere, ohne Build-Output (`pio run`) oder Hardware-Test gesehen zu haben.
4. **Sicherheit:** Alle Logiksignale sind **3,3 V**. Sobald der **Speaker** angeschlossen ist, im Spielbetrieb zwingend ein **externes 5-V-USB-Netzteil / eine Powerbank** nutzen (Laptop-USB nur zum Flashen/Aufnehmen).

---

## 2. Fertige `platformio.ini` (Startkonfiguration)

Diese Konfiguration nutzt exakt die im Hackathon-Repo vorgegebene `pioarduino`-Plattform (`55.03.30-2`, Arduino-Kern 3.x); die Board-Definition `seeed_xiao_esp32s3` aktiviert den 8-MB-PSRAM und USB-CDC automatisch:

```ini
; PlatformIO-Konfiguration: Tischkicker Tor-Analysator (Seeed XIAO ESP32-S3 Sense)
[env:xiao_esp32s3_sense]
platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.30-2/platform-espressif32.zip
board = seeed_xiao_esp32s3
framework = arduino

monitor_speed = 115200
monitor_filters = esp32_exception_decoder

lib_deps =
    ; WM8960 Audio Codec Board (Mic In T2 + Speaker Out):
    sparkfun/SparkFun WM8960 Arduino Library
    ; Alternative für komplexe Full-Duplex I2S-Pipelines: pschatzmann/arduino-audio-driver

    ; Joy-IT RB-TFT1.8 (ST7735R, 4-Draht-SPI, 128x160):
    adafruit/Adafruit GFX Library
    adafruit/Adafruit ST7735 and ST7789 Library
```

> [!NOTE]
> `ESP_I2S.h`, `SPI.h`, `Wire.h` und `LittleFS.h` sind bereits im ESP32-Arduino-Kern 3.x enthalten. Das exportierte Edge-Impulse-`.zip` wird ab M3 als entpackter Ordner nach `lib/` gelegt.

---

## 3. Empfohlene Modul-Struktur (`src/` & `include/`)

```text
Tischkicker-Firmware/
├── platformio.ini
├── tools/
│   └── record_wav.py      # Kleines Python-Skript: empfängt USB-Audio vom ESP32 und speichert .wav (M2/M3)
├── include/
│   ├── config.h           # Alle Pin-Definitionen (GPIO) & Konstanten (Single Source of Truth)
│   ├── goal_sound.h       # Torjubel als 16-kHz/16-bit PCM-Array im internen Flash (M3–M5)
│   ├── audio_io.h         # I2S0 (PDM T1 + DC-Blocker) + I2S1 Full-Duplex (WM8960 RX T2 & TX Speaker)
│   ├── ml_inference.h     # Edge-Impulse-Wrapper (run_classifier), RMS-Gate & Speaker-Mute-Flag
│   └── display_ui.h       # RB-TFT1.8 (ST7735R) Scoreboard (T1 : T2) & Status-UI
├── lib/
│   └── <ei-tischkicker-inferencing>/   # Exportierte Edge-Impulse-Library (ab M3)
└── src/
    ├── main.cpp           # Setup, FreeRTOS Tasks, Mode-Switch (Record vs. Live), State Machine
    ├── audio_io.cpp
    ├── ml_inference.cpp
    └── display_ui.cpp
```

### `include/config.h` — Pin-Vorlage (Single Source of Truth)

Immer GPIO-Nummern zentral hier definieren (keine verstreuten `D`-Pin-Nummern im Code):

```cpp
#pragma once
#include <stdint.h>

// --- Audio: Tor T1 (Onboard PDM Mic, I2S0) ---
constexpr int PIN_PDM_CLK      = 42;
constexpr int PIN_PDM_DATA     = 41;

// --- Audio: Tor T2 + Speaker (WM8960 Audio Codec Board, I2S1 Full-Duplex) ---
constexpr int PIN_I2S_BCLK     = 1;   // D0
constexpr int PIN_I2S_LRCLK    = 2;   // D1
constexpr int PIN_I2S_ADCDAT   = 3;   // D2 (Strapping-Pin; Ext. Mic T2 -> ESP32)
constexpr int PIN_I2S_DACDAT   = 4;   // D3 (ESP32 -> Speaker)
constexpr int PIN_I2S_MCLK     = 43;  // D6 (U0TXD Boot-Logs beim Reset; falls WM8960 ohne Quarz)

// --- I2C (WM8960 0x1A) ---
constexpr int PIN_I2C_SDA      = 5;   // D4
constexpr int PIN_I2C_SCL      = 6;   // D5

// --- SPI Display: Joy-IT RB-TFT1.8 (ST7735R, 4-Draht-SPI, ohne SD-Karte!) ---
constexpr int PIN_TFT_SCK      = 7;   // D8  (Display-Beschriftung: SCL)
constexpr int PIN_TFT_MOSI     = 9;   // D10 (Display-Beschriftung: SDA)
constexpr int PIN_TFT_DC       = 8;   // D9  (Display-Beschriftung: RS / DC)
constexpr int PIN_TFT_CS       = 44;  // D7  (Display-Beschriftung: CS)
constexpr int PIN_TFT_RST      = -1;  // RES an 3V3/XIAO-RST (oder 43 falls WM8960 eigenen Quarz hat)

// --- Status & Steuerung ---
constexpr int PIN_STATUS_LED   = 21;  // LED_BUILTIN (frei, da keine SD-Karte genutzt wird)
constexpr int PIN_BTN_BOOT     = 0;   // BOOT-Taster (nur nach dem Booten für UNDO/RESET nutzen)

// --- Audio- & TinyML-Parameter ---
constexpr uint32_t AUDIO_SAMPLE_RATE = 16000;
constexpr float    PDM_DC_ALPHA      = 0.995f; // DC-Blocker (~80-100 Hz)
constexpr float    RMS_ENERGY_GATE   = 0.015f; // Am Kicker kalibrieren
constexpr uint32_t GOAL_COOLDOWN_MS  = 2500;
constexpr uint32_t SPK_MUTE_TAIL_MS  = 500;
```

---

## 4. Fallstricke (Checkliste vor dem Debuggen)

1. **RB-TFT1.8 nicht als I2C anschließen:** Die Pins heißen zwar `SCL`/`SDA`, sind aber **4-Draht-SPI** (`SCK`=`D8`, `MOSI`=`D10`, `RS/DC`=`D9`, `CS`=`D7`, 3,3 V). Der rückseitige SD-Slot bleibt unbenutzt.
2. **Speaker triggert Tor T1 selbst:** Der Speaker sitzt direkt neben dem Builtin Mic (`T1`). Während der Sound-Wiedergabe + 500 ms danach muss die Inferenz zwingend pausiert (`isPlayingAudio`) sein!
3. **DMA-RAM vs. PSRAM:** I2S-DMA-Buffer müssen im internen DMA-fähigen SRAM liegen (niemals in PSRAM). Große Ring-/Capture-Puffer bei Bedarf per `ps_malloc()` in den 8-MB-PSRAM.
4. **PDM-DC-Offset auf T1:** Das Onboard-PDM-Mikrofon hat oft einen merklichen DC-Offset. Vor RMS-Berechnung, WAV-Streaming und Inferenz zwingend einen DC-Blocker (~80–100 Hz) vorschalten.
5. **WM8960 Audio Codec Board (Quarz, MCLK & 3,3 V / 5 V):** In M1 prüfen, ob das Board einen eigenen Quarz hat (sonst `MCLK` auf `D6`/`GPIO43` aktivieren) und welche Spannung (`3,3 V` Logik vs. `5 V` für `SPKVDD`/Speaker) aufgedruckt ist. Im Spielbetrieb externes 5-V-Netzteil / Powerbank nutzen.
6. **Boot-/Strapping-Pins (`D6`/`GPIO43` & `D2`/`GPIO3`):** `D6` (`U0TXD`) gibt beim Reset/Boot kurz Boot-Logs aus, bevor die Firmware ihn übernimmt; `D2` (`GPIO3`) ist ein ESP32-S3 Strapping-Pin (bei ungewöhnlichem Boot-Verhalten prüfen).
7. **Dual-Channel Edge Impulse (`run_classifier` vs. `run_classifier_continuous`):** Niemals `run_classifier_continuous()` für `T1` und `T2` gemischt aufrufen (nutzt einen einzigen internen Global-Puffer). Immer `run_classifier()` getrennt auf `RB_T1` und `RB_T2` aufrufen.
8. **I2S-API (Arduino-ESP32 3.x) & Upload:** Für `I2S0` + `I2S1` Full-Duplex die ESP-IDF-5.x-API (`driver/i2s_std.h` + `driver/i2s_pdm.h`) nutzen, nicht Legacy-`driver/i2s.h`. Kamera-Aufsatz **nicht** abziehen. Upload hängt bei `Connecting...`? `BOOT` gedrückt halten → USB-C einstecken → loslassen → neu flashen.

---

## 5. Abschluss-Checkliste (Projekt)

- [ ] Code sauber im eigenen Git-Repository (inkl. `.gitignore`, ohne `.pio/`)
- [ ] Projekt-`README.md` mit Aufbau, Pinout, Foto/Schaltplan und Kurzanleitung
