// Compile-time configuration. Runtime settings (names, addresses, Wi-Fi) live in
// settings.cpp and are editable from the web UI; the values here are only the
// factory defaults and hardware constants.
#pragma once

#define FW_VERSION "2.4.0"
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
#define PIN_LORA_RX   17   // ESP32 RX2 <- RYLR998 TXD
#define PIN_LORA_TX   16   // ESP32 TX2 -> RYLR998 RXD
#define LORA_BAUD     115200
#define LORA_BAND_HZ  915000000UL  // 915 MHz RYLR998, 490 MHz RYLR498

#define PIN_LED_R     23   // optional common-anode RGB LED (active LOW)
#define PIN_LED_G     22
#define PIN_LED_B     21
#define PIN_BUZZER    33   // optional active buzzer
#define PIN_BOOT_BTN  0    // hold 5 s at runtime -> factory reset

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
#define STATUS_INTERVAL_MS 2000
