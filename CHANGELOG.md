# Changelog

## 2.7.0 (2026-11-30)

### Added
- **Long-range SX1262 radio** (Ai-Thinker Ra-01SH) driven directly over SPI with RadioLib: three range
  presets (long range / balanced / fast), listen-before-talk, non-blocking sends, ACK timeouts that
  follow the frame's airtime. Build with `sx_a` / `sx_b`; `/preset` and `/power` on the console.
- **Push-to-talk voice**: hold TALK on the node, speak, release. Codec2 compression (vendored from the
  original LGPL source, so Groundwave stays MIT), live playback over ESP-NOW and the fast preset,
  voice messages with store-and-forward and missing-chunk repair otherwise. Phones play voice
  messages in the chat (the node decodes them to WAV). `/talk <s>` records from the console.
- **Carrier PCB v2**: Ra-01SH with U.FL antenna connector, one 9-pin cover harness (SOS, LED, mic,
  speaker), TALK button connector; DRC and ERC clean.
- **Enclosure**: speaker grille beside SOS, microphone port, TALK button in the side wall.
- 4 voice unit tests (19 in total, all passing on the board).

### Changed
- New pin map for Node v2 (see hardware/README.md); the e-paper moves to its own SPI bus.
- Status sounds play through the speaker; builds without audio parts keep the piezo buzzer.
- 3 MB app partition (no OTA).
- The RYLR998 driver stays as a legacy build (`lora_a` / `lora_b`).

## 2.6.1 (2026-11-29)

### Fixed
- Store-and-forward: a message that was mid-retry when the peer came back was parked again for the
  full 15 s after the wake-up. It now retries within 0.8 s when the peer is already online
  (worst case after a peer restart went from 16.9 s to 2.7 s on the bench).

### Added
- Console logs the on-device delivery round trip: `[TX] #id delivered (N us, try k)`.
- `paper/`: research paper draft (LaTeX), bench measurement script, raw data and figures.

## 2.6.0 (2026-11-29)

### Added
- **E-paper status screen** (1.54″, 200 × 200): Wi-Fi QR code to join the node, peer status and
  signal, battery, unread count, last message, full-screen SOS alert. Runs in its own FreeRTOS task so
  a refresh never stalls the radio; safe to run with no panel attached.
- **Battery monitor** on GPIO35: voltage and percentage in the app's telemetry, `/status` and the screen.
- **Solar charging redesign**: built-in 66 × 44 mm sticker panel in the front cover plus the external
  panel, into a CN3791 MPPT charger and a 5 V boost board.
- Carrier PCB connector **J9** for the display (DRC clean); new front cover with display window,
  solar recess and a combined LED/buzzer cavity; updated renders.

### Changed
- Power budget rewritten with honest numbers: the built-in panel is a top-up; continuous operation
  needs a 5–6 W external panel until the low-power mode lands.
- Carrier mounting hole H3 moved to (8.5, 36) mm.

## 2.5.0 (2026-11-28)

### Added
- **Groundwave Node v1 hardware design**: original wiring diagram, pin map clear of ESP32 strapping
  pins, parts list, power budget and build notes ([hardware/README.md](hardware/README.md)).
- **SOS**: hold the node's button 2 s, tap SOS in the app, or `/sos`; the other node sounds an alarm
  and the message shows as an emergency.
- **Two-way link test**: each reply carries how the peer heard the ping, so both directions are shown.
- **Status signals**: one WS2812 RGB LED + passive buzzer with a distinct, prioritised pattern per event.
- `/at <cmd>` console command for LoRa modules; [docs/lora.md](docs/lora.md) setup guide.

### Changed
- LoRa default band 867 MHz (Bangladesh 866–868 MHz) instead of 915 MHz.
- New pin map: LoRa UART2 on GPIO16/17, LED GPIO27, buzzer GPIO25, SOS GPIO32.

### Removed
- SciCraft's schematics, design write-up and serial test sketch, and the copied REYAX datasheet.
  Groundwave's firmware, hardware and docs are now entirely its own; SciCraft is thanked in CREDITS.md.

## 2.4.0 (2026-11-28)

### Security
- **Encrypted radio link:** every frame is AES-256-GCM encrypted and authenticated with a key
  derived (PBKDF2-HMAC-SHA256) from a shared network key. Forged, tampered or wrong-key frames are
  rejected and counted.
