# Bauplan & Meilensteine (M0 – M5)

Jeder Meilenstein hat konkrete Aufgaben und ein klares **Verifikationskriterium**. Erst wenn ein Schritt verifiziert ist, geht es weiter.

---

## M0: PlatformIO-Projekt & Basis-Test
**Ziel:** Sauberes Build-Setup entsprechend der Hackathon-Vorgabe (ohne SD-Karte).

- **Aufgaben:**
  1. Neues Projekt außerhalb der Doku anlegen (Basis: `BoardDocs/XIAO-ESP32-S3-Sense/`).
  2. `platformio.ini` und `include/config.h` aus [AGENT_HANDOFF.md](AGENT_HANDOFF.md) übernehmen (feste `pioarduino`-Plattform `55.03.30-2`, PSRAM aktiv).
  3. Startprogramm (`example.cpp`) flashen.
- **Verifikation:**
  - `pio run` kompiliert fehlerfrei.
  - Serial Monitor (115200 Baud) zeigt `PSRAM: 8388608 Bytes` (8 MB) und User-LED (`GPIO21`) blinkt.

---

## M1: Hardware-Bringup (RB-TFT1.8, WM8960, Speaker)
**Ziel:** Jede Hardware-Komponente einzeln auf dem korrekten Bus verifizieren, bevor Audio/KI dazukommen.

- **Aufgaben:**
  1. **WM8960 Audio Codec Board prüfen:** Vor dem Einschalten auf der Platine kontrollieren, ob ein Quarz bestückt ist (`MCLK` auf `D6` nötig oder optional) und welche Versorgungsspannung (`3,3 V` vs. `5 V` für Speaker) aufgedruckt ist.
  2. Hardware nach [ARCHITECTURE_HARDWARE.md](ARCHITECTURE_HARDWARE.md) stromlos verkabeln (3,3 V Logik prüfen; bei Speaker-Betrieb externes 5-V-Netzteil/Powerbank nutzen!).
  3. **I2C-Scan** auf `D4` (`GPIO5`) / `D5` (`GPIO6`) → WM8960 (`0x1A`) muss gefunden werden.
  4. **RB-TFT1.8 SPI-Test** (`SCK=D8`, `MOSI=D10`, `DC=D9`, `CS=D7`) mit `Adafruit_ST7735` → Testtext „Tischkicker Ready“ / `T1 0 : 0 T2` (128×160) darstellen.
  5. **WM8960 Speaker-Test:** Kurzen Sinuston (440 Hz, 0,5 s) über `I2S1 TX` (`D3`) an den Speaker ausgeben.
- **Verifikation:**
  - WM8960-Quarz-Status & Versorgungsspannung (`3,3 V`/`5 V`) dokumentiert.
  - I2C-Scanner listet `0x1A` auf.
  - RB-TFT1.8 zeigt lesbaren Text ohne Grafikfehler.
  - Speaker gibt hörbaren Testton sauber ohne Kratzen aus.

---

## M2: Dual-Audio-Capture (T1 + T2) & USB-WAV-Recorder
**Ziel:** Saubere, gleichzeitige Audioaufnahme von **T1** (Builtin Mic) und **T2** (Ext. Mic am WM8960) inkl. Export direkt auf den Laptop.

- **Aufgaben:**
  1. `I2S0` im PDM-RX-Modus (`GPIO42`/`GPIO41`, 16 kHz, 16-bit) konfigurieren, **DC-Blocker (~80–100 Hz)** aktivieren und RMS-Pegel für **T1** seriell ausgeben (I2S-DMA-Buffer im internen SRAM!).
  2. WM8960 per I2C für Mic-Input initialisieren und `I2S1` im **Full-Duplex-Modus** (16 kHz, 16-bit; `ADCDAT` auf `D2`, `DACDAT` auf `D3`, `MCLK` auf `D6` falls nötig) testen → RMS-Pegel für **T2** ausgeben.
  3. **USB-WAV-Streaming + Python-Skript (`tools/record_wav.py`):** 1,5-s-Audio-Snippets von `T1` und `T2` per USB-C an den Laptop senden und dort direkt als `.wav` (16 kHz, 16-bit Mono) speichern (Zwischenpuffer bei Bedarf per `ps_malloc` im PSRAM).
- **Verifikation:**
  - Serial-Plotter zeigt deutliche Ausschläge beim Klopfen auf T1 (Kanal T1) und T2 (Kanal T2).
  - Über `tools/record_wav.py` aufgenommene `.wav`-Dateien lassen sich am Laptop abspielen und klingen unverzerrt bei korrekter Geschwindigkeit (16 kHz).

---

## M3: Datensammlung am Kicker & Edge-Impulse-Training
**Ziel:** Trainiertes, quantisiertes TinyML-Modell für Kicker-Tore + eingebetteter Torjubel-Sound.

