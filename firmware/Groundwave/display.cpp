#include "display.h"
#include "config.h"

#if HAS_DISPLAY
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <GxEPD2_BW.h>
#include <SPI.h>
#include <qrcode.h>   // Espressif QR encoder bundled with the ESP32 core

namespace {

GxEPD2_BW<GxEPD2_154_D67, GxEPD2_154_D67::HEIGHT> epd(GxEPD2_154_D67(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));
SPIClass epdSpi(HSPI);  // own bus: the LoRa radio has VSPI to itself

DisplayState pending, shown;
bool havePending = false;
SemaphoreHandle_t lock = nullptr;
TaskHandle_t task = nullptr;

constexpr uint32_t kMinGapMs = 4000;          // e-paper: refresh at most every 4 s
constexpr uint32_t kFullEveryMs = 15UL * 60 * 1000;  // full refresh clears ghosting
constexpr int kFullEveryN = 20;

// QR modules captured from the encoder's callback
uint8_t qrSize = 0;
uint8_t qrBits[57 * 57 / 8 + 1];

void onQr(esp_qrcode_handle_t q) {
  qrSize = (uint8_t)min(esp_qrcode_get_size(q), 57);
  memset(qrBits, 0, sizeof(qrBits));
  for (int y = 0; y < qrSize; y++)
    for (int x = 0; x < qrSize; x++)
      if (esp_qrcode_get_module(q, x, y)) qrBits[(y * qrSize + x) / 8] |= 1 << ((y * qrSize + x) % 8);
}

bool qrModule(int x, int y) { return qrBits[(y * qrSize + x) / 8] & (1 << ((y * qrSize + x) % 8)); }

void makeWifiQr(const DisplayState& s) {
  char text[128];
  if (s.pass[0]) snprintf(text, sizeof(text), "WIFI:T:WPA;S:%s;P:%s;;", s.ssid, s.pass);
  else snprintf(text, sizeof(text), "WIFI:T:nopass;S:%s;;", s.ssid);
  esp_qrcode_config_t cfg = {onQr, 6, ESP_QRCODE_ECC_LOW};
  qrSize = 0;
  esp_qrcode_generate(&cfg, text);
}

// Adafruit fonts are ASCII only: replace anything else (Bangla, emoji) with '?'
void asciiOnly(const char* in, char* out, size_t cap) {
  size_t o = 0;
  for (size_t i = 0; in[i] && o + 1 < cap; i++) {
    uint8_t c = (uint8_t)in[i];
    if (c < 0x80) out[o++] = (char)c;
    else if ((c & 0xC0) == 0xC0) out[o++] = '?';   // first byte of a multi-byte character
  }
  out[o] = 0;
}

void textRight(const char* t, int xr, int y) {
  int16_t bx, by;
  uint16_t w, h;
  epd.getTextBounds(t, 0, y, &bx, &by, &w, &h);
  epd.setCursor(xr - w, y);
  epd.print(t);
}

void textCentre(const char* t, int y) {
  int16_t bx, by;
  uint16_t w, h;
  epd.getTextBounds(t, 0, y, &bx, &by, &w, &h);
  epd.setCursor((200 - w) / 2 - bx, y);
  epd.print(t);
}

void drawBattery(int x, int y, int pct) {   // 22 x 10 outline, white on the black header
  epd.drawRect(x, y, 20, 10, GxEPD_WHITE);
  epd.fillRect(x + 20, y + 3, 2, 4, GxEPD_WHITE);
  if (pct > 0) epd.fillRect(x + 2, y + 2, max(1, 16 * pct / 100), 6, GxEPD_WHITE);
}

void drawStatus(const DisplayState& s) {
  epd.fillScreen(GxEPD_WHITE);
  epd.setTextColor(GxEPD_WHITE);
  epd.fillRect(0, 0, 200, 26, GxEPD_BLACK);
  epd.setFont(&FreeSansBold9pt7b);
  epd.setCursor(6, 18);
  epd.print("GROUNDWAVE");
  char b[48];
  if (s.battPct >= 0) {
    drawBattery(172, 8, s.battPct);
    snprintf(b, sizeof(b), "%d%%", s.battPct);
    epd.setFont(&FreeSans9pt7b);
    textRight(b, 168, 18);
  }

  epd.setTextColor(GxEPD_BLACK);
  epd.setFont(&FreeSans9pt7b);
  char peer[25];
  asciiOnly(s.peerName, peer, sizeof(peer));
  if (s.peerOnline) snprintf(b, sizeof(b), "%s  %d dBm", peer, s.peerRssi);
  else snprintf(b, sizeof(b), "%s  OFFLINE", peer);
  epd.fillCircle(9, 41, 4, GxEPD_BLACK);
  if (!s.peerOnline) epd.fillCircle(9, 41, 2, GxEPD_WHITE);
  epd.setCursor(18, 46);
  epd.print(b);

  // Wi-Fi QR: scan to join this node's hotspot
  int scale = qrSize ? max(1, 96 / (qrSize + 2)) : 1;
  int ox = 4, oy = 56;
  for (int y = 0; y < qrSize; y++)
    for (int x = 0; x < qrSize; x++)
      if (qrModule(x, y)) epd.fillRect(ox + scale + x * scale, oy + scale + y * scale, scale, scale, GxEPD_BLACK);
  int qw = (qrSize + 2) * scale;

  epd.setFont(&FreeSansBold9pt7b);
  epd.setCursor(ox + qw + 6, 76);
  epd.print("SCAN TO");
  epd.setCursor(ox + qw + 6, 96);
  epd.print("JOIN");
  epd.setFont(&FreeSans9pt7b);
  char ssid[13];
  asciiOnly(s.ssid, ssid, sizeof(ssid));
  epd.setCursor(ox + qw + 6, 120);
  epd.print(ssid);
  epd.setCursor(ox + qw + 6, 142);
  epd.print(s.transport);

  epd.drawFastHLine(0, 158, 200, GxEPD_BLACK);
  if (s.lastText[0]) {
    char from[25], msg[96];
    asciiOnly(s.lastFrom, from, sizeof(from));
    asciiOnly(s.lastText, msg, sizeof(msg));
    epd.setFont(&FreeSansBold9pt7b);
    epd.setCursor(4, 176);
    epd.print(from);
    epd.setFont(&FreeSans9pt7b);
    char line[23];
    strncpy(line, msg, 22);
    line[22] = 0;
    epd.setCursor(4, 195);
    epd.print(line);
  } else {
    epd.setCursor(4, 184);
    epd.print("No messages yet");
  }
  if (s.unread) {
    epd.fillCircle(186, 176, 11, GxEPD_BLACK);
    epd.setTextColor(GxEPD_WHITE);
    snprintf(b, sizeof(b), "%u", (unsigned)min<uint8_t>(s.unread, 99));
    epd.setFont(&FreeSansBold9pt7b);
    textRight(b, 192 - (s.unread > 9 ? 0 : 2), 182);
  }
}

void drawSos(const DisplayState& s) {
  epd.fillScreen(GxEPD_BLACK);
  epd.setTextColor(GxEPD_WHITE);
  epd.setFont(&FreeSansBold18pt7b);
  textCentre("SOS", 74);
  epd.setFont(&FreeSansBold9pt7b);
  textCentre("EMERGENCY ALERT", 110);
  char from[25], b[48];
  asciiOnly(s.lastFrom, from, sizeof(from));
  snprintf(b, sizeof(b), "from %s", from);
  epd.setFont(&FreeSans9pt7b);
  textCentre(b, 136);
  textCentre("Open the chat to respond", 176);
}

void render(const DisplayState& s, bool full) {
  if (full) epd.setFullWindow();
  else epd.setPartialWindow(0, 0, 200, 200);
  epd.firstPage();
  do {
    if (s.sos) drawSos(s);
    else drawStatus(s);
  } while (epd.nextPage());
  epd.hibernate();   // ~0 current until the next update
}

void displayTask(void*) {
  epdSpi.begin(PIN_EPD_CLK, -1, PIN_EPD_DIN, PIN_EPD_CS);
  epd.init(0, true, 2, false, epdSpi, SPISettings(4000000, MSBFIRST, SPI_MODE0));
  pinMode(PIN_EPD_BUSY, INPUT_PULLDOWN);   // no panel attached -> reads "not busy", never hangs
  epd.setRotation(EPD_ROTATION);
  uint32_t lastFull = 0;
  int partials = kFullEveryN;
  bool first = true;
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    DisplayState s;
    xSemaphoreTake(lock, portMAX_DELAY);
    s = pending;
    havePending = false;
    xSemaphoreGive(lock);

    bool wifiChanged = first || strcmp(s.ssid, shown.ssid) || strcmp(s.pass, shown.pass);
    if (wifiChanged) makeWifiQr(s);
    bool modeChanged = s.sos != shown.sos;
    bool full = first || modeChanged || partials >= kFullEveryN || millis() - lastFull > kFullEveryMs;
    render(s, full);
    shown = s;
    first = false;
    if (full) {
      lastFull = millis();
      partials = 0;
    } else {
      partials++;
    }
    vTaskDelay(pdMS_TO_TICKS(kMinGapMs));
  }
}

}  // namespace

void displayBegin() {
  lock = xSemaphoreCreateMutex();
  memset(&shown, 0, sizeof(shown));
  xTaskCreatePinnedToCore(displayTask, "epd", 6144, nullptr, 1, &task, 0);
}

void displayUpdate(const DisplayState& s) {
  if (!task) return;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool changed = memcmp(&s, havePending ? &pending : &shown, sizeof(s)) != 0;
  if (changed) {
    pending = s;
    havePending = true;
  }
  xSemaphoreGive(lock);
  if (changed) xTaskNotifyGive(task);
}

#else
void displayBegin() {}
void displayUpdate(const DisplayState&) {}
#endif
