# Changelog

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
