#include "config.h"
#if TRANSPORT == TRANSPORT_SX1262

#include <RadioLib.h>
#include <SPI.h>
#include "settings.h"
#include "transport.h"

// Semtech SX1262 (Ai-Thinker Ra-01SH) driven directly over SPI with RadioLib.
//
// Unlike the RYLR998 AT module, the radio is fully under our control:
//   - frames go on air as raw binary (no base64), up to 255 bytes;
//   - spreading factor and bandwidth follow settings.loraPreset, so one node
//     can trade speed for range (long range / balanced / fast);
//   - sending is non-blocking: the loop keeps serving the web UI while a
//     frame is on air (up to ~4 s at SF11), and DIO1 signals "done";
//   - before each send the radio listens (channel activity detection) and
//     backs off if another node is already talking.
// Addressing and authentication live in the encrypted frame (secure.cpp), so
// every node listens to every frame on the channel; `to` is unused here.

namespace {

SX1262 radio = new Module(PIN_LORA_NSS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, SPI,
                          SPISettings(4000000, MSBFIRST, SPI_MODE0));

TransportRxHandler handler = nullptr;
volatile bool dio1Flag = false;
bool ready = false;
bool transmitting = false;
uint32_t txStartedAt = 0;
uint32_t txTimeoutMs = 0;

constexpr uint8_t kSyncWord = 0x12;       // private LoRa network (not LoRaWAN's 0x34)
constexpr uint16_t kPreamble = 12;
constexpr size_t kQueueSize = 12;
constexpr size_t kMaxFrame = 255;

struct Pending {
  uint8_t len;
  uint8_t data[kMaxFrame];
};
Pending queue[kQueueSize];
size_t qHead = 0, qCount = 0;
uint32_t backoffUntil = 0;
uint8_t busyTries = 0;

ICACHE_RAM_ATTR void onDio1() { dio1Flag = true; }

const LoraPreset& preset() { return kLoraPresets[settings.loraPreset < kLoraPresetCount ? settings.loraPreset : 1]; }

void startListening() {
  int st = radio.startReceive();
  if (st != RADIOLIB_ERR_NONE) Serial.printf("[SX1262] startReceive failed (%d)\n", st);
}

bool initRadio(float tcxoVolts) {
  const LoraPreset& p = preset();
  int st = radio.begin(LORA_BAND_HZ / 1e6f, p.bwKhz, p.sf, 5 /*CR 4/5*/, kSyncWord, settings.txPower, kPreamble,
                       tcxoVolts, false /*DC-DC regulator*/);
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[SX1262] begin failed (%d) with TCXO %.1f V\n", st, tcxoVolts);
    return false;
  }
  return true;
}

void startNext() {
  if (!ready || transmitting || qCount == 0 || (int32_t)(millis() - backoffUntil) < 0) return;

  // Listen before talk: if a LoRa preamble is on air, wait a random 50-300 ms.
  int cad = radio.scanChannel();
  if (cad == RADIOLIB_LORA_DETECTED && busyTries < 6) {
    busyTries++;
    backoffUntil = millis() + 50 + (esp_random() % 250);
    startListening();
    return;
  }
  busyTries = 0;

  Pending& f = queue[qHead];
  dio1Flag = false;
  int st = radio.startTransmit(f.data, f.len);
  qHead = (qHead + 1) % kQueueSize;
  qCount--;
  if (st != RADIOLIB_ERR_NONE) {
    Serial.printf("[SX1262] transmit failed (%d)\n", st);
    startListening();
    return;
  }
  transmitting = true;
  txStartedAt = millis();
  txTimeoutMs = radio.getTimeOnAir(f.len) / 1000 + 500;
}

}  // namespace

bool transportBegin(TransportRxHandler onReceive) {
  handler = onReceive;
  SPI.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, PIN_LORA_NSS);

  // The Ra-01SH uses a crystal; boards with a TCXO on DIO3 need 1.6-1.8 V. Try both.
  ready = initRadio(0.0f) || initRadio(1.8f);
  if (!ready) {
    Serial.println("[SX1262] radio not found: check the module and its wiring");
    return false;
  }
  radio.setDio2AsRfSwitch(true);                          // DIO2 drives the module's RF switch
#if PIN_LORA_RXEN >= 0
  radio.setRfSwitchPins(PIN_LORA_RXEN, RADIOLIB_NC);      // modules that need RXEN driven
#endif
  radio.setCurrentLimit(140);
  radio.setCRC(2);
  radio.setPacketReceivedAction(onDio1);                  // DIO1: RX done or TX done
  startListening();
  const LoraPreset& p = preset();
  Serial.printf("[SX1262] %.1f MHz, %s (SF%u, %.0f kHz), %d dBm\n", LORA_BAND_HZ / 1e6, p.name, p.sf, p.bwKhz,
                settings.txPower);
  return true;
}

void transportPoll() {
  if (!ready) return;

  if (transmitting) {
    bool done = dio1Flag || millis() - txStartedAt > txTimeoutMs;
    if (!done) return;
    dio1Flag = false;
    radio.finishTransmit();
    transmitting = false;
    startListening();
  } else if (dio1Flag) {
    dio1Flag = false;
    uint8_t buf[kMaxFrame];
    size_t len = radio.getPacketLength();
    int st = radio.readData(buf, len < sizeof(buf) ? len : sizeof(buf));
    int rssi = (int)radio.getRSSI();
    int snr = (int)radio.getSNR();
    startListening();
    if (st == RADIOLIB_ERR_NONE && len > 0 && handler) handler(buf, len, rssi, snr);
    // CRC errors and partial packets are simply dropped; the sender retries.
  }

  startNext();
}

bool transportSend(const uint8_t* frame, size_t len, uint8_t /*to*/) {
  if (!ready || len == 0 || len > kMaxFrame || qCount >= kQueueSize) return false;
  Pending& f = queue[(qHead + qCount) % kQueueSize];
  f.len = (uint8_t)len;
  memcpy(f.data, frame, len);
  qCount++;
  startNext();
  return true;
}

bool transportRawCommand(const String&) { return false; }

const char* transportName() { return "LoRa"; }

uint32_t transportFrequencyHz() { return LORA_BAND_HZ; }

uint32_t transportAirtimeMs(size_t len) {
  if (!ready) return 0;
  return (uint32_t)(radio.getTimeOnAir(len) / 1000);
}

bool transportBusy() { return transmitting || qCount > 0; }

#endif
