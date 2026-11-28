// Radio abstraction. Exactly one implementation is compiled, selected by
// TRANSPORT in config.h: transport_espnow.cpp or transport_lora.cpp.
#pragma once
#include <Arduino.h>
#include "protocol.h"

using TransportRxHandler = void (*)(const om::Packet& pkt, int rssi, int snr);

bool        transportBegin(TransportRxHandler onReceive);
void        transportPoll();                       // call from loop()
bool        transportSend(const om::Packet& pkt);  // fire-and-forget
const char* transportName();
uint32_t    transportFrequencyHz();
