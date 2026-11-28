#include "config.h"
#if TRANSPORT == TRANSPORT_LORA

#include "settings.h"
#include "transport.h"

// REYAX RYLR998 / RYLR498 over UART AT commands.
// The module handles addressing (AT+ADDRESS) and network filtering
// (AT+NETWORKID), so on air we only carry a compact ASCII frame:
//
//   <type digit><4 hex id><payload with '\n' escaped as 0x1E>
//
// The module accepts one AT+SEND at a time, so every command goes through a
// small queue and waits for +OK / +ERR before the next one.

namespace {

HardwareSerial& lora = Serial2;
TransportRxHandler handler = nullptr;

constexpr size_t kQueueSize = 10;
constexpr uint32_t kCmdTimeoutMs = 3000;
constexpr char kNewlineEscape = 0x1E;

String queue[kQueueSize];
size_t qHead = 0, qCount = 0;
bool busy = false;
uint32_t busySince = 0;
String line;

bool enqueue(const String& cmd) {
  if (qCount >= kQueueSize) return false;
  queue[(qHead + qCount) % kQueueSize] = cmd;
  qCount++;
  return true;
}

void pump() {
  if (busy && millis() - busySince > kCmdTimeoutMs) busy = false;  // module never answered
  if (busy || qCount == 0) return;
  String cmd = queue[qHead];
  qHead = (qHead + 1) % kQueueSize;
  qCount--;
  lora.print(cmd);
  lora.print("\r\n");
  busy = true;
  busySince = millis();
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// +RCV=<from>,<len>,<data>,<rssi>,<snr>   (data may contain commas)
void parseRcv(const String& s) {
  int c1 = s.indexOf(',');
  if (c1 < 0) return;
  int c2 = s.indexOf(',', c1 + 1);
  if (c2 < 0) return;
  int from = s.substring(0, c1).toInt();
  int len = s.substring(c1 + 1, c2).toInt();
  int start = c2 + 1;
  if (start + len > (int)s.length() || len < 5) return;
  String data = s.substring(start, start + len);
  String rest = s.substring(start + len);  // ",rssi,snr"
  int c3 = rest.indexOf(',', 1);
  if (c3 < 0) return;
  int rssi = rest.substring(1, c3).toInt();
  int snr = rest.substring(c3 + 1).toInt();

  uint8_t type = data[0] - '0';
  if (!om::isKnownType(type)) return;
  int id = 0;
  for (int i = 1; i <= 4; i++) {
    int v = hexVal(data[i]);
    if (v < 0) return;
    id = (id << 4) | v;
  }

  om::Packet p;
  p.type = (om::PacketType)type;
  p.netId = settings.networkId;  // module already filtered by network
  p.from = (uint8_t)from;
  p.to = settings.nodeAddr;
  p.id = (uint16_t)id;
  String payload = data.substring(5);
  payload.replace(String(kNewlineEscape), "\n");
  p.setPayload(payload.c_str(), payload.length());
  if (handler) handler(p, rssi, snr);
}

void handleLine(String l) {
  l.trim();
  if (l.length() == 0) return;
  if (l.startsWith("+RCV=")) {
    parseRcv(l.substring(5));
  } else if (l.startsWith("+OK") || l.startsWith("+ERR")) {
    if (l.startsWith("+ERR")) Serial.printf("[RADIO] LoRa module error %s\n", l.c_str());
    busy = false;
  } else if (l.startsWith("+READY")) {
    Serial.println("[RADIO] LoRa module ready");
  }
}

}  // namespace

bool transportBegin(TransportRxHandler onReceive) {
  handler = onReceive;
  lora.begin(LORA_BAUD, SERIAL_8N1, PIN_LORA_RX, PIN_LORA_TX);
  delay(100);
  if (settingsLoraNeedsApply()) {
    enqueue("AT+ADDRESS=" + String(settings.nodeAddr));
    enqueue("AT+NETWORKID=" + String(settings.networkId));
    enqueue("AT+BAND=" + String(LORA_BAND_HZ));
    settingsLoraApplied();
    Serial.println("[RADIO] LoRa module configured");
  }
  Serial.printf("[RADIO] LoRa RYLR998 on UART2 (RX %d, TX %d)\n", PIN_LORA_RX, PIN_LORA_TX);
  return true;
}

void transportPoll() {
  while (lora.available()) {
    char c = lora.read();
    if (c == '\n') {
      handleLine(line);
      line = "";
    } else if (c != '\r') {
      line += c;
      if (line.length() > 300) line = "";
    }
  }
  pump();
}

bool transportSend(const om::Packet& pkt) {
  char head[6];
  snprintf(head, sizeof(head), "%u%04X", (unsigned)pkt.type, pkt.id);
  String frame = head;
  for (size_t i = 0; i < pkt.len; i++) {
    char c = (char)pkt.payload[i];
    if (c == '\r') continue;
    frame += (c == '\n') ? kNewlineEscape : c;
  }
  int to = pkt.to == om::kBroadcast ? 0 : pkt.to;  // RYLR998 address 0 = broadcast
  return enqueue("AT+SEND=" + String(to) + "," + String(frame.length()) + "," + frame);
}

const char* transportName() { return "LoRa"; }

uint32_t transportFrequencyHz() { return LORA_BAND_HZ; }

#endif
