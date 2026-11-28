#include "battery.h"
#include "config.h"

namespace {
float smoothed = 0;
uint32_t lastSample = 0;

float sampleVolts() {
#if HAS_BATTERY_SENSE
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_VBAT_SENSE);
  return (mv / 16.0f) * VBAT_DIVIDER / 1000.0f;
#else
  return 0;
#endif
}
}  // namespace

void batteryBegin() {
#if HAS_BATTERY_SENSE
  analogSetPinAttenuation(PIN_VBAT_SENSE, ADC_11db);   // full 0-3.1 V input range
  smoothed = sampleVolts();
#endif
}

float batteryVolts() {
  if (millis() - lastSample > 2000) {   // sample every 2 s, smooth out transmit dips
    lastSample = millis();
    float v = sampleVolts();
    smoothed = smoothed * 0.8f + v * 0.2f;
  }
  return smoothed < 2.5f ? 0 : smoothed;   // below 2.5 V: nothing connected
}

int batteryPercent() {
  float v = batteryVolts();
  if (v <= 0) return -1;
  // simple Li-ion approximation: 3.30 V empty, 4.15 V full
  int pct = (int)((v - 3.30f) / (4.15f - 3.30f) * 100.0f + 0.5f);
  return constrain(pct, 0, 100);
}
