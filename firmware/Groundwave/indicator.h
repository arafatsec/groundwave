// Status signalling: one addressable RGB LED (WS2812) + a passive piezo buzzer.
// The rest of the firmware reports *events*; each event has its own light and
// tone pattern, played without blocking. Both parts are optional.
#pragma once
#include <Arduino.h>

enum class Signal : uint8_t {
  Boot,          // node started
  MessageIn,     // chat message received
  Delivered,     // our message confirmed by the peer
  Failed,        // our message gave up
  LinkTestOk,    // link-test reply received
  LinkTestLost,  // link-test reply missing
  SosSent,       // SOS button press transmitted
  SosIn,         // SOS received from the peer: alarm
  FactoryReset,  // settings erased
};

void indicatorBegin();
void indicatorSignal(Signal s);
void indicatorLoop();
