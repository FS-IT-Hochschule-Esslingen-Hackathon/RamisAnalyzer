#include <Arduino.h>
#include "config.h"

namespace {

constexpr uint32_t LED_BLINK_INTERVAL_MS = 500;
constexpr uint32_t HEARTBEAT_INTERVAL_MS = 2000;

uint32_t lastBlinkMs = 0;
uint32_t lastHeartbeatMs = 0;
bool ledOn = false;

void printBoardDiagnostics() {
    Serial.println();
    Serial.println("=== Tischkicker Tor-Analysator: M0 Basis-Test ===");
    Serial.printf("Chip: %s (Rev %d), CPU: %lu MHz, Flash: %lu Bytes\n",
                  ESP.getChipModel(),
                  ESP.getChipRevision(),
                  static_cast<unsigned long>(ESP.getCpuFreqMHz()),
                  static_cast<unsigned long>(ESP.getFlashChipSize()));
    Serial.printf("PSRAM found: %s\n", psramFound() ? "YES" : "NO");
    Serial.printf("PSRAM: %lu Bytes\n", static_cast<unsigned long>(ESP.getPsramSize()));
    Serial.printf("Free PSRAM: %lu Bytes\n", static_cast<unsigned long>(ESP.getFreePsram()));
    Serial.printf("Free Heap: %lu Bytes\n", static_cast<unsigned long>(ESP.getFreeHeap()));
}

}  // namespace

void setup() {
    pinMode(PIN_STATUS_LED, OUTPUT);
    digitalWrite(PIN_STATUS_LED, HIGH);  // LED_BUILTIN ist active-LOW -> initial AUS

    Serial.begin(SERIAL_BAUD_RATE);
    const uint32_t serialStartMs = millis();
    while (!Serial && (millis() - serialStartMs < 3000)) {
        delay(10);
    }

    printBoardDiagnostics();
}

void loop() {
    const uint32_t now = millis();

    if (now - lastBlinkMs >= LED_BLINK_INTERVAL_MS) {
        lastBlinkMs = now;
        ledOn = !ledOn;
        digitalWrite(PIN_STATUS_LED, ledOn ? LOW : HIGH);
    }

    if (now - lastHeartbeatMs >= HEARTBEAT_INTERVAL_MS) {
        lastHeartbeatMs = now;
        Serial.printf("[M0] uptime=%lu ms | PSRAM: %lu Bytes | Free PSRAM: %lu Bytes | Free Heap: %lu Bytes\n",
                      static_cast<unsigned long>(now),
                      static_cast<unsigned long>(ESP.getPsramSize()),
                      static_cast<unsigned long>(ESP.getFreePsram()),
                      static_cast<unsigned long>(ESP.getFreeHeap()));
    }
}
