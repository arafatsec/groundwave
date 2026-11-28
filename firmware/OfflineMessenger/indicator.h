// Optional status LED (common-anode RGB) and active buzzer. Non-blocking.
#pragma once
#include <Arduino.h>

enum class LedColor : uint8_t { Off, Red, Green, Blue };

void indicatorBegin();
void indicatorFlash(LedColor color, uint32_t durationMs, bool buzz);
void indicatorLoop();
