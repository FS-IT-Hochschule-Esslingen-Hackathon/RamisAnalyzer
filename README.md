# Hackathon WS 26-27 SlopMaxxer

# RamisAnalyzer - Tischkicker Torzähler mit TinyML

Ein automatischer Tischkicker-Torzähler mit Audio-Erkennung auf einem Seeed XIAO ESP32-S3 Sense, kleinem Display, Handy-Weboberfläche und Torjubel-Sound. Entstanden beim Embedded AI Hackathon der Fachschaft IT an der Hochschule Esslingen.

## 1. Motivation

Wir spielen in den Pausen gerne eine Runde Tischkicker. Dabei passiert eigentlich immer dasselbe: "Wie steht's eigentlich gerade?" Im Eifer des Gefechts vergisst garantiert jemand, den manuellen Zählstein weiterzuschieben.

Deshalb wollten wir einen einfachen, automatischen Torzähler bauen, der den Spielstand von selbst mitzählt, ohne dass man groß am Kicker herumbasteln muss. Die Idee war, die Tore einfach über den Klang zu erkennen, weil ein Ball im Torkasten anders klingt als normales Geklapper oder ein Pfostentreffer.

## 2. Unser Plan

Vor dem Start hatten wir einen ziemlich klaren Plan:

- An beiden Toren sitzt jeweils ein Mikrofon (einmal das eingebaute Mikrofon am Board für Tor 1 und ein externes Mikrofon mit Kabel für Tor 2).
- Ein kleines KI-Modell läuft direkt auf dem Mikrocontroller und entscheidet live, ob gerade ein Tor gefallen ist oder nicht.
- Ein kleines Farbdisplay zeigt den aktuellen Spielstand an.
- Bei jedem Tor spielt ein kleiner Lautsprecher einen Jubel-Sound ab.
- Am Anfang dachten wir, dass wir ohne SD-Karte auskommen und die Trainingsdaten einfach über USB am Laptop aufnehmen.

Grob hatten wir das Ganze in kleine Schritte aufgeteilt: erst die Hardware einzeln testen, dann Geräusche am Kicker aufnehmen, das Modell trainieren und am Schluss alles zusammenbringen.

![Aufbau am Tischkicker](docs/kicker_aufbau.svg)

## 3. Umsetzung

### Was wir gebaut haben

Am Ende ist ein eigenständiges kleines Gerät herausgekommen, das komplett ohne Laptop oder Cloud am Tischkicker läuft:

- **Live-Torerkennung auf beiden Toren:** Der ESP32-S3 hört dauerhaft beide Mikrofone ab und lässt ein kleines Edge-Impulse-Modell (Int8-quantisiert) direkt auf dem Chip laufen. Bei einem erkannten Tor zählt der Spielstand hoch und über den Lautsprecher läuft ein Torjubel.
- **Boot-Banner und Sounds von der microSD:** Über den microSD-Slot auf dem Board zeigt das Display beim Einschalten unser eigenes Startbild (`ROM/banner.png`) und spielt einen kurzen Start-Sound ab, bevor der Spielstand erscheint.
- **Handy-Weboberfläche:** Weil niemand beim Kickern einen Laptop danebenstehen haben will, macht der ESP32 ein eigenes WLAN auf (`Tischkicker-AI`, erreichbar unter `http://192.168.4.1/`). Darüber kann man den Spielstand korrigieren (Undo, Reset, manuelles Tor), die Lautstärke anpassen und auch direkt neue Trainings-Clips (`goal` / `no_goal`) auf der SD-Karte aufnehmen und im Browser anhören.
- **Trainingsdaten vom echten Kicker:** Wir haben echte Tore, Pfostentreffer, normales Spielgeklapper und Hintergrundgeräusche auf beiden Seiten aufgenommen. Im Modell fassen wir alles in zwei Klassen zusammen: `goal` und `no_goal`. Damit kam das Modell in Edge Impulse auf rund 91,7 % Genauigkeit.

### Was uns Probleme gemacht hat

Ganz reibungslos lief es natürlich nicht. Hier die nervigsten Baustellen aus dem Hackathon:

- **Audio-Pegel und DC-Offset:** Das eingebaute Mikrofon (Tor 1) hatte einen starken Gleichanteil im Signal, das externe Mikrofon (Tor 2) war dagegen viel zu laut und hat bei harten Schüssen übersteuert. Mit einem einfachen Filter im Code und `-6 dB` Eingangspegel am WM8960-Board hat es dann gepasst.
- **Mehrere Modell-Versionen wegen Overfitting auf laute Geräusche:** Unsere ersten Modelle haben zu stark auf reine Lautstärke reagiert statt wirklich auf den typischen Klang im Torkasten. Dadurch haben kurze, laute Geräusche wie plötzliches Reden, Lachen oder Schreien neben dem Kicker öfter fälschlicherweise ein Tor ausgelöst. Wir mussten das Modell über mehrere Iterationen nachschärfen und gezielt mehr Negativbeispiele (`no_goal`) aufnehmen, bis es stabil lief.
- **Verkabelung und sicheres Löten:** Gerade rund um den kleinen XIAO, das Audio-Board, das Display und das lange Mikrofonkabel unterm Kicker war die Verdrahtung ordentlich Gefummel. Sauber und sicher zu löten, sodass am wackelnden Tischkicker nichts lose wird oder Wackelkontakte bekommt, hat uns ziemlich viel Zeit gekostet.

