#include "console.h"
#include "battery.h"

void talkForMs(uint32_t ms);  // Groundwave.ino
#include "config.h"
#include "secure.h"
#include "settings.h"
#include "transport.h"
#include "web.h"

namespace {
String line;

void printStatus() {
  const PeerInfo& p = messengerPeer();
  Serial.printf("[STATUS] %s (addr %u) -> peer %u, net %u, %s, fw %s\n", settings.nodeName.c_str(),
                settings.nodeAddr, settings.peerAddr, settings.networkId, transportName(), FW_VERSION);
  Serial.printf("[STATUS] Wi-Fi \"%s\" ch %u, peer %s", settings.apSsid.c_str(), settings.channel,
                p.online() ? "ONLINE" : "offline");
  if (p.everHeard) Serial.printf(" (%s, %d dBm, %ld ms ago)", p.displayName().c_str(), p.rssi, (long)p.agoMs());
  Serial.printf(", pending %u, heap %u\n", (unsigned)messengerPendingCount(), ESP.getFreeHeap());
  Serial.printf("[STATUS] Link AES-256-GCM, key %s, boot #%lu, rejected frames %lu\n",
                secureUsingDefaultKey() ? "DEFAULT (change it!)" : "custom", (unsigned long)secureBootCounter(),
                (unsigned long)secureRejectedCount());
  float vb = batteryVolts();
  if (vb > 0) Serial.printf("[STATUS] Battery %.2f V (%d%%)\n", vb, batteryPercent());
  else Serial.println("[STATUS] Battery: not connected (USB power)");
}

void printHelp() {
  Serial.println(
      "Commands:\n"
      "  <text>        send a message\n"
      "  /status       show node and peer status\n"
      "  /typing       tell the other node you are typing\n"
      "  /seen         mark received messages as seen\n"
      "  /sos          send an emergency alert (same as holding the SOS button)\n"
      "  /at <cmd>     LoRa builds: send an AT command to the module, e.g. /at AT+BAND?\n"
      "  /name <name>  set this node's display name (restarts)\n"
      "  /key <secret> set the shared network key, same on both nodes (restarts)\n"
      "  /wifi <pass>  set the Wi-Fi hotspot password, 8-63 chars (restarts)\n"
      "  /talk <s>     record and send a voice message for <s> seconds (audio builds)\n"
      "  /audio on|off push-to-talk hardware fitted (restarts)\n"
      "  /preset <0-2> LoRa range: 0 long range, 1 balanced, 2 fast (SX1262, restarts)\n"
      "  /power <dBm>  LoRa transmit power 2-22 dBm (SX1262, restarts)\n"
      "  /reboot       restart\n"
      "  /factory      erase settings and restart");
}

void handle(String s) {
  s.trim();
  if (s.length() == 0) return;
  if (s[0] != '/') {
    String err;
    if (!messengerSend(s.substring(0, MAX_TEXT_BYTES), err)) Serial.printf("[TX] Not sent: %s\n", err.c_str());
    return;
  }
  if (s == "/help") printHelp();
  else if (s == "/status") printStatus();
  else if (s == "/typing") messengerSetTyping(true);
  else if (s == "/seen") messengerMarkSeen();
  else if (s == "/sos") messengerSendSos();
  else if (s.startsWith("/at ")) {
    if (!transportRawCommand(s.substring(4))) Serial.println("[CFG] /at only works in LoRa builds");
  }
  else if (s.startsWith("/talk")) {
    int secs = constrain(s.length() > 6 ? s.substring(6).toInt() : 3, 1, VOICE_MAX_MS / 1000);
    talkForMs((uint32_t)secs * 1000);
  } else if (s.startsWith("/audio ") || s.startsWith("/preset ") || s.startsWith("/power ")) {
    Settings n = settings;
    String arg = s.substring(s.indexOf(' ') + 1);
    if (s.startsWith("/audio ")) n.audio = arg == "on";
    else if (s.startsWith("/preset ")) n.loraPreset = (uint8_t)arg.toInt();
    else n.txPower = (int8_t)arg.toInt();
    String err;
    if (settingsSave(n, err)) {
      Serial.println("[CFG] Saved, restarting");
      webScheduleRestart(500);
    } else {
      Serial.printf("[CFG] %s\n", err.c_str());
    }
  }
  else if (s == "/reboot") webScheduleRestart(200);
  else if (s == "/factory") {
    settingsFactoryReset();
    Serial.println("[CFG] Factory reset");
    webScheduleRestart(200);
  } else if (s.startsWith("/key ")) {
    Settings n = settings;
    n.netKey = s.substring(5);
    n.netKey.trim();
    String err;
    if (settingsSave(n, err)) {
      Serial.println("[CFG] Network key saved, restarting");
      webScheduleRestart(200);
    } else {
      Serial.printf("[CFG] %s\n", err.c_str());
    }
  } else if (s.startsWith("/wifi ")) {
    Settings n = settings;
    n.apPass = s.substring(6);
    n.apPass.trim();
    String err;
    if (n.apPass.length() > 0 && settingsSave(n, err)) {
      Serial.println("[CFG] Wi-Fi password saved, restarting");
      webScheduleRestart(200);
    } else {
      Serial.printf("[CFG] %s\n", err.length() ? err.c_str() : "Password must be 8-63 characters");
    }
  } else if (s.startsWith("/name ")) {
    Settings n = settings;
    n.nodeName = s.substring(6);
    n.nodeName.trim();
    String err;
    if (settingsSave(n, err)) webScheduleRestart(200);
    else Serial.printf("[CFG] %s\n", err.c_str());
  } else {
    Serial.println("Unknown command, try /help");
  }
}
}  // namespace

void consoleBegin() { Serial.println("[USB] Type a message and press Enter to send. /help for commands."); }

void consoleLoop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      handle(line);
      line = "";
    } else if (line.length() < 300) {
      line += c;
    }
  }
}

void consoleOnMessage(const ChatMessage& m) {
  if (!m.outgoing) {
    if (m.isVoice())
      Serial.printf("[RX] %s: voice message, %.1f s  (%d dBm)\n", messengerPeer().displayName().c_str(),
                    m.voiceMs() / 1000.0, m.rssi);
    else
      Serial.printf("[RX] %s: %s  (%d dBm)\n", messengerPeer().displayName().c_str(), m.text.c_str(), m.rssi);
    return;
  }
  static const char* names[] = {"queued", "sending", "delivered", "FAILED", "?", "seen"};
  if (m.state == MsgState::Sending) return;  // too chatty
  if (m.state == MsgState::Delivered) {      // radio round trip of the attempt that got through
    Serial.printf("[TX] #%lu delivered (%lu us, try %u)\n", (unsigned long)m.id,
                  (unsigned long)(micros() - m.lastTryUs), m.attempts);
    return;
  }
  Serial.printf("[TX] #%lu %s\n", (unsigned long)m.id, names[(int)m.state]);
}

void consoleOnPeer() {
  static int lastOnline = -1;  // only report changes, not name updates
  static int lastTyping = 0;
  const PeerInfo& p = messengerPeer();
  if ((int)p.typing() != lastTyping) {
    lastTyping = p.typing();
    Serial.printf("[PEER] %s %s\n", p.displayName().c_str(), lastTyping ? "is typing..." : "stopped typing");
  }
  if ((int)p.online() == lastOnline) return;
  lastOnline = p.online();
  Serial.printf("[PEER] %s is %s\n", p.displayName().c_str(), p.online() ? "ONLINE" : "OFFLINE");
}
