# TinyML-Pipeline: Dual-Audio, Training & On-Device-Inferenz

Dieses Dokument beschreibt die Audio-Erfassung für **T1** und **T2**, die Audio-Ausgabe über den **Speaker**, die Datensammlung per **USB-C am Laptop** (ohne SD-Karte), das Training mit **Edge Impulse** und die Echtzeit-Inferenz auf dem **ESP32-S3**.

---

## 1. Audio-Erfassung & -Wiedergabe (16 kHz / 16-bit)

Beide I2S-Peripherien des ESP32-S3 laufen mit einheitlicher Sample-Rate (**16 000 Hz, 16-bit**):

| Kanal | Funktion | Hardware | I2S-Port | Modus |
|---|---|---|---|---|
| **T1 (Eingang)** | Tor T1 überwachen | Builtin PDM-Mikrofon (`GPIO42`/`GPIO41`) | `I2S0` | PDM RX (Mono) |
| **T2 (Eingang)** | Tor T2 überwachen | Ext. Mic → WM8960 (`ADCDAT` = `D2`) | `I2S1` | Full-Duplex RX |
| **Speaker (Ausgang)** | Torjubel / Sound-Feedback | WM8960 → Speaker (`DACDAT` = `D3`) | `I2S1` | Full-Duplex TX |

> [!TIP]
> **Pegel-Abgleich:** Das Builtin Mic (T1) und das Ext. Mic am WM8960 (T2) haben unterschiedliche Empfindlichkeiten. Vor der Datensammlung beide Kanäle über den **PGA/Mic-Gain des WM8960** grob auf ähnliche RMS-Werte bei gleichem Geräusch kalibrieren.

### PDM-DC-Offset-Filterung (T1)
Das Onboard-PDM-Mikrofon des XIAO ESP32-S3 Sense besitzt oft einen merklichen **DC-Offset**. Vor der RMS-Berechnung, der WAV-Übertragung und der TinyML-Inferenz muss daher ein einfacher **DC-Blocker / Hochpass (~80–100 Hz)** auf die Samples angewendet werden:

```cpp
// Einfacher 1st-Order DC-Blocker (~80-100 Hz bei 16 kHz)
float y = (float)x - prev_x + 0.995f * prev_y;
prev_x = (float)x;
prev_y = y;
```

---

## 2. Klassen-Design (Edge Impulse)

Zur Vermeidung von Fehlalarmen werden **4 Klassen** empfohlen:

| Klasse | Beschreibung | Beispiele für Aufnahmen |
|---|---|---|
| `goal` | Ball schlägt im Tor ein (Tor-Treffer) | Normale Schüsse, harte Schüsse, Abpraller ins Tor |
| `post_hit` | Ball trifft Pfosten, Latte oder Bande (kein Tor!) | Lattenkracher, Pfostenschuss, Banden-Knall |
| `play_noise` | Normales Spielgeschehen | Stangen-Klackern, Figuren-Passen, Stimmen/Jubel |
| `silence` | Hintergrundrauschen | Raumgeräusche ohne Spielbetrieb |

### Empfohlene Datenmenge & Kein Data Leakage (Train/Test-Split)
- **Mindestens 30–50 Clips à 1–2 Sekunden** pro Klasse (`goal` und `post_hit` mit vielen Variationen).
- Aufnahmen von **beiden Mikrofonen (T1 + T2)** gemischt in den Datensatz geben, damit das Modell gegenüber leichten Klangunterschieden beider Mikrofone robust bleibt.
- **Kein Data Leakage beim Split:** Aufnahmen strikt nach **Aufnahme-Sessions bzw. einzelnen Schüssen (Dateien)** in *Training* und *Testing* trennen! Niemals überlappende Zeitfenster desselben Schusses auf beide Splits verteilen — sonst täuscht Edge Impulse 99 % Accuracy vor, versagt aber am echten Tischkicker.

---

## 3. Datensammlung per USB-C & Torjubel-Sound im Flash (ohne SD-Karte)

### A. Datensammlung direkt auf den Laptop (`tools/record_wav.py`)
Statt einer SD-Karte streamt der ESP32-S3 im **Data-Collection-Modus** das 16-kHz-/16-bit-Audio (DC-gefiltert) über **USB-C Serial** (921600 Baud oder native USB-CDC) an ein kleines Python-Skript auf dem Laptop:

1. Kommando am Laptop starten (z. B. `python tools/record_wav.py --label goal --channel t1`).
2. Ein einfacher Pre-Trigger- oder Tastendruck-Frame (1,5 s) wird empfangen und direkt als gültige **16 kHz, 16-bit Mono `.wav`** in `dataset/<klasse>/` gespeichert.
3. Clips am Laptop kurz probehören und direkt in **Edge Impulse Studio** hochladen (*Data Acquisition → Upload Data*).

### B. Torjubel-Sound im internen 8-MB-Flash
Ein 2-Sekunden-Torjubel (16 kHz, 16-bit Mono) benötigt nur **64 KB**. Der Sound wird als C-Header (`include/goal_sound.h` mit `const int16_t GOAL_SOUND_PCM[]`) oder per **LittleFS** direkt im internen 8-MB-Flash des ESP32-S3 abgelegt — schnell, ausfallsicher und ohne SD-Mount.