## 4. Teileliste & Tech-Stack

### Teileliste

| Menge | Bauteil | Wofür? |
|---:|---|---|
| 1x | Seeed XIAO ESP32-S3 Sense | Mikrocontroller, eingebautes Mikrofon (Tor 1) und microSD-Slot |
| 1x | WM8960 Audio Codec Board | Mikrofoneingang für Tor 2 und Ausgang für den Lautsprecher |
| 1x | Externes Mikrofon + geschirmtes Kabel | Mikrofon für Tor 2 |
| 1x | Kleiner Mono-Lautsprecher (3 W, 4 Ohm) | Start-Sound und Torjubel |
| 1x | Joy-IT RB-TFT1.8 (1,8" Farbdisplay) | Boot-Banner und Spielstandsanzeige |
| 1x | microSD-Karte (FAT32) | Bilder, Sounds (`/rom/`) und Audio-Aufnahmen (`/dataset/`) |
| 1x | USB-C Netzteil oder Powerbank (5 V) | Stromversorgung am Kicker (wegen dem Lautsprecher lieber nicht dauerhaft am Laptop-USB) |
| div. | Breadboard, Jumperkabel, Schaltdraht | Verkabelung |

![Verkabelung und Pin-Belegung](docs/verkabelung.svg)

### Tech-Stack

- **Firmware:** C++ mit Arduino-Framework auf ESP32-S3, gebaut mit **PlatformIO** (`pioarduino`) und FreeRTOS (Audio und KI getrennt auf beiden Kernen)
- **KI / Audio:** **Edge Impulse** (MFE-Features + kleines 2D-CNN, Int8-quantisiert), ESP-IDF I2S-Treiber und SparkFun WM8960 Library
- **Display & Web-UI:** Adafruit GFX / ST7735 sowie eigener Wi-Fi Access Point mit kleinem Webserver direkt auf dem ESP32
- **Hilfsskripte:** Python 3 mit FFmpeg und Pillow (in [`tools/`](tools/)) zum Konvertieren von Banner und Sounds für die SD-Karte sowie zum Vorbereiten der Trainingsdaten

### Kurz zum Ausprobieren

1. Banner und Sounds für die microSD umwandeln und in `/rom/` auf die Karte kopieren:
   ```bash
   python3 tools/prepare_sd_rom.py
   ```
2. Firmware bauen und flashen:
   ```bash
   pio run -t upload
   ```
3. Mit dem WLAN `Tischkicker-AI` (Passwort: `kicker123`) verbinden, im Browser `http://192.168.4.1/` öffnen und losspielen.

## 5. Wie wir KI zum Bauen benutzt haben

Beim Entwickeln haben wir einen KI-Coding-Agenten direkt in unserem Repository eingesetzt. Damit das Ganze sauber bleibt, haben wir ihm ein einfaches Setup vorgegeben:

- In der [`AGENTS.md`](AGENTS.md) stehen klare Grundregeln: erst im Hackathon-Repo nach Pinouts und Sicherheitsregeln schauen, alle Pins zentral in [`include/config.h`](include/config.h) pflegen, nach Änderungen wirklich bauen und testen und keine halben Sachen behaupten.
- In [`docs/`](docs/) lagen kurze Notizen zu unserem Plan, der Hardware und den einzelnen Schritten, an denen sich der Agent orientieren konnte.
- Der Agent hat dann den Großteil vom C++-Code, die kleine Handy-Weboberfläche und die Python-Skripte in [`tools/`](tools/) geschrieben und beim Debuggen geholfen, während wir uns um Hardware, Löten, Audio-Aufnahmen am Kicker und das Modelltraining in Edge Impulse gekümmert haben.

## 6. TL;DR

- **Idee:** Nie wieder in der Pause beim Kickern den Spielstand vergessen.
- **Ergebnis:** Ein fertiger, akustischer Torzähler auf einem XIAO ESP32-S3 Sense mit Display, Handy-Weboberfläche, Start-Intro und Torjubel.
- **Was wir mitgenommen haben:** Sauberes Löten und Verkabeln spart später viel Frust, gute Trainingsdaten gegen Fehlalarme sind wichtiger als das komplizierteste Modell, und mit einem gut eingerichteten KI-Agenten kommt man bei einem Hackathon richtig weit.
