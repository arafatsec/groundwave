#include "indicator.h"
#include "config.h"
#include "settings.h"

namespace {
bool active = false;
uint32_t startedAt = 0;
uint32_t duration = 0;

void setColor(LedColor c) {
  // common anode: LOW = on
  digitalWrite(PIN_LED_R, c == LedColor::Red ? LOW : HIGH);
  digitalWrite(PIN_LED_G, c == LedColor::Green ? LOW : HIGH);
  digitalWrite(PIN_LED_B, c == LedColor::Blue ? LOW : HIGH);
}
}  // namespace

void indicatorBegin() {
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  for (int i = 0; i < 2; i++) {  // boot blink
    setColor(LedColor::Blue);
    delay(120);
    setColor(LedColor::Off);
    delay(100);
  }
}

void indicatorFlash(LedColor color, uint32_t durationMs, bool buzz) {
  setColor(color);
  digitalWrite(PIN_BUZZER, (buzz && settings.sound) ? HIGH : LOW);
  active = true;
  startedAt = millis();
  duration = durationMs;
}

void indicatorLoop() {
  if (active && millis() - startedAt >= duration) {
    setColor(LedColor::Off);
    digitalWrite(PIN_BUZZER, LOW);
    active = false;
  }
}
