#include "web.h"
#include <memory>
#include "audio.h"
#include "protocol.h"
extern "C" {
#include <codec2.h>
}
#include "battery.h"
#include <ArduinoJson.h>
#include <AsyncTCP.h>
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <vector>
#include "config.h"
#include "secure.h"
#include "settings.h"
#include "transport.h"
#include "web_ui.h"

namespace {

AsyncWebServer server(80);
AsyncWebSocket ws("/ws");
DNSServer dns;

// WebSocket callbacks run in the AsyncTCP task. They only enqueue; all work
// happens in webLoop() on the loop task, so the messenger never sees two
// threads at once.
struct Command {
  uint32_t client;
  bool connected;   // true = "client just connected", json empty
  String json;
};
std::vector<Command> inbox;
SemaphoreHandle_t inboxLock = nullptr;

uint32_t lastStatusAt = 0;
uint32_t restartAt = 0;
bool haveRef = false;
uint32_t currentRef = 0;  // client correlation id; uint32 so it round-trips exactly (doubles lose digits)

const char* stateName(MsgState s) {
  switch (s) {
    case MsgState::Queued: return "queued";
    case MsgState::Sending: return "sending";
    case MsgState::Delivered: return "delivered";
    case MsgState::Failed: return "failed";
    case MsgState::Received: return "received";
    case MsgState::Seen: return "seen";
  }
  return "?";
}

// Streams a stored Codec2 clip as WAV, decoding frame by frame as the browser reads.
struct VoiceStream {
  uint8_t clip[gw::kVoiceMaxBytes];
  size_t len = 0;
  uint8_t mode = 0;
  size_t frames = 0;
  AudioDecoder dec;
  uint8_t header[44];
  int16_t pcm[320];
  size_t pcmFrame = SIZE_MAX;  // which frame `pcm` holds

