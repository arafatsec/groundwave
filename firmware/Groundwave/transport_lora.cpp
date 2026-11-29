#include "config.h"
#if TRANSPORT == TRANSPORT_LORA

#include <mbedtls/base64.h>
#include "protocol.h"
#include "settings.h"
#include "transport.h"

// REYAX RYLR998 / RYLR498 over UART AT commands.
// The module's AT interface is text-only, so each encrypted frame is sent as
// base64: AT+SEND=<to>,<len>,<base64 frame>. Max 240 chars on air means a
// frame of up to 180 bytes, hence the smaller MAX_TEXT_BYTES for LoRa.
// The module accepts one AT+SEND at a time, so every command is queued and
// waits for +OK / +ERR before the next one.

namespace {

HardwareSerial& lora = Serial2;
TransportRxHandler handler = nullptr;

constexpr size_t kQueueSize = 10;
constexpr uint32_t kCmdTimeoutMs = 3000;
constexpr size_t kMaxAirChars = 240;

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

// +RCV=<from>,<len>,<base64>,<rssi>,<snr>
void parseRcv(const String& s) {
  int c1 = s.indexOf(',');
  int c2 = c1 < 0 ? -1 : s.indexOf(',', c1 + 1);
  if (c2 < 0) return;
  int len = s.substring(c1 + 1, c2).toInt();
  int start = c2 + 1;
  if (len <= 0 || start + len > (int)s.length()) return;
  String rest = s.substring(start + len);  // ",rssi,snr"
  int c3 = rest.indexOf(',', 1);
  if (c3 < 0) return;
  int rssi = rest.substring(1, c3).toInt();
  int snr = rest.substring(c3 + 1).toInt();

  uint8_t frame[gw::kMaxFrame];
  size_t n = 0;
  if (mbedtls_base64_decode(frame, sizeof(frame), &n, (const uint8_t*)s.c_str() + start, len) != 0) return;
  if (handler) handler(frame, n, rssi, snr);
}

void handleLine(String l) {
  l.trim();
  if (l.length() == 0) return;
  if (l.startsWith("+RCV=")) {
    parseRcv(l.substring(5));
  } else if (l.startsWith("+OK") || l.startsWith("+ERR")) {
    Serial.printf("[LORA] %s\n", l.c_str());
    busy = false;
  } else if (l.startsWith("+READY")) {
    Serial.println("[RADIO] LoRa module ready");
  } else {
    Serial.printf("[LORA] %s\n", l.c_str());  // replies to /at commands (+ADDRESS=, +BAND=, ...)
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

bool transportSend(const uint8_t* frame, size_t len, uint8_t to) {
  char b64[kMaxAirChars + 4];
  size_t n = 0;
  if (mbedtls_base64_encode((uint8_t*)b64, sizeof(b64), &n, frame, len) != 0 || n > kMaxAirChars) {
    Serial.println("[RADIO] frame too large for LoRa");
    return false;
  }
  b64[n] = 0;
  int addr = to == gw::kBroadcast ? 0 : to;  // RYLR998 address 0 = broadcast
  return enqueue("AT+SEND=" + String(addr) + "," + String(n) + "," + String(b64));
}

bool transportRawCommand(const String& cmd) { return enqueue(cmd); }

const char* transportName() { return "LoRa"; }

uint32_t transportFrequencyHz() { return LORA_BAND_HZ; }


uint32_t transportAirtimeMs(size_t len) { return 300 + len * 8; }  // RYLR998 default SF9/125k, rough
bool transportBusy() { return busy || qCount > 0; }

#endif
