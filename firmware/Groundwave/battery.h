// Battery monitor: 1-cell Li-ion through the carrier PCB's 100k/100k divider on GPIO35.
#pragma once
#include <Arduino.h>

void  batteryBegin();
float batteryVolts();     // averaged, 0 if no battery is connected
int   batteryPercent();   // 0..100, or -1 if no battery is connected
