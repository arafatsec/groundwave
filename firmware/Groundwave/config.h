// Compile-time configuration. Runtime settings (names, addresses, Wi-Fi) live in
// settings.cpp and are editable from the web UI; the values here are only the
// factory defaults and hardware constants.
#pragma once

#define FW_VERSION "2.6.1"
#define PRODUCT_NAME "Groundwave"

// ---------------------------------------------------------------- radio
#define TRANSPORT_ESPNOW 1   // ESP32 built-in radio, no extra hardware
#define TRANSPORT_LORA   2   // legacy: REYAX RYLR998 / RYLR498 AT module on UART2
#define TRANSPORT_SX1262 3   // Groundwave Node v2: SX1262 (Ai-Thinker Ra-01SH) on SPI, long range
#ifndef TRANSPORT
#define TRANSPORT TRANSPORT_ESPNOW
#endif
#define IS_LORA (TRANSPORT == TRANSPORT_LORA || TRANSPORT == TRANSPORT_SX1262)

// ---------------------------------------------------------------- factory defaults
#ifndef DEFAULT_NODE_ADDR
#define DEFAULT_NODE_ADDR 1
#endif
#ifndef DEFAULT_PEER_ADDR
#define DEFAULT_PEER_ADDR 2
#endif
#define DEFAULT_NETWORK_ID  18          // legacy RYLR998 accepts only 3..15 or 18
#define DEFAULT_CHANNEL     1           // Wi-Fi / ESP-NOW channel, both nodes must match
#define DEFAULT_AP_PASS     "groundwave" // 8+ chars, or "" for an open network
#define DEFAULT_SOUND       true
#define DEFAULT_NET_KEY     "groundwave-default-key"  // shared radio secret; UI warns until changed

// ---------------------------------------------------------------- pins
// Groundwave Node v2 pin map (hardware/README.md). Strapping pins are only used
// where the attached part holds them at their safe boot level (noted below).

// SX1262 LoRa radio (Ra-01SH) on the VSPI bus (routed through the GPIO matrix,
// so the pins follow the carrier layout rather than the default VSPI pins)
#define PIN_LORA_SCK    2    // strapping pin, but the radio's SCK input leaves it floating at boot
#define PIN_LORA_MISO   18
#define PIN_LORA_MOSI   17
#define PIN_LORA_NSS    5    // strapping pin, idles high (chip select), which is its safe level
#define PIN_LORA_RST    4
#define PIN_LORA_DIO1   16   // interrupt: packet sent / received
#define PIN_LORA_BUSY   15   // strapping pin; the radio holds BUSY low when idle (only mutes the ROM boot log)
#define PIN_LORA_RXEN   -1   // the Ra-01SH switches its RF path from DIO2 internally (datasheet), RXEN/TXEN unused
#define LORA_BAND_HZ    867000000UL  // centre of 866-868 MHz; frequency use approved through IUBAT/BTRC
#define LORA_TX_DBM     14           // default transmit power (25 mW); raise only within the approved limit
#define LORA_MAX_DBM    22

// Legacy RYLR998 builds (TRANSPORT_LORA) use UART2 on the same two pins as RST/DIO1
#define PIN_LORA_RX     16
#define PIN_LORA_TX     17
#define LORA_BAUD       115200

#define HAS_STATUS_LED  1
#define PIN_STATUS_LED  14   // WS2812 / SK6812 data in (one addressable RGB LED)
#define PIN_SOS_BTN     32   // momentary button to GND; hold 2 s to send SOS
#define PIN_BOOT_BTN    0    // on-board BOOT; hold 5 s at runtime -> factory reset
#define PIN_GPS_RX      34   // GPS module TX -> ESP32 (roadmap); input-only

// Push-to-talk voice: INMP441 I2S microphone + MAX98357A I2S amplifier + speaker.
// The speaker also plays every status sound, replacing the piezo buzzer.
#ifndef HAS_AUDIO
#define HAS_AUDIO       1
#endif
#define PIN_I2S_BCLK    26
#define PIN_I2S_WS      25
#define PIN_I2S_MIC     33   // INMP441 SD (data in)
#define PIN_I2S_AMP     27   // MAX98357A DIN (data out)
#define PIN_TALK_BTN    39   // input-only, needs the 10k pull-up on the carrier; hold to talk
#define VOICE_MAX_MS    15000

// Builds without the audio parts keep the piezo buzzer on the amplifier pin
#define HAS_BUZZER      (!HAS_AUDIO)
#define PIN_BUZZER      27

// 1.54" e-paper (200x200, SSD1681) on its own HSPI bus (connector J9), so a
// screen refresh never shares the bus with the radio.
// Safe without a panel: BUSY is pulled down, so the driver never waits on it.
#ifndef HAS_DISPLAY
#define HAS_DISPLAY     1
#endif
#define PIN_EPD_CLK     19
#define PIN_EPD_DIN     21
#define PIN_EPD_CS      23
#define PIN_EPD_DC      22
#define PIN_EPD_RST     13
#define PIN_EPD_BUSY    12   // strapping pin; must be low at boot: the panel drives BUSY low when idle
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
#else  // LoRa: the SX1262 driver stretches the ACK timeout to fit the frame's airtime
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