- **Replay protection:** persistent per-node boot counter + per-frame counter with a 64-frame
  window, and frames bound to the receiver's boot so recordings can't be replayed after a reboot.
- **Wi-Fi hardening:** WPA2/WPA3 transition mode (SAE forward secrecy) and Protected Management
  Frames against deauth attacks.
- UI: network key field with a secure **Generate** button, CRYPTO telemetry tile, security section
  in diagnostics (cipher, key, Wi-Fi mode, rejected frames), and an INSECURE warning strip while
  default secrets are in use. USB console `/key`.
- 15 unit tests (tampered body/header/tag, wrong key, truncation, replay, out-of-order, old boot).
- docs/security.md threat model.

### Changed
- Protocol v4 frame format (incompatible with 2.3; update both nodes). LoRa frames are base64 and
  messages are limited to 140 bytes on LoRa.

## 2.3.0 (2026-11-28)

### Changed
- **Project renamed to Groundwave** (formerly Offline Messenger): firmware, UI, docs, sketch folder
  (`firmware/Groundwave/Groundwave.ino`), default Wi-Fi names `Groundwave-1` / `Groundwave-2`, and the
  default password `groundwave`.
- Radio packets now start with magic `GW`, protocol version 3. Update both nodes together.
- Settings storage renamed; settings saved by older firmware are migrated automatically on first boot.

## 2.2.0 (2026-11-28)

### Added
- **Typing indicator:** the other phone shows "TRANSMITTING…" in the header and an
  "INCOMING SIGNAL" panel with live bars while you type. It is a fire-and-forget Typing packet,
  refreshed every 1.5 s, that clears itself after 4 s or when the message lands (LoRa: 10 s / 14 s).
- **Seen receipts:** when the other phone has the chat open, your messages change from ✓✓ ACK to
  👁 SEEN. The Seen id also rides in every presence beacon, so a lost packet repairs itself.
- USB console: `/typing`, `/seen`, and peer typing notices.

## 2.1.0 (2026-11-28)

### Fixed
- Every sent message showed twice (a delivered copy plus a "not delivered" ghost). The client's
  correlation id was echoed back by the node as a rounded double and never matched. It is now a uint32
  end to end, and the UI simulator mimics the firmware so this can't hide again.

### Changed
- New ground-station UI with its own visual identity: warm graphite, amber phosphor, bone and sage,
  no glow. Telemetry strip (RSSI, SNR, link quality, frequency, TX queue, uptime, UTC), animated
  link indicator, uplink/downlink headers with callsigns, hazard-striped hold state, signal scope.
- Larger, heavier type throughout for readability (16 px base, 16.5 px messages).

## 2.0.0 (2026-11-28)

Complete redesign of the firmware, UI and docs.

### Added
- ESP-NOW transport: works with two bare ESP32 boards and no LoRa module.
- Store-and-forward: messages wait while the other node is offline and are delivered when it returns.
- Delivery receipts with automatic retries; duplicate filter over 16 recent messages.
- Chat history kept on the node (60 messages) and synced to every phone; multiple phones per node.
- Settings page (name, addresses, network, channel, Wi-Fi, buzzer) stored in flash; one firmware for both nodes.
- Peer presence beacons with display names, signal bars, last seen.
- Captive portal: the chat opens automatically when a phone joins the Wi-Fi.
- USB serial console with `/status`, `/name`, `/reboot`, `/factory`.
- Factory reset by holding BOOT for 5 s.
- Unit tests for the radio protocol, GitHub Actions CI, UI preview tool with a simulated node.
- Architecture and protocol documentation.

### Changed
- Firmware split into modules (`settings`, `protocol`, `transport_*`, `messenger`, `web`, `console`, `indicator`).
- Range test uses dedicated Ping/Pong packets instead of text prefixes.
- LoRa transport now gets real delivery confirmation (app-level ACKs) and newline-safe framing.
- New phone-first UI: delivery ticks, waiting/failed states, day separators, new-message pill, sounds, dark/light mode.

### Fixed
- Race condition: WebSocket handlers no longer touch messenger state from the AsyncTCP task.
- Messages received while no phone was connected were lost.
- Delivery confirmations never matched because message ids above 2³¹ were parsed as 0.
- Test sketch used swapped UART pins.

## 1.0.0

Original LoRa (RYLR998) web terminal by SciCraft.
