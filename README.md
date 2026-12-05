# Tischkicker Tor-Analysator — Projektplan

> **Projektziel:** Akustische Tor-Erkennung an beiden Toren (**T1** & **T2**) eines Tischkickers mit einem **Seeed XIAO ESP32-S3 Sense** und **TinyML** (On-Device-Inferenz), inklusive Live-Spielstandsanzeige auf einem **Joy-IT RB-TFT1.8** (4-Draht-SPI) und Torjubel-Sound aus dem **internen Flash** über einen **Speaker** am **WM8960 Audio Codec Board**. *(Ohne SD-Karte.)*

---

## 1. Übersicht & Hardware-Setup

| Komponente | Rolle im System | Anbindung |
|---|---|---|
| **Seeed XIAO ESP32-S3 Sense** | Haupt-MCU (Dual-Core 240 MHz, 8 MB PSRAM, 8 MB Flash) | USB-C (Datenaufnahme am Laptop; im Spielbetrieb externes 5-V-Netzteil / Powerbank) |
| **Builtin Mic** (XIAO Sense) | Sensor **Tor T1** | `I2S0` PDM RX intern (`GPIO42` CLK, `GPIO41` DATA) |
| **Ext. Mic + WM8960 Audio Codec Board** | Sensor **Tor T2** (geschirmtes Audiokabel quer unter dem Kicker) | `I2S1` Full-Duplex RX (`ADCDAT` = `D2`) + `I2C` (`0x1A` auf `D4`/`D5`) |
| **Speaker (am WM8960 Audio Codec Board)** | Torjubel / Sound-Feedback aus internem Flash/LittleFS | `I2S1` Full-Duplex TX (`DACDAT` = `D3`) |
| **Joy-IT RB-TFT1.8 (ST7735R)** | Spielstand- & Status-Anzeige (128×160 px, 3,3 V) | **4-Draht-SPI** (`D8` SCK, `D10` MOSI, `D9` RS/DC, `D7` CS) |
| **Status-LED (`LED_BUILTIN`)** | Visuelles Feedback (frei, da keine SD-Karte genutzt wird) | `GPIO21` intern |

> [!NOTE]
> **Warum ohne SD-Karte?** Trainingsdaten (`M2`/`M3`) werden bei der Aufnahme direkt per USB-C an ein Python-Skript auf dem Laptop gestreamt (`tools/record_wav.py`). Der Torjubel-Sound (~64 KB für 2 s @ 16 kHz) liegt direkt im 8-MB-Flash des ESP32-S3. Dadurch bleibt `D9` (`GPIO8`) frei und das RB-TFT1.8 passt samt WM8960-Full-Duplex und `MCLK` exakt auf alle 11 Pins.

---

## 2. Definition of Done (DoD)

Das Projekt gilt als erfolgreich abgeschlossen, wenn:

1. **Hardware-Bringup:** XIAO ESP32-S3 Sense (8 MB PSRAM), WM8960 (`0x1A` inkl. Mic-In + Speaker-Out) und RB-TFT1.8 (4-Draht-SPI) stabil zusammenarbeiten.
2. **Datensatz & Modell:** Reale Kicker-Audioaufnahmen (`goal`, `post_hit`, `play_noise`, `silence`) per USB-C am Laptop gesammelt und ein Edge-Impulse-TinyML-Modell (`Audio MFE` + `2D-CNN`, `EON` + `Int8`) trainiert und als C++-Library exportiert wurde.
3. **Echtzeit-Erkennung:** Beide Tore (`T1` via Builtin Mic + DC-Blocker, `T2` via Ext. Mic am WM8960) werden kontinuierlich in Echtzeit via `run_classifier()` klassifiziert, inklusive RMS-Energy-Gate, Übersprech-Filter (RMS-Energievergleich), Cooldown (2,5 s) und **akustischer Stummschaltung während der Speaker-Wiedergabe (+500 ms)**.
4. **Anzeige & Audio-Feedback:** Das RB-TFT1.8 zeigt den aktuellen Spielstand (`T1 : T2`), das letzte Ereignis und den Systemstatus; bei einem Tor spielt der Speaker den Torjubel-Sound aus dem internen Flash.
5. **Dokumentation & Repo:** Code liegt sauber im eigenen Git-Repository mit eigener `README.md` (inkl. Schaltplan/Pinout).

---

## 3. Planungsdokumente (Index)

| Dokument | Inhalt |
|---|---|
| [ARCHITECTURE_HARDWARE.md](ARCHITECTURE_HARDWARE.md) | System-Layout (`T1`/`T2`, WM8960, Speaker, RB-TFT1.8 SPI), komplette 11-Pin-Belegung, Stromversorgung |
| [TINYML_PIPELINE.md](TINYML_PIPELINE.md) | Dual-Channel-Audio (`I2S0` + `I2S1` Full-Duplex), USB-WAV-Capture, Edge Impulse, DMA-RAM vs. PSRAM, Speaker-Mute |
| [BUILD_PLAN.md](BUILD_PLAN.md) | 6 Meilensteine (`M0`–`M5`) mit konkreten Aufgaben und Verifikationskriterien |
| [AGENT_HANDOFF.md](AGENT_HANDOFF.md) | Direkt-Briefing für den Bau-Agenten inkl. `platformio.ini`, `include/config.h`, Modulstruktur & Fallstricken |

---

## 4. Referenzen im Hackathon-Repository

- [BoardDocs: XIAO ESP32-S3 Sense](../BoardDocs/XIAO-ESP32-S3-Sense/README.md) & [Basisboard XIAO ESP32-S3](../BoardDocs/XIAO-ESP32-S3/README.md)
- [Erste Schritte (VS Code + PlatformIO)](../GettingStarted/README.md)
- [Dos & Don'ts (Spannung, USB, Löten, Akkus)](../DosAndDonts/README.md)
- [Ressourcen (Edge Impulse, ESP32, Git)](../Resources/README.md) & [Edge Impulse: Sound Recognition Tutorial](https://docs.edgeimpulse.com/tutorials/end-to-end/sound-recognition)
- [Materialliste](../MaterialsList/hackathon-stueckliste.csv)
