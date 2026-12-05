# Hardware-Architektur & Pin-Belegung

Dieses Dokument beschreibt die vollständige Hardware-Verschaltung des **Tischkicker Tor-Analysators** auf Basis des **Seeed XIAO ESP32-S3 Sense** (**ohne SD-Karte**; mit **T1** / **T2**, **WM8960 Audio Codec Board**, **Speaker** und **Joy-IT RB-TFT1.8**).

---

## 1. System-Blockdiagramm (Aufbau am Tischkicker)

```mermaid
flowchart LR
    subgraph T1_Zone["Tor T1 (Kopfseite 1)"]
        PDM["Builtin Mic (XIAO Sense)<br/>GPIO42 CLK / GPIO41 DATA"]
        SPK["Speaker<br/>(Torjubel aus Flash)"]
    end

    subgraph T2_Zone["Tor T2 (Kopfseite 2)"]
        MIC2["Ext. Mic"]
    end

    subgraph MCU["Seeed XIAO ESP32-S3 Sense"]
        I2S0["I2S0 (PDM RX)<br/>16 kHz / 16-bit"]
        I2S1["I2S1 (Full-Duplex TX+RX)<br/>16 kHz / 16-bit"]
        I2C["I2C Master<br/>(D4 SDA / D5 SCL)"]
        SPI["SPI Bus (dediziert)<br/>(D8 SCK / D10 MOSI)"]
        FLASH["8 MB Flash / LittleFS<br/>(Torjubel-Audio)"]
    end

    WM["WM8960 Audio Codec Board<br/>(I2C Addr 0x1A)"]
    TFT["Joy-IT RB-TFT1.8 (ST7735R)<br/>4-Draht SPI (128x160)"]

    PDM --> I2S0
    MIC2 -->|"Geschirmtes Audiokabel"| WM
    WM -->|"ADCDAT (D2)"| I2S1
    I2S1 -->|"DACDAT (D3)"| WM
    WM -->|"Speaker Out"| SPK
    I2C <-->|"Control / Gain"| WM
    FLASH -.->|"Sound bei Tor"| I2S1
    SPI -->|"SCK / MOSI / DC(D9) / CS(D7)"| TFT
```

### Physische Platzierung
* **ESP32 + WM8960 Audio Codec Board + RB-TFT1.8 + Speaker** sitzen kompakt beieinander an **Tor T1** (kurze Digitalkabel < 15 cm für I2S/I2C/SPI).
* Zu **Tor T2** läuft nur das **geschirmte analoge Audiokabel** vom `Ext. Mic` zum Mic-Eingang des WM8960.

---

## 2. Kritische Hardware-Checks vor dem Einschalten (M1)

### A. Joy-IT RB-TFT1.8 ist 4-Draht-SPI — NICHT I2C!

> [!CAUTION]
> Auf dem **Joy-IT RB-TFT1.8** (Controller **ST7735R**, 3,3 V Logik) sind die SPI-Pins mit `SCL` und `SDA` beschriftet. Das ist **kein I2C-Bus**, sondern **4-Draht-SPI**:
> - `SCL` am Display = **SPI SCK** (`D8` / `GPIO7`)
> - `SDA` am Display = **SPI MOSI** (`D10` / `GPIO9`)
> - `RS` / `DC` = **Data/Command** (`D9` / `GPIO8` — frei, weil ohne SD-Karte kein `MISO` gebraucht wird!)
> - `CS` = **Chip Select** (`D7` / `GPIO44`)
> - `RES` / `RST` = **Reset** (an `3V3` über 10 kΩ oder an XIAO `RST`; alternativ an `D6`, falls WM8960 einen eigenen Quarz hat)
>
> Der rückseitige SD-Slot auf dem RB-TFT1.8 und der Onboard-SD-Slot auf dem XIAO Sense bleiben unbenutzt.

### B. WM8960 Audio Codec Board — Quarz & Spannung prüfen

1. **Quarz-Bestückung prüfen:** Auf der Platine schauen, ob ein Quarz/Oszillator (z. B. 12 MHz oder 24 MHz) bestückt ist. Falls vorhanden, ist `MCLK` auf `D6` optional; ohne Quarz muss der ESP32-S3 `MCLK` auf `D6` ausgeben.
2. **Versorgungsspannung & Jumper prüfen:** Die auf dem Board aufgedruckte Spannung (`3,3 V` Logik vs. `5 V` für die Speaker-Endstufe / `SPKVDD`) und eventuelle Löt-/Steck-Jumper vor dem ersten Einschalten kontrollieren.

---

## 3. Vollständige Pin-Belegung (XIAO ESP32-S3 Sense)

