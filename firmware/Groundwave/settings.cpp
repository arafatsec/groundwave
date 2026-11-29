#include "settings.h"
#include <Preferences.h>
#include "config.h"

Settings settings;
static Preferences prefs;
static const char* kNs = "gw";
static const char* kLegacyNs = "om";  // pre-2.3 "Offline Messenger" builds

Settings settingsDefaults() {
  Settings s;
  s.nodeAddr = DEFAULT_NODE_ADDR;
  s.peerAddr = DEFAULT_PEER_ADDR;
  s.nodeName = "Node " + String(s.nodeAddr);
  s.networkId = DEFAULT_NETWORK_ID;
  s.channel = DEFAULT_CHANNEL;
  s.apSsid = String(PRODUCT_NAME) + "-" + String(s.nodeAddr);
  s.apPass = DEFAULT_AP_PASS;
  s.sound = DEFAULT_SOUND;
  s.loraPreset = 1;
  s.txPower = LORA_TX_DBM;
  s.audio = false;
  s.netKey = DEFAULT_NET_KEY;
  return s;
}

// Copy settings saved by an older build (namespace "om") so a firmware
// update keeps the user's names and Wi-Fi password.
static void migrateLegacy() {
  prefs.begin(kNs, true);
  bool haveNew = prefs.isKey("addr");
  prefs.end();
  if (haveNew) return;

  Preferences old;
  if (!old.begin(kLegacyNs, true)) return;
  if (!old.isKey("addr")) {
    old.end();
    return;
  }
  prefs.begin(kNs, false);
  prefs.putUChar("addr", old.getUChar("addr", DEFAULT_NODE_ADDR));
  prefs.putUChar("peer", old.getUChar("peer", DEFAULT_PEER_ADDR));
  prefs.putUChar("net", old.getUChar("net", DEFAULT_NETWORK_ID));
  prefs.putUChar("ch", old.getUChar("ch", DEFAULT_CHANNEL));
  // Old factory defaults ("OfflineMessenger-N" / "messenger") are replaced by the
  // new Groundwave ones; only values the user customised are carried over.
  String oldSsid = old.getString("ssid", "");
  String oldPass = old.getString("pass", "messenger");
  if (oldSsid.length() && !oldSsid.startsWith("OfflineMessenger-")) prefs.putString("ssid", oldSsid);
  if (old.isKey("pass") && oldPass != "messenger") prefs.putString("pass", oldPass);
  String oldName = old.getString("name", "");
  if (oldName.length()) prefs.putString("name", oldName);
  prefs.putBool("sound", old.getBool("sound", DEFAULT_SOUND));
  prefs.end();
  old.end();
  Serial.println("[CFG] Migrated settings from previous firmware");
}

void settingsLoad() {
  migrateLegacy();
  Settings d = settingsDefaults();
  prefs.begin(kNs, true);
  settings.nodeName  = prefs.getString("name", d.nodeName);
  settings.nodeAddr  = prefs.getUChar("addr", d.nodeAddr);
  settings.peerAddr  = prefs.getUChar("peer", d.peerAddr);
  settings.networkId = prefs.getUChar("net", d.networkId);
  settings.channel   = prefs.getUChar("ch", d.channel);
  settings.apSsid    = prefs.getString("ssid", d.apSsid);
  settings.apPass    = prefs.getString("pass", d.apPass);
  settings.sound     = prefs.getBool("sound", d.sound);
  settings.loraPreset = prefs.getUChar("preset", d.loraPreset);
  settings.txPower   = prefs.getChar("txdbm", d.txPower);
  settings.audio     = prefs.getBool("audio", d.audio);
  settings.netKey    = prefs.getString("key", d.netKey);
  prefs.end();

  String err;
  if (!settingsValidate(settings, err)) {
    Serial.printf("[CFG] Stored settings invalid (%s), using defaults\n", err.c_str());
    settings = d;
  }
}

bool settingsValidate(const Settings& s, String& error) {
  if (s.nodeName.length() == 0 || s.nodeName.length() > MAX_NAME_LEN) {
    error = "Name must be 1-" + String(MAX_NAME_LEN) + " characters";
    return false;
  }
  if (s.nodeAddr < 1 || s.nodeAddr > 254 || s.peerAddr < 1 || s.peerAddr > 254) {
    error = "Addresses must be 1-254";
    return false;
  }
  if (s.nodeAddr == s.peerAddr) {
    error = "This node and the other node need different addresses";
    return false;
  }
#if TRANSPORT == TRANSPORT_LORA
  if (!((s.networkId >= 3 && s.networkId <= 15) || s.networkId == 18)) {
    error = "LoRa network ID must be 3-15 or 18";
    return false;
  }
#else
  if (s.loraPreset >= kLoraPresetCount) {
    error = "Unknown range preset";
    return false;
  }
  if (s.txPower < 2 || s.txPower > LORA_MAX_DBM) {
    error = "Transmit power must be 2-22 dBm";
    return false;
  }
  if (s.networkId < 1) {
    error = "Network ID must be 1-255";
    return false;
  }
#endif
  if (s.netKey.length() < MIN_KEY_LEN || s.netKey.length() > MAX_KEY_LEN) {
    error = "Network key must be " + String(MIN_KEY_LEN) + "-" + String(MAX_KEY_LEN) + " characters";
    return false;
  }
  if (s.channel < 1 || s.channel > 13) {
    error = "Channel must be 1-13";
    return false;
  }
  if (s.apSsid.length() == 0 || s.apSsid.length() > 32) {
    error = "Wi-Fi name must be 1-32 characters";
    return false;
  }
  if (s.apPass.length() != 0 && (s.apPass.length() < 8 || s.apPass.length() > 63)) {
    error = "Wi-Fi password must be 8-63 characters (or empty for an open network)";
    return false;
  }
  return true;
}

bool settingsSave(const Settings& s, String& error) {
  if (!settingsValidate(s, error)) return false;
  bool loraChanged = s.nodeAddr != settings.nodeAddr || s.networkId != settings.networkId;
  prefs.begin(kNs, false);
  prefs.putString("name", s.nodeName);
  prefs.putUChar("addr", s.nodeAddr);
  prefs.putUChar("peer", s.peerAddr);
  prefs.putUChar("net", s.networkId);
  prefs.putUChar("ch", s.channel);
  prefs.putString("ssid", s.apSsid);
  prefs.putString("pass", s.apPass);
  prefs.putBool("sound", s.sound);
  prefs.putUChar("preset", s.loraPreset);
  prefs.putChar("txdbm", s.txPower);
  prefs.putBool("audio", s.audio);
  prefs.putString("key", s.netKey);
  if (loraChanged) prefs.putBool("loraDirty", true);
  prefs.end();
  settings = s;
  return true;
}

void settingsFactoryReset() {
  prefs.begin(kNs, false);
  prefs.clear();
  prefs.end();
  settings = settingsDefaults();
}

bool settingsLoraNeedsApply() {
  prefs.begin(kNs, true);
  bool dirty = prefs.getBool("loraDirty", true);  // true on first boot
  prefs.end();
  return dirty;
}

void settingsLoraApplied() {
  prefs.begin(kNs, false);
  prefs.putBool("loraDirty", false);
  prefs.end();
}
