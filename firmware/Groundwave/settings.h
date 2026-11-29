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
  uint8_t loraPreset; // SX1262: 0 = long range, 1 = balanced, 2 = fast (both nodes must match)
  int8_t  txPower;    // SX1262 transmit power, dBm
  bool    audio;      // push-to-talk hardware fitted (mic, amplifier, TALK button)
};

// SX1262 range presets: speed versus distance. Both nodes must use the same one.
struct LoraPreset {
  const char* name;
  float bwKhz;
  uint8_t sf;
};
constexpr LoraPreset kLoraPresets[] = {
    {"long range", 125.0f, 11},  // text and SOS reach furthest; voice messages are slow
    {"balanced", 125.0f, 9},     // voice messages in a few seconds
    {"fast", 250.0f, 7},         // live push-to-talk, shorter range
};
constexpr uint8_t kLoraPresetCount = 3;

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
