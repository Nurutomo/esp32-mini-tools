#pragma once

#include <Arduino.h>
#include <stdint.h>
#include "navigation_state.h"

// LED control
void turnLedOn();
void turnLedOff();
void prepareForI2C();

// Display lifecycle & rendering (backed by DisplayHAL)
bool initDisplay(uint8_t sdaPin, uint8_t sclPin);
void renderBootAnimation(uint32_t elapsedMs);
bool isDisplayReady();
bool hasDisplayOutput();
uint8_t getDisplayAddress();

// Renders either Navigation HUD or Status Screen depending on active state
void updateDisplay(const char* statusText, const char* btMessage, uint32_t cycle);

// Direct render methods
void renderNavHud(const NavigationData& nav, bool speedFocused = false);
void renderStatusScreen(const char* statusText, const char* btMessage, int speed, uint32_t cycle);

// Mini game field (Dino Run / Flappy Bird)
void renderGameFrame(bool flappy, int16_t playerY, int16_t obstacleX,
                     int16_t secondaryObstacleX, int16_t obstacleY,
                     int16_t obstacleHeight, int16_t gapTop, int16_t secondaryGapTop,
                     bool birdObstacle, uint32_t score, bool gameOver);

// Backlight and invert effects
void flashBacklight();
void setDisplayInverted(bool invert);
