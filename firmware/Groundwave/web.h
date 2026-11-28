// Wi-Fi access point, captive DNS, HTTP server and the WebSocket JSON API
// (documented in docs/protocol.md).
#pragma once
#include "messenger.h"

void webBegin();
void webLoop();

// Messenger event fan-out
void webOnMessage(const ChatMessage& m);
void webOnPeer();
void webOnRange(RangeEvent ev, uint32_t seq, int rssi, int snr, uint32_t rttMs, int upRssi, int upSnr);
void webOnCleared();

void webScheduleRestart(uint32_t delayMs);
size_t webClientCount();   // phones with the chat open