> [!TIP]
> **Single Source of Truth:** Alle Pin-Definitionen im Code zentral als GPIO-Konstanten in `include/config.h` (siehe [AGENT_HANDOFF.md](AGENT_HANDOFF.md)) ablegen, um Verwechslungen zwischen `D`-Nummern und `GPIO`-Nummern zu vermeiden.

Ohne SD-Karte entfällt `SPI MISO` (`D9`), sodass alle Signale exakt und konfliktfrei auf die 11 Pins `D0`–`D10` passen:

| XIAO Pin | ESP32-S3 GPIO | Richtung / Bus | Ziel-Komponente | Funktion / Hinweis |
|---|---|---|---|---|
| **D0** | `GPIO1` | I2S1 Out | WM8960 | `BCLK` (Bit Clock) |
| **D1** | `GPIO2` | I2S1 Out | WM8960 | `LRCLK` / `WS` (Word Select) |
| **D2** | `GPIO3` | I2S1 In | WM8960 | `ADCDAT` (`DIN` — Ext. Mic T2 → ESP32). *Hinweis: ESP32-S3 Strapping-Pin (JTAG-Quelle; im Normalbetrieb unkritisch, bei Boot-Problemen prüfen).* |
| **D3** | `GPIO4` | I2S1 Out | WM8960 | `DACDAT` (`DOUT` — ESP32 → Speaker) |
| **D4** | `GPIO5` | I2C SDA | WM8960 | I2C-Daten (`0x1A`) |
| **D5** | `GPIO6` | I2C SCL | WM8960 | I2C-Takt (`0x1A`) |
| **D6** | `GPIO43` | I2S1 Out | WM8960 | `MCLK` (falls WM8960 ohne eigenen Quarz). *Hinweis: `U0TXD` — gibt beim Reset/Boot kurz ROM-Boot-Logs aus, bevor die Firmware den Pin übernimmt.* |
| **D7** | `GPIO44` | SPI CS | RB-TFT1.8 | `CS` (Display Chip Select) |
| **D8** | `GPIO7` | SPI SCK | RB-TFT1.8 | Display `SCL` (SPI Takt) |
| **D9** | `GPIO8` | SPI DC | RB-TFT1.8 | Display `RS / DC` (Data/Command) |
| **D10** | `GPIO9` | SPI MOSI | RB-TFT1.8 | Display `SDA` (SPI Daten zum Display) |

### Interne Pins auf dem Sense-Erweiterungsboard

| Funktion | GPIO | Hinweis |
|---|---|---|
| **Builtin Mic CLK** | `GPIO42` | Intern auf dem Sense-Board (`I2S0` PDM) → **Tor T1** |
| **Builtin Mic DATA** | `GPIO41` | Intern auf dem Sense-Board (`I2S0` PDM) → **Tor T1** |
| **Status-LED (`LED_BUILTIN`)** | `GPIO21` | **Komplett frei** als Status-LED nutzbar (keine SD-Karte aktiv) |
| **Kamera OV3660** | B2B-Stecker | **Aufgesteckt lassen** (empfindlicher Stecker), im Code nicht initialisieren |
| **BOOT-Taste** | `GPIO0` | Im Betrieb als `UNDO`/`RESET`-Taster nutzbar (nach dem Booten!) |

---

## 4. Stromversorgung & Sicherheitsregeln

Gemäß [Dos & Don'ts](../DosAndDonts/README.md):

1. **Strikt 3,3 V Logik:** Niemals `5V` an einen GPIO oder an die Datenpins von WM8960 / RB-TFT1.8 legen (das RB-TFT1.8 arbeitet laut Datenblatt mit **3,3 V**).
2. **Speaker-Versorgung am WM8960:** Die Digital-Logik des WM8960 läuft auf **3,3 V**, die Lautsprecher-Endstufe (`SPKVDD`) benötigt bei vielen Modulen **5 V** (Datenblatt/Jumper prüfen!).
3. **Gemeinsame Masse (`GND`):** XIAO, WM8960, RB-TFT1.8 und Netzteil teilen sich denselben `GND`.
4. **USB-Schutz (wichtig wegen Speaker!):** Sobald der Speaker angeschlossen ist, das System im Dauerbetrieb **nicht über den Laptop-USB** betreiben, sondern über ein **externes 5-V-USB-Netzteil** oder eine **Powerbank**. Laptop-USB nur zum Flashen/Debuggen/Aufnehmen (bei abgeklemmtem Speaker oder vorsichtigem Pegel).
5. **Wärme & Antenne:** Sense-Board nicht luftdicht einbauen; falls WLAN genutzt wird, U.FL-Antenne gerade aufdrücken.
