# Credits and thanks

## SciCraft — the project that started it all 🙏

**Groundwave exists because of [SciCraft](https://github.com/SciCraft9)** (Jeeved), who designs and
shares wonderful projects about technology, robotics and cybersecurity.

This project was **inspired by and built on top of SciCraft's
[Offline_Messenger](https://github.com/SciCraft9/Offline_Messenger)**: an ESP32 + REYAX RYLR998 LoRa
messenger with a browser interface served from the board. The idea of phones chatting through
their own ESP32 with no internet, the LoRa hardware design, the wiring and schematics, and the
original web terminal firmware all come from SciCraft's work.

Thank you, SciCraft, for building it, documenting it so thoroughly, and releasing it under an open
license so others can learn from it and take it further. If you like Groundwave, please go and
⭐ **[star the original project](https://github.com/SciCraft9/Offline_Messenger)** and check out
SciCraft's other builds.

### What comes from SciCraft's project

| In this repository | Origin |
|---|---|
| The concept: phone → own ESP32 hotspot → radio → other ESP32 → phone | SciCraft's Offline_Messenger |
| LoRa hardware design, wiring, LED/buzzer feedback, range-test idea | SciCraft's Offline_Messenger |
| [`hardware/schematics/schematic_diagrams.pdf`](hardware/schematics/schematic_diagrams.pdf) | SciCraft, unchanged |
| [`docs/lora-rylr998-design-notes.md`](docs/lora-rylr998-design-notes.md) | Based on SciCraft's original engineering README |
| [`tools/serial_passthrough/`](tools/serial_passthrough/) | SciCraft's test sketch (pins corrected) |
| [`docs/datasheets/`](docs/datasheets/) | REYAX AT-command guide, as included in SciCraft's repository |

### What Groundwave adds

The firmware was rewritten from the ground up as v2:
- ESP-NOW transport, so it works with two bare ESP32 boards and no LoRa module
- an encrypted, authenticated radio link (AES-256-GCM) with replay protection
- store-and-forward delivery, receipts, typing indicator and seen status
- a modular codebase with unit tests and CI
- the ground-station web UI

See [CHANGELOG.md](CHANGELOG.md) for the full history.

## License notice

SciCraft's Offline_Messenger is released under the MIT License:

```
Copyright (c) 2026 SciCraft
```

Groundwave keeps that notice (see [LICENSE](LICENSE)) and is released under the same MIT License.

## Third-party libraries

- [ESPAsyncWebServer](https://github.com/ESP32Async/ESPAsyncWebServer) and [AsyncTCP](https://github.com/ESP32Async/AsyncTCP) by ESP32Async
- [ArduinoJson](https://arduinojson.org) by Benoît Blanchon
- [Arduino-ESP32](https://github.com/espressif/arduino-esp32) and mbedTLS by Espressif / Arm
