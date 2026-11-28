// 1.54" e-paper status display (200 x 200, SSD1681) on SPI.
// Shows a Wi-Fi QR code (scan to join), link status, battery, unread count
// and the last message; switches to a full-screen alert on an incoming SOS.
// Rendering runs in its own FreeRTOS task: a refresh blocks for 0.3-2 s and
// must never stall the radio loop.
#pragma once
#include <Arduino.h>

struct DisplayState {
  char nodeName[25];
  char peerName[25];
  bool peerOnline;
  int8_t peerRssi;
  int8_t battPct;          // -1 = no battery
  char ssid[33];
  char pass[64];
  char transport[8];
  char lastFrom[25];
  char lastText[96];
  uint8_t unread;
  bool sos;                // unread emergency alert
};

void displayBegin();
void displayUpdate(const DisplayState& s);   // cheap; redraws only if something changed
