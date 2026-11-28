# Groundwave architecture

## System

```
 ┌──────────┐  Wi-Fi AP + WebSocket   ┌─────────────────────────┐   radio    ┌─────────────────────────┐
 │ Phone A  │ ◀─────────────────────▶ │ Node 1 (ESP32)          │ ◀────────▶ │ Node 2 (ESP32)          │ ◀──▶ Phone B
 │ browser  │   http://192.168.4.1    │ web · messenger · radio │  ESP-NOW   │ web · messenger · radio │
 └──────────┘                         └─────────────────────────┘  or LoRa   └─────────────────────────┘
```

- Wi-Fi is only the link between a phone and its own node. Each node runs its own access point at `192.168.4.1`.
- The node-to-node link is either **ESP-NOW**, which broadcasts on the shared Wi-Fi channel, or a **RYLR998 LoRa** module on UART2.
- The node, not the phone, is the source of truth for the chat. Phones render what the node sends them.

## Firmware modules

All code runs on the Arduino `loop()` task, except the two callbacks noted below, which only copy data into queues.

| Module | Responsibility |
|---|---|
| `Groundwave.ino` | Boot sequence, main loop, event fan-out to web and console, BOOT-button factory reset |
| `config.h` | Version, factory defaults, pins, limits, per-transport timing |
| `settings.*` | Settings stored in NVS (Preferences), with validation |
| `protocol.h` | Frame layout, anti-replay window, duplicate window. Header-only and unit-tested |
| `frame_crypto.h` | AES-256-GCM seal/open of frames. Header-only and unit-tested |
| `secure.*` | Key derivation (PBKDF2), boot/frame counters, the receive verification pipeline. See [security.md](security.md) |
| `transport.h` | Radio interface: `begin / poll / send` of opaque encrypted frames |
| `transport_espnow.cpp` | ESP-NOW broadcast. The receive callback (Wi-Fi task) pushes frames into a FreeRTOS queue |
| `transport_lora.cpp` | RYLR998 AT driver. A command queue respects the module's one-`AT+SEND`-at-a-time rule |
| `messenger.*` | Outbox, ACK/retry, store-and-forward, history ring, peer presence, two-way link test, SOS |
| `web.*` | Soft-AP, captive DNS, HTTP routes, WebSocket API. WebSocket callbacks (AsyncTCP task) push into a mutex-guarded inbox, processed by `webLoop()` |
| `console.*` | USB serial chat and commands |
| `indicator.*` | Event-based status signals: WS2812 LED colour + passive-buzzer tone patterns, prioritised so an SOS alarm is never interrupted |

```
           ┌──────────── loop() ────────────┐
 radio ──▶ │ transportPoll → messenger      │ ──▶ events ──▶ web (WebSocket broadcast)
           │ webLoop (inbox) → messenger    │            └─▶ console (Serial)
 USB   ──▶ │ consoleLoop     → messenger    │
           └────────────────────────────────┘
```

## Life of a message

1. **Phone A** sends `{"t":"send","ref":…,"text":"Hi"}` over the WebSocket, and shows a pending bubble straight away.
2. **Node 1** `webLoop()` calls `messengerSend()`. The message enters history as `queued`, and every connected phone gets a `msg` event; the sending phone matches it to its pending bubble using `ref`.
3. The outbox picks the oldest queued message and marks it `sending`, then transmits a **Data** packet. If no **Ack** arrives within `ACK_TIMEOUT_MS`, it retransmits, up to `MAX_ATTEMPTS` times.
4. **Node 2** receives the Data packet and always replies with an **Ack**. If the duplicate window has seen that (from, id) before, it stops there. Otherwise it stores the message, broadcasts it to Phone B, and flashes and buzzes.
5. **Node 1** receives the Ack, marks the message `delivered`, and Phone A shows ✓✓.

### Store-and-forward

If a round of attempts gets no Ack, the message goes back to `queued` with a retry timer (`QUEUED_RETRY_MS`). Each node broadcasts a **Hello** beacon every `HELLO_INTERVAL_MS`. When the peer goes from offline to online, all queued messages are released immediately. Messages still undelivered after `MESSAGE_EXPIRY_MS` (30 min) become `failed`, and the user can tap them to retry.

### Timing per transport

| | ESP-NOW | LoRa |
|---|---|---|
| ACK timeout × attempts | 400 ms × 4 | 3 s × 3 |
| Hello interval | 2 s | 30 s |
| Peer considered offline after | 6.5 s | 75 s |
| Queued retry | 15 s | 60 s |

## Web UI

`firmware/web/` holds plain HTML, CSS and JS with no framework and no external assets. `tools/build_web_ui.py` runs before every PlatformIO build and packs the three files into `web_ui.h` as PROGMEM strings. `tools/ui_preview.py` serves the UI on a PC with `tools/mock_ws.js`, a simulated node, for UI work without hardware.

## Memory

About 15 % RAM and 76 % flash on an ESP32 with 4 MB flash (default partition). The history ring is 60 messages of up to 200 bytes each.
