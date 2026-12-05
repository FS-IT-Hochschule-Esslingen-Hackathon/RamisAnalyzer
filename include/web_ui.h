#pragma once

#include <Arduino.h>
#include <functional>
#include <stdint.h>

struct WebUiState {
    bool sdOk = false;
    uint64_t sdSizeMb = 0;
    bool wm8960Found = false;
    bool audioReady = false;
    float speakerDb = -3.0f;
    float t1GainDb = 0.0f;
    float micGainDb = -6.0f;
    float rmsT1 = 0.0f;
    float rmsT2 = 0.0f;
    bool isRecording = false;

    uint32_t clipsGoal = 0;
    uint32_t clipsPostHit = 0;
    uint32_t clipsPlayNoise = 0;
    uint32_t clipsSilence = 0;

    String selectedClass = "goal";
    String selectedChannel = "both";
    String appMode = "match";
    String matchState = "READY";
    String lastEvent = "Bereit.";
    uint32_t lastInferMs = 0;
    bool autoTrigger = false;

    uint16_t scoreT1 = 0;
    uint16_t scoreT2 = 0;

    String lastMessage = "Bereit.";
};

struct WebUiCallbacks {
    std::function<String()> onSdTest;
    std::function<String()> onI2cScan;
    std::function<String()> onDisplayRefresh;
    std::function<String()> onPlayTone;
    std::function<String(float deltaDb)> onAdjustVolume;
    std::function<String(float deltaDb)> onAdjustT1Gain;
    std::function<String(float deltaDb)> onAdjustMicGain;
    std::function<String(const String& label, const String& channel)> onRecordClip;
    std::function<String(const String& path)> onDeleteFile;
    std::function<void(bool enabled)> onAutoTriggerChanged;
    std::function<String()> onScoreUndo;
    std::function<String()> onScoreReset;
    std::function<String(int team)> onManualGoal;
    std::function<String()> onPlayJubel;
    std::function<String(const String& mode)> onSetMode;
    std::function<void(WebUiState* out)> onRefreshState;
};

/**
 * @brief Starts the Wi-Fi SoftAP, captive-portal DNS server, and HTTP web UI.
 */
bool webUiInit(const WebUiCallbacks& callbacks);

/**
 * @brief Handles incoming DNS and HTTP client requests. Call regularly from loop().
 */
void webUiLoop();

/**
 * @brief Returns the SoftAP IP address string (e.g. "192.168.4.1").
 */
String webUiGetIp();