  size_t fill(uint8_t* buf, size_t maxLen, size_t index) {
    size_t written = 0;
    while (written < maxLen) {
      size_t pos = index + written;
      if (pos < 44) {
        size_t n = min(maxLen - written, 44 - pos);
        memcpy(buf + written, header + pos, n);
        written += n;
        continue;
      }
      size_t pcmPos = pos - 44;
      size_t frameBytes = (size_t)dec.samples * 2;
      size_t f = pcmPos / frameBytes;
      if (f >= frames) break;
      if (f != pcmFrame) {
        codec2_decode_frame(f);
      }
      size_t off = pcmPos % frameBytes;
      size_t n = min(maxLen - written, frameBytes - off);
      memcpy(buf + written, (uint8_t*)pcm + off, n);
      written += n;
    }
    return written;
  }
  void codec2_decode_frame(size_t f);
};

void writeWavHeader(uint8_t* h, uint32_t pcmBytes) {
  auto u32 = [&](int at, uint32_t v) { gw::putU32(h + at, v); };
  auto u16 = [&](int at, uint16_t v) { h[at] = v & 0xFF; h[at + 1] = v >> 8; };
  memcpy(h, "RIFF", 4);
  u32(4, 36 + pcmBytes);
  memcpy(h + 8, "WAVEfmt ", 8);
  u32(16, 16);
  u16(20, 1);       // PCM
  u16(22, 1);       // mono
  u32(24, 8000);
  u32(28, 16000);   // byte rate
  u16(32, 2);
  u16(34, 16);
  memcpy(h + 36, "data", 4);
  u32(40, pcmBytes);
}

void fillMessage(JsonObject o, const ChatMessage& m) {
  o["id"] = m.id;
  o["out"] = m.outgoing;
  o["st"] = stateName(m.state);
  o["text"] = m.text;
  o["ts"] = messengerEpochMs(m);
  if (m.isVoice()) {
    JsonObject v = o.createNestedObject("voice");
    v["ms"] = m.voiceMs();
    uint8_t mode;
    uint8_t probe;
    v["av"] = messengerVoiceCopy(m.id, &probe, 1, mode) > 0;  // still stored on the node
  }
  if (!m.outgoing) {
    o["rssi"] = m.rssi;
    o["snr"] = m.snr;
  }
}

void sendTo(AsyncWebSocketClient* c, const JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  if (c) {
    if (c->status() == WS_CONNECTED) c->text(out);
  } else if (ws.count() > 0) {
    ws.textAll(out);
  }
}

void sendStatus(AsyncWebSocketClient* c) {
  StaticJsonDocument<512> d;
  const PeerInfo& p = messengerPeer();
  d["t"] = "status";
  JsonObject peer = d.createNestedObject("peer");
  peer["online"] = p.online();
  peer["name"] = p.displayName();
  peer["ago"] = p.agoMs();
  peer["typing"] = p.typing();
  if (p.everHeard) {
    peer["rssi"] = p.rssi;
    peer["snr"] = p.snr;
  }
  d["uptime"] = millis() / 1000;
  d["heap"] = ESP.getFreeHeap();
  d["pending"] = messengerPendingCount();
  d["rt"] = rangeTestActive();
  d["clients"] = ws.count();
  d["rejected"] = secureRejectedCount();
  float vb = batteryVolts();
  if (vb > 0) {
    d["batt_v"] = serialized(String(vb, 2));
    d["batt_pct"] = batteryPercent();
  }
  sendTo(c, d);
}

void sendInit(AsyncWebSocketClient* c) {
  StaticJsonDocument<512> d;
  d["t"] = "init";
  d["fw"] = FW_VERSION;
  d["transport"] = transportName();
  d["freq"] = transportFrequencyHz();
  d["maxText"] = MAX_TEXT_BYTES;
  JsonObject node = d.createNestedObject("node");
  node["name"] = settings.nodeName;
  node["addr"] = settings.nodeAddr;
  node["peer"] = settings.peerAddr;
  node["net"] = settings.networkId;
  node["ssid"] = settings.apSsid;
  JsonObject sec = d.createNestedObject("sec");
  sec["cipher"] = "AES-256-GCM";
  sec["defaultKey"] = secureUsingDefaultKey();
  sec["defaultPass"] = settings.apPass == DEFAULT_AP_PASS;
  sec["wifi"] = settings.apPass.length() ? "WPA2/WPA3" : "OPEN";
  sendTo(c, d);

  // history in chunks so we never overflow the client's send queue
  const size_t chunk = 10;
  size_t total = messengerHistoryCount();
  size_t i = 0;
  do {
    DynamicJsonDocument h(8192);
    h["t"] = "history";
    h["first"] = (i == 0);
    JsonArray arr = h.createNestedArray("msgs");
    for (size_t k = 0; k < chunk && i < total; k++, i++) fillMessage(arr.createNestedObject(), messengerHistoryAt(i));
    h["done"] = (i >= total);
    sendTo(c, h);
  } while (i < total);

  sendStatus(c);
}

void sendSettings(AsyncWebSocketClient* c) {
  StaticJsonDocument<512> d;
  d["t"] = "settings";
  d["name"] = settings.nodeName;
  d["addr"] = settings.nodeAddr;
  d["peer"] = settings.peerAddr;
  d["net"] = settings.networkId;
  d["ch"] = settings.channel;
  d["ssid"] = settings.apSsid;
  d["hasPass"] = settings.apPass.length() > 0;
  d["sound"] = settings.sound;
  d["customKey"] = !secureUsingDefaultKey();
  d["transport"] = transportName();
  sendTo(c, d);
}

void sendError(AsyncWebSocketClient* c, const String& msg, uint32_t ref = 0) {
  StaticJsonDocument<256> d;
  d["t"] = "error";
  d["msg"] = msg;
  if (ref) d["ref"] = ref;
  sendTo(c, d);
}

void handleCommand(const Command& cmd) {
  AsyncWebSocketClient* c = ws.client(cmd.client);
  if (!c) return;
  if (cmd.connected) {
    sendInit(c);
    return;
  }

  DynamicJsonDocument doc(1536);
  if (deserializeJson(doc, cmd.json)) return;
  const char* t = doc["t"] | "";

  if (!strcmp(t, "hello")) {
    messengerSetTime(doc["time"].as<double>());

  } else if (!strcmp(t, "send")) {
    String text = doc["text"] | "";
    text.trim();
    String err;
    currentRef = doc["ref"].as<uint32_t>();
    haveRef = true;
    uint32_t id = messengerSend(text, err);
    haveRef = false;
    if (!id) sendError(c, err, currentRef);

  } else if (!strcmp(t, "typing")) {
    messengerSetTyping(doc["on"] | true);

  } else if (!strcmp(t, "sos")) {
    messengerSendSos();

  } else if (!strcmp(t, "seen")) {
    messengerMarkSeen();

  } else if (!strcmp(t, "retry")) {
    messengerRetry(doc["id"].as<uint32_t>());

  } else if (!strcmp(t, "clear")) {
    messengerClearHistory();

  } else if (!strcmp(t, "rt_start")) {
    rangeTestStart(doc["interval"] | 1000);
    sendStatus(nullptr);

  } else if (!strcmp(t, "rt_stop")) {
    rangeTestStop();
    sendStatus(nullptr);

  } else if (!strcmp(t, "get_settings")) {
    sendSettings(c);

  } else if (!strcmp(t, "save_settings")) {
    Settings s = settings;
    if (doc.containsKey("name")) s.nodeName = String((const char*)(doc["name"] | ""));
    s.nodeName.trim();
    if (doc.containsKey("addr")) s.nodeAddr = doc["addr"].as<uint8_t>();
    if (doc.containsKey("peer")) s.peerAddr = doc["peer"].as<uint8_t>();
    if (doc.containsKey("net")) s.networkId = doc["net"].as<uint8_t>();
    if (doc.containsKey("ch")) s.channel = doc["ch"].as<uint8_t>();
    if (doc.containsKey("ssid")) s.apSsid = String((const char*)(doc["ssid"] | ""));
    if (doc.containsKey("sound")) s.sound = doc["sound"].as<bool>();
    if (doc["key"].is<const char*>() && strlen(doc["key"]) > 0) s.netKey = doc["key"].as<const char*>();
    if (doc["openNetwork"] | false) s.apPass = "";
    else if (doc["pass"].is<const char*>() && strlen(doc["pass"]) > 0) s.apPass = doc["pass"].as<const char*>();

    String err;
    if (!settingsSave(s, err)) {
      StaticJsonDocument<256> d;
      d["t"] = "settings_error";
      d["msg"] = err;
      sendTo(c, d);
      return;
    }
    StaticJsonDocument<192> d;
    d["t"] = "settings_saved";
    d["ssid"] = s.apSsid;
    sendTo(nullptr, d);
    Serial.println("[CFG] Settings saved, restarting");
    webScheduleRestart(1500);

  } else if (!strcmp(t, "reboot")) {
    webScheduleRestart(500);
  }
}

void onWsEvent(AsyncWebSocket*, AsyncWebSocketClient* client, AwsEventType type, void* arg,
               uint8_t* data, size_t len) {
  Command cmd{client->id(), false, String()};
  if (type == WS_EVT_CONNECT) {
    cmd.connected = true;
  } else if (type == WS_EVT_DATA) {
    AwsFrameInfo* info = (AwsFrameInfo*)arg;
    if (!(info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT)) return;
    if (len > 1500) return;
    cmd.json = String((const char*)data, len);
  } else {
    return;
  }
  if (xSemaphoreTake(inboxLock, pdMS_TO_TICKS(50)) == pdTRUE) {
    if (inbox.size() < 32) inbox.push_back(cmd);
    xSemaphoreGive(inboxLock);
  }
}

}  // namespace