---

## 4. Edge Impulse: DSP & Modell-Konfiguration

Grundlage: [Edge Impulse Tutorial: Sound Recognition](https://docs.edgeimpulse.com/tutorials/end-to-end/sound-recognition)

| Parameter | Empfohlener Wert | Begründung |
|---|---|---|
| **Window Size** | `1000 ms` | Genug Zeit für Einschlag + Torkasten-Nachhall |
| **Window Increase (Stride)** | `250 ms` | 4 Inferenzen pro Sekunde im Sliding Window (Tutorial-Standard: `500 ms`) |
| **DSP Block** | **Audio (MFE)** | Mel-Filterbank Energy — im Tutorial explizit für Nicht-Sprach-Geräusche empfohlen (statt MFCC) |
| **Classifier** | **Classification (Keras) — 2D-CNN** | Behandelt das MFE-Spektrogramm wie ein 2D-Bild; kompakt und schnell auf ESP32-S3 |
| **Optimierung / Compiler** | **EON Compiler + Int8 (quantized)** | Reduziert RAM/Flash deutlich bei gleicher Genauigkeit und nutzt ESP32-S3 SIMD |
| **Export** | **Arduino Library (`.zip`)** | Direkt unter `lib/` in PlatformIO einbindbar |

---

## 5. Echtzeit-Inferenz, Tor-Arbitrierung & Speaker-Schutz (Dual-Core)

```mermaid
flowchart TD
    subgraph Core0["Core 0: Audio I/O (High Priority)"]
        DMA_T1["I2S0 DMA Read (T1)<br/>+ DC-Blocker"] --> RB_T1["Ringbuffer T1 (16000 Samples = 1 s)"]
        DMA_T2["I2S1 Full-Duplex RX (T2)"] --> RB_T2["Ringbuffer T2 (16000 Samples = 1 s)"]
        PCM_TX["Torjubel PCM<br/>(aus 8 MB Flash)"] -->|"wenn isPlayingAudio"| DMA_SPK["I2S1 Full-Duplex TX (Speaker)"]
    end

    subgraph Core1["Core 1: TinyML & UI"]
        RB_T1 -->|"alle 250 ms (wenn nicht muted & > RMS-Gate)"| INF_T1["Edge Impulse run_classifier() T1 + RMS"]
        RB_T2 -->|"alle 250 ms (wenn nicht muted & > RMS-Gate)"| INF_T2["Edge Impulse run_classifier() T2 + RMS"]
        INF_T1 --> ARB["Arbitrierung & Cooldown"]
        INF_T2 --> ARB
        ARB -->|"Tor T1 oder T2"| ACTION["Score++ · RB-TFT1.8 Update · Speaker Torjubel"]
    end
```

> [!IMPORTANT]
> **Dual-Channel-Inferenz (`run_classifier` statt `run_classifier_continuous`):** Die Edge-Impulse-Funktion `run_classifier_continuous()` nutzt intern **einen einzigen globalen Sliding-Window-Puffer** und darf daher **nicht** abwechselnd für `T1` und `T2` aufgerufen werden! Stattdessen für beide Kanäle getrennt **`run_classifier(&signal_t1, &result_t1, false)`** bzw. **`run_classifier(&signal_t2, &result_t2, false)`** auf den beiden eigenen 1-s-Ringbuffern (`RB_T1`, `RB_T2`) aufrufen.

### Speicher-Architektur (DMA-RAM vs. PSRAM)
* **Interner DMA-fähiger SRAM:** Alle **I2S-DMA-Buffer** für `I2S0` und `I2S1` müssen zwingend im internen SRAM liegen (niemals in PSRAM — DMA greift direkt auf internen SRAM zu). Auch die Edge-Impulse-Tensor-Arena sollte, solange sie passt, im schnellen internen SRAM liegen.
* **8-MB-PSRAM (`ps_malloc`):** Große Audio-Ringbuffer oder Zwischenpuffer für den USB-Aufnahmemodus werden bei Bedarf per `ps_malloc()` in den PSRAM ausgelagert.

### Schutz vor Übersprechen, Rauschen & Speaker-Rückkopplung
1. **RMS-Energy-Gate:** Die TinyML-Inferenz wird nur ausgelöst, wenn der DC-gefilterte RMS-Pegel eines Fensters über dem Grundrauschen-Schwellenwert liegt. Das spart Rechenzeit und verhindert Fehlalarme bei Stille.
2. **Confidence-Threshold:** Klasse `goal` muss `>= 0.80` (am Kicker feintunen) erreichen.
3. **Übersprech-Filter (T1 vs. T2):** Triggern beide Tore innerhalb von ~500 ms auf `goal`, gewinnt das Tor mit der höheren **RMS-Signalenergie**.
4. **Tor-Cooldown:** Nach einem gezählten Tor bleibt die Tor-Erkennung für **2500 ms** gesperrt (gegen nachrollende/springende Bälle).
5. **Speaker-Mute (wichtig!):** Da der **Speaker direkt neben T1 (`Builtin Mic`)** sitzt, wird während der gesamten Torjubel-Wiedergabe (`isPlayingAudio == true`) **plus 500 ms Nachlaufzeit** die Inferenz pausiert bzw. verworfen, damit der Speaker kein zweites Tor auslöst.
