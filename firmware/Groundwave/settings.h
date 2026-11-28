// Runtime settings stored in NVS flash (survive reboots and firmware updates).
#pragma once
#include <Arduino.h>

struct Settings {
  String  nodeName;
  uint8_t nodeAddr;
  uint8_t peerAddr;
  uint8_t networkId;
  uint8_t channel;
  String  apSsid;
  String  apPass;
  bool    sound;
  String  netKey;   // shared radio secret, must match on both nodes
};

extern Settings settings;

void settingsLoad();
Settings settingsDefaults();
bool settingsValidate(const Settings& s, String& error);
bool settingsSave(const Settings& s, String& error);
void settingsFactoryReset();

// LoRa modules keep address/network in their own flash; this flag tells the
// LoRa transport to re-send the AT configuration after settings change.
bool settingsLoraNeedsApply();
void settingsLoraApplied();