- **Aufgaben:**
  1. **Setup am echten Tischkicker montieren:** XIAO + WM8960 + Speaker + RB-TFT1.8 an Tor 1 (`T1`), geschirmtes Audiokabel zum Ext. Mic an Tor 2 (`T2`), Onboard-microSD eingesteckt, Stromversorgung über Powerbank / 5-V-Netzteil (kein Laptop nötig).
  2. **Pegel-Abgleich T1 & T2:** Über die RMS-Anzeige (M2) prüfen, dass `T1` (PDM + DC-Blocker) und `T2` (Ext. Mic über WM8960-PGA) bei gleich lautem Geräusch ähnlich hohe RMS-Werte liefern.
  3. **Clips über Handy-Webinterface auf microSD sammeln:** Mit WLAN `Tischkicker-AI` (`http://192.168.4.1/`) verbinden und pro Klasse (`goal`, `post_hit`, `play_noise`, `silence`) mindestens **30–50 WAV-Clips** (1,5 s @ 16 kHz, 16-bit Mono) von **beiden Toren (`T1` + `T2`)** nach `/dataset/<klasse>/` aufnehmen (manuell per Button oder per **Auto-Trigger** zum Durchschießen). Für Training (~80 %) und Testing (~20 %) zwei getrennte Aufnahme-Sessions fahren.
  4. **Qualitätskontrolle & Edge Impulse Training:** microSD am Laptop öffnen, Stichproben probehören und Fehlaufnahmen aussortieren. Clips getrennt nach Session in Edge Impulse ([Sound-Recognition-Tutorial](https://docs.edgeimpulse.com/tutorials/end-to-end/sound-recognition)) in *Training* und *Testing* hochladen (`Window Size = 1000 ms`, `Stride = 250 ms`, **Audio (MFE)** + **2D-CNN**).
  5. **Export & Torjubel-Sound:** Modell mit **EON Compiler** als **Int8-quantisierte Arduino-Library** exportieren und in `lib/` einbinden; Torjubel-Sound als PCM-Array (`include/goal_sound.h`) im internen 8-MB-Flash ablegen.
- **Verifikation:**
  - Train/Test-Split in Edge Impulse ist strikt nach **Aufnahme-Sessions / einzelnen Schüssen** getrennt (kein Data Leakage über überlappende Fenster).
  - Test-Accuracy im Edge Impulse Studio ≥ 85–90 % (geringe Verwechslung zwischen `goal` und `post_hit`).
  - Projekt baut (`pio run`) mit eingebundener Edge-Impulse-Library und Flash-Sound innerhalb des Flash-/RAM-Budgets.

---

## M4: On-Device-Inferenz, Arbitrierung & Speaker-Mute
**Ziel:** Zuverlässige Live-Erkennung beider Tore ohne Doppelzählung, Übersprechen oder Speaker-Rückkopplung.

- **Aufgaben:**
  1. Ringbuffer (1 s @ 16 kHz) für T1 und T2 anlegen.
  2. **RMS-Energy-Gate** vorschalten (Inferenz nur bei Signal über Grundrauschen) und alle 250 ms getrennt **`run_classifier()`** (nicht `run_classifier_continuous()`) auf `RB_T1` und `RB_T2` ausführen.
  3. Arbitrierungslogik implementieren: Threshold (`>= 0.80`), RMS-Energievergleich bei gleichzeitigem Trigger, 2,5 s Tor-Cooldown.
  4. **Speaker-Mute-Logik:** Bei Tor-Event Torjubel aus dem Flash über `I2S1 TX` abspielen und währenddessen + 500 ms danach die Inferenz pausieren.
- **Verifikation:**
  - Inferenzzeit + Latenz dokumentiert (< 250 ms pro Durchlauf).
  - Trockentest am Kicker: 10 Tore pro Seite (inkl. Speaker-Torjubel!), 10 Pfostenschüsse, 1 Minute normales Spiel → kein Selbst-Trigger durch den Speaker, hohe Trefferquote.

---

## M5: RB-TFT1.8 Scoreboard-UI & Live-Match-Test
**Ziel:** Spielfertiger Tischkicker Tor-Analysator mit vollständiger Scoreboard-UI.

- **Aufgaben:**
  1. Saubere Scoreboard-UI auf dem **RB-TFT1.8 (128×160, Farb-TFT)**:
     - Großer Spielstand `T1  :  T2`
     - Letztes Ereignis + Confidence (z. B. `TOR T1! (94%)`)
     - Status-Anzeige (`READY` / `COOLDOWN` / `PLAYING`) + Status-LED (`GPIO21`)
  2. Steuerung (über `BOOT`-Taste `GPIO0` / serielle Befehle): Kurz drücken = `UNDO`, lang drücken = `RESET`.
  3. Dauerlauf-Test am externen 5-V-USB-Netzteil / Powerbank.
- **Verifikation:**
  - Komplette Partie (z. B. bis 5 oder 10 Tore) am Kicker ohne Absturz, ohne Speicherleck und mit synchroner Anzeige + Speaker-Feedback durchgespielt.
