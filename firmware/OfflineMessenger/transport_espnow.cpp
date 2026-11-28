#include "config.h"
#if TRANSPORT == TRANSPORT_ESPNOW

#include <WiFi.h>
#include <esp_now.h>
#include <esp_arduino_version.h>
#include "settings.h"
#include "transport.h"

// ESP-NOW frames are broadcast on the shared Wi-Fi channel; addressing,
// network filtering and delivery ACKs are handled by our own protocol header.

namespace {

struct RxFrame {
  int16_t rssi;
  int16_t snr;
  uint8_t len;
  uint8_t data[om::kMaxFrame];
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
  if (len <= 0 || len > (int)om::kMaxFrame) return;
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
  peer.channel = 0;          // current channel of the interface
  peer.ifidx = WIFI_IF_AP;
  peer.encrypt = false;
  if (esp_now_add_peer(&peer) != ESP_OK) {
    Serial.println("[RADIO] ESP-NOW add peer failed");
    return false;
  }
  Serial.printf("[RADIO] ESP-NOW ready on channel %u (MAC %s)\n", settings.channel,
                WiFi.softAPmacAddress().c_str());
  return true;
}

void transportPoll() {
  RxFrame f;
  om::Packet p;
  while (xQueueReceive(rxQueue, &f, 0) == pdTRUE) {
    if (om::decode(f.data, f.len, p) && handler) handler(p, f.rssi, f.snr);
  }
}

bool transportSend(const om::Packet& pkt) {
  uint8_t buf[om::kMaxFrame];
  size_t n = om::encode(pkt, buf, sizeof(buf));
  return n > 0 && esp_now_send(kBroadcastMac, buf, n) == ESP_OK;
}

const char* transportName() { return "ESP-NOW"; }

uint32_t transportFrequencyHz() { return 2412000000UL + (settings.channel - 1) * 5000000UL; }

#endif
