// Compile-time configuration. Runtime settings (names, addresses, Wi-Fi) live in
// settings.cpp and are editable from the web UI; the values here are only the
// factory defaults and hardware constants.
#pragma once

#define FW_VERSION "2.6.1"
#define PRODUCT_NAME "Groundwave"

// ---------------------------------------------------------------- radio
#define TRANSPORT_ESPNOW 1   // ESP32 built-in radio, no extra hardware
#define TRANSPORT_LORA   2   // REYAX RYLR998 / RYLR498 on UART2
#ifndef TRANSPORT
#define TRANSPORT TRANSPORT_ESPNOW
#endif

// ---------------------------------------------------------------- factory defaults
#ifndef DEFAULT_NODE_ADDR
#define DEFAULT_NODE_ADDR 1
#endif
#ifndef DEFAULT_PEER_ADDR
#define DEFAULT_PEER_ADDR 2
#endif
#define DEFAULT_NETWORK_ID  18          // RYLR998 accepts 3..15 or 18
#define DEFAULT_CHANNEL     1           // Wi-Fi / ESP-NOW channel, both nodes must match
#define DEFAULT_AP_PASS     "groundwave" // 8+ chars, or "" for an open network
#define DEFAULT_SOUND       true
#define DEFAULT_NET_KEY     "groundwave-default-key"  // shared radio secret; UI warns until changed

// ---------------------------------------------------------------- pins
// Groundwave Node hardware (see hardware/README.md). All pins avoid the ESP32
// strapping pins, so nothing attached can stop the board from booting.
#define PIN_LORA_RX     16   // UART2 RX  <- LoRa module TXD
#define PIN_LORA_TX     17   // UART2 TX  -> LoRa module RXD
#define LORA_BAUD       115200
#define LORA_BAND_HZ    867000000UL  // Bangladesh allows 866-868 MHz (RYLR998) and 433 MHz

#define HAS_STATUS_LED  1
#define PIN_STATUS_LED  27   // WS2812 / SK6812 data in (one addressable RGB LED)
#define HAS_BUZZER      1
#define PIN_BUZZER      25   // passive piezo, driven with tones
#define PIN_SOS_BTN     32   // momentary button to GND; hold 2 s to send SOS
#define PIN_BOOT_BTN    0    // on-board BOOT; hold 5 s at runtime -> factory reset
// Reserved for the GPS module (roadmap): UART1 RX = GPIO34 (input-only), TX = GPIO33

// 1.54" e-paper (Waveshare / GoodDisplay 200x200, SSD1681) on carrier connector J9.
// Safe without a panel: BUSY is pulled down, so the driver never waits on it.
#ifndef HAS_DISPLAY
#define HAS_DISPLAY     1
#endif
#define PIN_EPD_CLK     18
#define PIN_EPD_DIN     23   // MOSI
#define PIN_EPD_CS      26
#define PIN_EPD_DC      4
#define PIN_EPD_RST     14
#define PIN_EPD_BUSY    13
#define EPD_ROTATION    0

// Battery voltage: 100k/100k divider from the cell to GPIO35 (input-only ADC1).
#define HAS_BATTERY_SENSE 1
#define PIN_VBAT_SENSE  35
#define VBAT_DIVIDER    2.0f

// ---------------------------------------------------------------- limits
#if TRANSPORT == TRANSPORT_LORA
#define MAX_TEXT_BYTES  140   // encrypted frame must fit 240 base64 chars on air
#else
#define MAX_TEXT_BYTES  200   // per message, UTF-8 bytes
#endif
#define MIN_KEY_LEN     8
#define MAX_KEY_LEN     64
#define MAX_NAME_LEN    24
#define HISTORY_SIZE    60    // messages kept in RAM for re-syncing phones
#define OUTBOX_SIZE     16    // undelivered outgoing messages

// ---------------------------------------------------------------- timing (ms)
#if TRANSPORT == TRANSPORT_ESPNOW
#define ACK_TIMEOUT_MS     400
#define MAX_ATTEMPTS       4
#define HELLO_INTERVAL_MS  2000
#define PEER_TIMEOUT_MS    6500
#define QUEUED_RETRY_MS    15000
#define TYPING_TX_MIN_MS   1500    // min gap between "typing" packets
#define TYPING_TIMEOUT_MS  4000    // indicator clears if not refreshed
#else
#define ACK_TIMEOUT_MS     3000
#define MAX_ATTEMPTS       3
#define HELLO_INTERVAL_MS  30000
#define PEER_TIMEOUT_MS    75000
#define QUEUED_RETRY_MS    60000
#define TYPING_TX_MIN_MS   10000   // LoRa airtime is precious
#define TYPING_TIMEOUT_MS  14000
#endif
#define MESSAGE_EXPIRY_MS  (30UL * 60UL * 1000UL)  // give up on undelivered after 30 min
#define RT_TIMEOUT_MS      3000
#define SOS_HOLD_MS        2000
#define STATUS_INTERVAL_MS 2000
