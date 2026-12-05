#pragma once

#include <stdint.h>

/**
 * @brief Initializes the Joy-IT RB-TFT1.8 (ST7735R) over the shared 4-wire hardware SPI bus.
 */
void displayInit();

/**
 * @brief Renders the M1 hardware bringup test screen (160x128 landscape).
 * @param wm8960Found True if WM8960 responded at WM8960_I2C_ADDR (0x1A).
 * @param sdOk        True if onboard microSD mounted and passed R/W self-test.
 * @param sdSizeMb    microSD capacity in MB (0 if unavailable).
 * @param speakerDb   Current speaker volume in dB.
 */
void displayShowM1Test(bool wm8960Found, bool sdOk, uint64_t sdSizeMb, float speakerDb);

/**
 * @brief Displays the 160x128 RGB565 boot banner (or a clean fallback screen if nullptr).
 */
void displayShowBootBanner(const uint16_t* rgb565_160x128);

/**
 * @brief Renders the M5 live scoreboard screen (160x128 landscape).
 */
void displayShowScoreboard(uint16_t scoreT1,
                           uint16_t scoreT2,
                           const char* stateLabel,
                           const char* eventText,
                           bool isGoalHighlight);

/**
 * @brief Renders the M2/M3 dataset recorder status screen (160x128 landscape).
 */
void displayShowRecorderStatus(const char* activeClass,
                               const char* channelTag,
                               bool autoTrigger,
                               bool isRecording,
                               uint32_t nGoal,
                               uint32_t nPost,
                               uint32_t nPlay,
                               uint32_t nSil,
                               float rmsT1,
                               float rmsT2);
