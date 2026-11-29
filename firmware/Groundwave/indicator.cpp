#include "indicator.h"
#include "audio.h"
#include "config.h"
#include "settings.h"

namespace {

// One step of a pattern: LED colour, buzzer pitch (0 = silent) and duration.
struct Step {
  uint8_t r, g, b;
  uint16_t hz;
  uint16_t ms;
};

constexpr uint8_t kMaxSteps = 8;
constexpr uint8_t kDim = 40;  // LED brightness out of 255: visible, not blinding at night

struct Pattern {
  Step steps[kMaxSteps];
  uint8_t count;
};

// Patterns are designed to be told apart by ear alone:
// rising = good news, falling = failure, repeating high-low = alarm.
const Pattern kPatterns[] = {
    /* Boot         */ {{{0, 0, kDim, 880, 90}, {0, 0, 0, 0, 60}, {0, 0, kDim, 1320, 90}}, 3},
    /* MessageIn    */ {{{0, kDim, 0, 1568, 70}, {0, 0, 0, 0, 50}, {0, kDim, 0, 2093, 110}, {0, kDim, 0, 0, 400}}, 4},
    /* Delivered    */ {{{0, kDim, kDim, 0, 180}}, 1},
    /* Failed       */ {{{kDim, 0, 0, 784, 140}, {kDim, 0, 0, 523, 220}}, 2},
    /* LinkTestOk   */ {{{0, kDim, 0, 0, 60}}, 1},
    /* LinkTestLost */ {{{kDim, 0, 0, 0, 120}}, 1},
    /* SosSent      */ {{{kDim, 0, 0, 1760, 120}, {0, 0, 0, 0, 80}, {kDim, 0, 0, 1760, 120}, {0, 0, 0, 0, 80}, {kDim, 0, 0, 1760, 120}}, 5},
    /* SosIn        */ {{{kDim, 0, 0, 2000, 180}, {kDim, kDim / 2, 0, 1400, 180}, {kDim, 0, 0, 2000, 180}, {kDim, kDim / 2, 0, 1400, 180},
                         {kDim, 0, 0, 2000, 180}, {kDim, kDim / 2, 0, 1400, 180}, {kDim, 0, 0, 0, 800}}, 7},
    /* FactoryReset */ {{{kDim, 0, kDim, 1047, 150}, {kDim, 0, kDim, 784, 150}, {kDim, 0, kDim, 523, 300}}, 3},
};

const Pattern* current = nullptr;
uint8_t stepIndex = 0;
uint32_t stepStartedAt = 0;
uint8_t currentPriority = 0;

uint8_t priorityOf(Signal s) {
  switch (s) {
    case Signal::SosIn: return 3;
    case Signal::SosSent:
    case Signal::FactoryReset: return 2;
    case Signal::MessageIn:
    case Signal::Failed: return 1;
    default: return 0;
  }
}

void setLed(uint8_t r, uint8_t g, uint8_t b) {
#if HAS_STATUS_LED
  rgbLedWrite(PIN_STATUS_LED, r, g, b);
#endif
}

void startStep() {
  const Step& st = current->steps[stepIndex];
  setLed(st.r, st.g, st.b);
#if HAS_BUZZER
  if (st.hz && settings.sound) tone(PIN_BUZZER, st.hz, st.ms);
  else noTone(PIN_BUZZER);
#elif HAS_AUDIO
  if (st.hz && settings.sound) audioTone(st.hz, st.ms);  // the speaker replaces the buzzer
#endif
  stepStartedAt = millis();
}

}  // namespace

void indicatorBegin() {
#if HAS_BUZZER
  pinMode(PIN_BUZZER, OUTPUT);
#endif
  setLed(0, 0, 0);
  indicatorSignal(Signal::Boot);
}

void indicatorSignal(Signal s) {
  uint8_t prio = priorityOf(s);
  if (current && prio < currentPriority) return;  // never interrupt an alarm with a chirp
  current = &kPatterns[(int)s];
  currentPriority = prio;
  stepIndex = 0;
  startStep();
}

void indicatorLoop() {
  if (!current) return;
  if (millis() - stepStartedAt < current->steps[stepIndex].ms) return;
  if (++stepIndex >= current->count) {
    current = nullptr;
    currentPriority = 0;
    setLed(0, 0, 0);
    return;
  }
  startStep();
}