void webBegin() {
  inboxLock = xSemaphoreCreateMutex();

  WiFi.mode(WIFI_AP);
  bool secured = settings.apPass.length() > 0;
  // WPA2/WPA3 transition mode: phones that support WPA3 use SAE, which keeps
  // recorded traffic private even from someone who knows the password.
  WiFi.softAP(settings.apSsid.c_str(), secured ? settings.apPass.c_str() : nullptr, settings.channel, 0, 4, false,
              secured ? WIFI_AUTH_WPA2_WPA3_PSK : WIFI_AUTH_OPEN);
  if (secured) {  // protected management frames: blocks forged deauth/disassoc
    wifi_config_t cfg;
    if (esp_wifi_get_config(WIFI_IF_AP, &cfg) == ESP_OK) {
      cfg.ap.pmf_cfg.capable = true;
      cfg.ap.pmf_cfg.required = false;  // stay compatible with older WPA2-only phones
      esp_wifi_set_config(WIFI_IF_AP, &cfg);
    }
  }
  delay(100);
  Serial.printf("[WIFI] \"%s\" (%s) channel %u -> http://%s\n", settings.apSsid.c_str(),
                secured ? "WPA2/WPA3+PMF" : "OPEN", settings.channel,
                WiFi.softAPIP().toString().c_str());

  dns.start(53, "*", WiFi.softAPIP());  // every hostname -> us, so phones pop up the chat

  ws.onEvent(onWsEvent);
  server.addHandler(&ws);
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    AsyncWebServerResponse* res = r->beginResponse(200, "text/html", INDEX_HTML);
    res->addHeader("Cache-Control", "no-cache");
    r->send(res);
  });
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(200, "text/css", STYLE_CSS); });
  server.on("/script.js", HTTP_GET, [](AsyncWebServerRequest* r) {
    r->send(200, "application/javascript", SCRIPT_JS);
  });
  // Voice messages as WAV (8 kHz, 16-bit mono), decoded on the node, so phones
  // can play them in the browser over plain HTTP.
  server.on("/voice", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!r->hasParam("id")) return r->send(400);
    uint32_t id = (uint32_t)strtoul(r->getParam("id")->value().c_str(), nullptr, 10);
    auto st = std::make_shared<VoiceStream>();
    st->len = messengerVoiceCopy(id, st->clip, sizeof(st->clip), st->mode);
    if (!st->len || !st->dec.open(st->mode)) return r->send(404, "text/plain", "Voice message no longer stored");
    st->frames = st->len / st->dec.bytes;
    uint32_t pcmBytes = st->frames * st->dec.samples * 2;
    writeWavHeader(st->header, pcmBytes);
    AsyncWebServerResponse* resp = r->beginResponse(
        "audio/wav", 44 + pcmBytes, [st](uint8_t* buf, size_t maxLen, size_t index) -> size_t {
          return st->fill(buf, maxLen, index);
        });
    resp->addHeader("Cache-Control", "no-store");
    r->send(resp);
  });
  server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest* r) { r->send(204); });
  server.onNotFound([](AsyncWebServerRequest* r) {
    r->redirect("http://" + WiFi.softAPIP().toString() + "/");
  });
  server.begin();
}

