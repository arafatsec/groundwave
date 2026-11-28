// Groundwave: text chat between two ESP32 nodes with no internet.
//
// Each phone joins its own node's Wi-Fi and opens http://192.168.4.1; the
// nodes relay messages to each other over ESP-NOW (built-in radio) or a
// REYAX RYLR998 LoRa module (select TRANSPORT in config.h / platformio.ini).
//
// Module map:
//   config.h            compile-time defaults, pins, timing
//   settings.*          runtime settings in NVS (edited from the web UI)
//   protocol.h          over-the-air frame format + anti-replay (unit-tested)
//   frame_crypto.h      AES-256-GCM frame sealing (unit-tested)
//   secure.*            key derivation, boot counters, frame verification
//   transport_*.cpp     radio drivers (ESP-NOW / LoRa)
//   messenger.*         outbox, ACKs, store-and-forward, history, range test
//   web.*               Wi-Fi AP, captive DNS, HTTP + WebSocket API
//   console.*           USB serial chat and commands
//   indicator.*         status signals: WS2812 LED + passive buzzer patterns
//   display.*           1.54" e-paper: Wi-Fi QR, link, battery, last message, SOS
//   battery.*           cell voltage on GPIO35

#include "battery.h"
#include "config.h"
#include "console.h"
#include "display.h"
#include "indicator.h"
#include "messenger.h"
#include "secure.h"
#include "settings.h"
#include "transport.h"
#include "web.h"

static uint32_t bootBtnDownAt = 0;
static uint32_t sosBtnDownAt = 0;
static bool sosFired = false;

// e-paper bookkeeping: unread incoming messages and the newest one
static uint32_t lastIncomingId = 0;
static uint8_t unread = 0;
static bool sosAlert = false;
static uint32_t sosAt = 0;
static String lastText;

static void onMessage(const ChatMessage& m) {
  webOnMessage(m);
  consoleOnMessage(m);
  if (!m.outgoing && m.id > lastIncomingId) {   // a new incoming message (not a state update)
    lastIncomingId = m.id;
    lastText = m.text;
    if (unread < 255) unread++;
    if (m.text.startsWith(kSosMarker)) {
      sosAlert = true;
      sosAt = millis();
    }
  }
}

// Feed the e-paper task a snapshot; it only redraws when something changed.
static void serviceDisplay() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  if (webClientCount() > 0) unread = 0;   // a phone has the chat open
  if (sosAlert && (unread == 0 || millis() - sosAt > 10UL * 60 * 1000)) sosAlert = false;

  DisplayState s = {};
  const PeerInfo& p = messengerPeer();
  strlcpy(s.nodeName, settings.nodeName.c_str(), sizeof(s.nodeName));
  strlcpy(s.peerName, p.displayName().c_str(), sizeof(s.peerName));
  s.peerOnline = p.online();
  s.peerRssi = p.online() ? (int8_t)constrain(p.rssi / 5 * 5, -127, 0) : 0;   // 5 dB steps: fewer redraws
  int b = batteryPercent();
  s.battPct = b < 0 ? -1 : (int8_t)(b / 5 * 5);
  strlcpy(s.ssid, settings.apSsid.c_str(), sizeof(s.ssid));
  strlcpy(s.pass, settings.apPass.c_str(), sizeof(s.pass));
  strlcpy(s.transport, transportName(), sizeof(s.transport));
  if (lastText.length()) {
    strlcpy(s.lastFrom, p.displayName().c_str(), sizeof(s.lastFrom));
    strlcpy(s.lastText, lastText.c_str(), sizeof(s.lastText));
  }
  s.unread = unread;
  s.sos = sosAlert;
  displayUpdate(s);
}

static void onPeer() {
  webOnPeer();
  consoleOnPeer();
}

// Hold the BOOT button for 5 s while running to erase settings.
static void serviceBootButton() {
  if (digitalRead(PIN_BOOT_BTN) == LOW) {
    if (!bootBtnDownAt) bootBtnDownAt = millis();
    if (millis() - bootBtnDownAt > 5000) {
      Serial.println("[CFG] BOOT held 5 s: factory reset");
      settingsFactoryReset();
      indicatorSignal(Signal::FactoryReset);
      webScheduleRestart(1000);
      bootBtnDownAt = 0;
    }
  } else {
    bootBtnDownAt = 0;
  }
}

// Hold the SOS button for SOS_HOLD_MS to send an emergency alert (once per press).
static void serviceSosButton() {
  if (digitalRead(PIN_SOS_BTN) == LOW) {
    if (!sosBtnDownAt) sosBtnDownAt = millis();
    if (!sosFired && millis() - sosBtnDownAt >= SOS_HOLD_MS) {
      sosFired = true;
      Serial.println("[SOS] Button held: sending emergency alert");
      messengerSendSos();
    }
  } else {
    sosBtnDownAt = 0;
    sosFired = false;
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n[BOOT] Groundwave v%s\n", FW_VERSION);
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  pinMode(PIN_SOS_BTN, INPUT_PULLUP);

  settingsLoad();
  Serial.printf("[BOOT] %s (addr %u) <-> addr %u, network %u\n", settings.nodeName.c_str(), settings.nodeAddr,
                settings.peerAddr, settings.networkId);

  indicatorBegin();
  batteryBegin();
  webBegin();  // Wi-Fi must be up before ESP-NOW starts

  secureBegin();  // derive the radio key before any frame is sent

  MessengerEvents ev;
  ev.onMessage = onMessage;
  ev.onPeer = onPeer;
  ev.onRange = webOnRange;
  ev.onCleared = webOnCleared;
  messengerBegin(ev);

  consoleBegin();
  displayBegin();   // own task; harmless with no panel attached
}

void loop() {
  messengerLoop();
  webLoop();
  consoleLoop();
  indicatorLoop();
  serviceBootButton();
  serviceSosButton();
  serviceDisplay();
}
