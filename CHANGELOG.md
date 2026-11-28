# Changelog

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