void webLoop() {
  dns.processNextRequest();

  std::vector<Command> work;
  if (xSemaphoreTake(inboxLock, 0) == pdTRUE) {
    work.swap(inbox);
    xSemaphoreGive(inboxLock);
  }
  for (const Command& c : work) handleCommand(c);

  if (millis() - lastStatusAt >= STATUS_INTERVAL_MS) {
    lastStatusAt = millis();
    if (ws.count() > 0) sendStatus(nullptr);
  }

  ws.cleanupClients();

  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
}

void webOnMessage(const ChatMessage& m) {
  DynamicJsonDocument d(1536);
  d["t"] = "msg";
  fillMessage(d.createNestedObject("m"), m);
  if (haveRef && m.outgoing && m.state == MsgState::Queued) d["ref"] = currentRef;
  sendTo(nullptr, d);
}

void webOnPeer() { sendStatus(nullptr); }

void webOnRange(RangeEvent ev, uint32_t seq, int rssi, int snr, uint32_t rttMs, int upRssi, int upSnr) {
  StaticJsonDocument<192> d;
  d["t"] = "rt";
  d["ev"] = ev == RangeEvent::Sent ? "sent" : ev == RangeEvent::Result ? "result" : "timeout";
  d["seq"] = seq;
  if (ev == RangeEvent::Result) {
    d["rssi"] = rssi;
    d["snr"] = snr;
    d["rtt"] = rttMs;
    d["up_rssi"] = upRssi;
    d["up_snr"] = upSnr;
  }
  sendTo(nullptr, d);
}

void webOnCleared() {
  StaticJsonDocument<32> d;
  d["t"] = "cleared";
  sendTo(nullptr, d);
}

void webScheduleRestart(uint32_t delayMs) { restartAt = millis() + delayMs; }

size_t webClientCount() { return ws.count(); }

// Codec2 decodes frames in order (it keeps state between frames), so a seek
// backwards restarts the decoder from the first frame.
void VoiceStream::codec2_decode_frame(size_t f) {
  if (pcmFrame == SIZE_MAX || f < pcmFrame) {
    dec.open(mode);
    pcmFrame = SIZE_MAX;
  }
  size_t from = pcmFrame == SIZE_MAX ? 0 : pcmFrame + 1;
  for (size_t i = from; i <= f; i++) codec2_decode(dec.c2, pcm, clip + i * dec.bytes);
  pcmFrame = f;
}
