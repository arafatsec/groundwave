#include "config.h"
#if TRANSPORT == TRANSPORT_ESPNOW

#include <WiFi.h>
#include <esp_arduino_version.h>
#include <esp_now.h>
#include "protocol.h"
#include "settings.h"
#include "transport.h"

// Encrypted frames are broadcast on the shared Wi-Fi channel; addressing,
// filtering, authentication and ACKs live in the frame itself.

namespace {

struct RxFrame {
  int16_t rssi;
  int16_t snr;
  uint8_t len;
  uint8_t data[gw::kMaxFrame];
};

const uint8_t kBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
QueueHandle_t rxQueue = nullptr;
TransportRxHandler handler = nullptr;

// Runs in the Wi-Fi task: copy and hand off, never block.
#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onRecv(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
  RxFrame f;
  f.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  f.snr = info->rx_ctrl ? info->rx_ctrl->rssi - info->rx_ctrl->noise_floor : 0;
#else
void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  RxFrame f;
  f.rssi = 0;
  f.snr = 0;
#endif
  if (len <= 0 || len > (int)gw::kMaxFrame) return;
  f.len = (uint8_t)len;
  memcpy(f.data, data, len);
  xQueueSend(rxQueue, &f, 0);
}

}  // namespace

bool transportBegin(TransportRxHandler onReceive) {
  handler = onReceive;
  rxQueue = xQueueCreate(16, sizeof(RxFrame));
  if (esp_now_init() != ESP_OK) {
    Serial.println("[RADIO] ESP-NOW init failed");
    return false;
  }
  esp_now_register_recv_cb(onRecv);

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, kBroadcastMac, 6);
  peer.channel = 0;  // current channel of the interface
  peer.ifidx = WIFI_IF_AP;
  peer.encrypt = false;  // our own AES-GCM layer protects every frame
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("[RADIO] ESP-NOW add peer failed");
    return false;
  }
  Serial.printf("[RADIO] ESP-NOW ready on channel %u (MAC %s)\n", settings.channel, WiFi.softAPmacAddress().c_str());
  return true;
}

void transportPoll() {
  RxFrame f;
  while (xQueueReceive(rxQueue, &f, 0) == pdTRUE) {
    if (handler) handler(f.data, f.len, f.rssi, f.snr);
  }
}

bool transportSend(const uint8_t* frame, size_t len, uint8_t) {
  return len > 0 && len <= gw::kMaxFrame && esp_now_send(kBroadcastMac, frame, len) == ESP_OK;
}

bool transportRawCommand(const String&) { return false; }

const char* transportName() { return "ESP-NOW"; }

uint32_t transportFrequencyHz() { return 2412000000UL + (settings.channel - 1) * 5000000UL; }


uint32_t transportAirtimeMs(size_t) { return 0; }
bool transportBusy() { return false; }

#endif
