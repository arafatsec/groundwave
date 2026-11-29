// Radio abstraction. Transports carry opaque, already-encrypted frames
// (see secure.h). Exactly one implementation is compiled, selected by
// TRANSPORT in config.h: transport_espnow.cpp, transport_sx1262.cpp or the
// legacy transport_lora.cpp (RYLR998).
#pragma once
#include <Arduino.h>

using TransportRxHandler = void (*)(const uint8_t* frame, size_t len, int rssi, int snr);

bool        transportBegin(TransportRxHandler onReceive);
void        transportPoll();                                         // call from loop()
bool        transportSend(const uint8_t* frame, size_t len, uint8_t to);  // fire-and-forget
bool        transportRawCommand(const String& cmd);  // LoRa: send an AT command; false if unsupported
const char* transportName();
uint32_t    transportFrequencyHz();
uint32_t    transportAirtimeMs(size_t len);  // time on air for a frame (0 = negligible)
bool        transportBusy();                 // a frame is on air or queued
