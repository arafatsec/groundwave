# Groundwave

**Off-grid text messaging between two ESP32 radio nodes: no internet, no router, no SIM card.**

Each phone connects to its own ESP32's Wi-Fi hotspot and opens a chat page. The two ESP32s pass messages to each other directly by radio: either the ESP32's **built-in radio (ESP-NOW)**, so two bare boards are all you need, or a **SX1262 LoRa radio (Ai-Thinker Ra-01SH)** for kilometre range.

```
 Phone A ──Wi-Fi──▶ ESP32 node 1  ◀── ESP-NOW / LoRa radio ──▶  ESP32 node 2 ◀──Wi-Fi── Phone B
```

![Firmware build](https://img.shields.io/badge/firmware-v2.7.0-ffad1f) ![Platform](https://img.shields.io/badge/platform-ESP32-blue) ![License](https://img.shields.io/badge/license-MIT-lightgrey) [![Build](https://github.com/arafatsec/groundwave/actions/workflows/firmware.yml/badge.svg)](https://github.com/arafatsec/groundwave/actions/workflows/firmware.yml)

> 🙏 **Thanks to [SciCraft](https://github.com/SciCraft9)**, whose open-source [Offline_Messenger](https://github.com/SciCraft9/Offline_Messenger) was the starting point for this project. Groundwave's firmware and hardware have since been redesigned from scratch. See [CREDITS.md](CREDITS.md).

---

## Features

- **Works anywhere.** Nothing to install on the phone; any browser works.
- **Encrypted and tamper-proof.** Every radio packet is protected with AES-256-GCM using your own network key, with replay protection. The hotspot uses WPA2/WPA3 with protected management frames. See [docs/security.md](docs/security.md).
- **Delivery and read receipts.** ✓ sent, ✓✓ delivered, 👁 seen (the other phone has the chat open).
- **Typing indicator.** See when the other person is typing, like WhatsApp.
- **Store-and-forward.** If the other node is off or out of range, messages wait on your node and are delivered automatically when it comes back (up to 30 minutes).
- **Reliable delivery.** Automatic retries, duplicate filtering, and a send queue of 16 messages.
- **Shared history.** The node keeps the last 60 messages, so reloading the page or connecting a second phone shows the full chat, including messages that arrived while no phone was connected.
- **Live presence.** Online/offline status, signal strength bars, and the other node's display name.
- **Settings in the browser.** Display name, addresses, network ID, radio channel, Wi-Fi name and password, and buzzer. Stored on the board, so **one firmware works for both nodes**.
- **SOS button.** Hold the node's button (or tap SOS in the app) to send an emergency alert that sounds an alarm on the other node.
- **Long range.** An SX1262 LoRa radio with three range presets: text and SOS reach several kilometres, further with a rooftop antenna.
- **Push-to-talk voice.** Hold TALK on the node and speak, like a walkie-talkie; it plays live on the other node or arrives as a voice message, encrypted like text.
- **E-paper status screen.** A 1.54″ screen on the node shows a Wi-Fi QR code to join, link status, battery, the last message and SOS alerts, and keeps its image with no power.
- **Solar powered.** A sticker panel built into the front cover tops up the battery; an external panel and MPPT charger run the node off-grid.
- **Two-way link test.** Every reply reports how the other node heard you, so you see signal in both directions, plus round-trip time, packet loss and a live graph.
- **Ground-station UI.** Telemetry strip, uplink/downlink log, signal scope. Large, readable type; works offline and opens automatically when you join the Wi-Fi.
- **USB serial console.** Chat and run commands from a PC with no phone needed.
- **Status signals.** A single RGB LED and a buzzer report each event with its own light and tone pattern.

## Hardware

| Mode | Per node | Range (line of sight) |
|---|---|---|
| **ESP-NOW** (default) | 1 × ESP32 dev board | ~100–200 m |
| **LoRa** | ESP32 + Ai-Thinker Ra-01SH (SX1262, 868 MHz) + antenna, on the carrier PCB | several km |
| **LoRa (legacy)** | ESP32 + REYAX RYLR998 AT module | several km |

Wiring diagram, pin map, parts list and power budget: [hardware/README.md](hardware/README.md). Carrier PCB (Gerbers, schematic, BOM): [hardware/pcb/](hardware/pcb/README.md). 3D-printable enclosure: [hardware/enclosure/](hardware/enclosure/README.md).

## Quick start

### 1. Flash the firmware

Install [VS Code](https://code.visualstudio.com/) with the **PlatformIO** extension (or `pip install platformio`), then from the `firmware/` folder:

```bash
pio run -e node_a -t upload     # first board  -> node 1
pio run -e node_b -t upload     # second board -> node 2
```

With LoRa modules fitted, use `lora_a` / `lora_b` instead. Arduino IDE users can open `firmware/Groundwave/Groundwave.ino`; see [Arduino IDE](#arduino-ide) below.

### 2. Chat

1. On phone A, join Wi-Fi **`Groundwave-1`**; on phone B, join **`Groundwave-2`**. The default password is **`groundwave`**.
2. The chat opens automatically. If it doesn't, browse to **http://192.168.4.1**.
3. If the phone warns that the network has no internet, choose **stay connected** / **use network as is**.

**Secure it (2 minutes).** On node 1 open **⚙ → Radio encryption → Generate**, copy the key, then enter the **same key** on node 2. Also change the Wi-Fi password on both. Until you do, a yellow *INSECURE* strip reminds you.

### 3. No phone? Use USB

Open a serial monitor at **115200 baud** (`pio device monitor`) and type a message. Commands: `/status`, `/sos`, `/at <cmd>`, `/key <secret>`, `/wifi <password>`, `/typing`, `/seen`, `/name <name>`, `/reboot`, `/factory`, `/help`.

## Configuration

Everything is set from **⚙ Settings** in the web page and stored in the board's flash:

| Setting | Default (node 1 / node 2) | Notes |
|---|---|---|
| Display name | `Node 1` / `Node 2` | shown on the other phone |
| This node's address | `1` / `2` | |
| Other node's address | `2` / `1` | must be swapped on the two nodes |
| Network ID | `18` | same on both nodes; LoRa allows 3–15 or 18 |
| Radio channel | `1` | ESP-NOW only, same on both nodes |
| Wi-Fi name | `Groundwave-1` / `-2` | |
| Wi-Fi password | `groundwave` | 8–63 characters, or an open network |
| Network key | `groundwave-default-key` | **change it**; must be identical on both nodes |
| Buzzer | on | |

**Factory reset:** hold the **BOOT** button for 5 seconds while the node is running, or type `/factory` in the serial console.

Compile-time options (pins, timing, limits) are in [`firmware/Groundwave/config.h`](firmware/Groundwave/config.h).

## Project structure

```
├── firmware/
│   ├── Groundwave/              Firmware (Arduino sketch, also built by PlatformIO)
│   │   ├── Groundwave.ino         setup/loop and module wiring
│   │   ├── config.h               defaults, pins, timing
│   │   ├── settings.*             settings stored in NVS flash
│   │   ├── protocol.h             over-the-air packet format
│   │   ├── transport_espnow.cpp   ESP-NOW radio driver
│   │   ├── transport_sx1262.cpp   SX1262 LoRa driver (Node v2)
│   │   ├── transport_lora.cpp     legacy RYLR998 LoRa driver
│   │   ├── audio.cpp              push-to-talk: I2S mic/speaker, Codec2
│   │   ├── messenger.*            outbox, ACKs, store-and-forward, history
│   │   ├── web.*                  Wi-Fi hotspot, HTTP and WebSocket API
│   │   ├── console.*              USB serial console
│   │   ├── indicator.*            status LED and buzzer patterns
│   │   └── web_ui.h               generated from web/; don't edit
│   ├── web/                     Web UI source (HTML/CSS/JS)
│   ├── test/                    Unit tests (run on the board)
│   ├── tools/                   web_ui.h generator, UI preview with a simulated node
│   └── platformio.ini
├── docs/                        Architecture, security, protocol, LoRa setup
├── hardware/                    Node design: wiring diagram, pin map, parts, power
├── .github/workflows/           CI: builds every firmware variant
├── CHANGELOG.md                 Release history
└── CREDITS.md                   Thanks to SciCraft and the libraries Groundwave builds on
```

## Development

| Task | Command (from `firmware/`) |
|---|---|
| Build all variants | `pio run -e node_a -e node_b -e lora_a -e lora_b` |
| Flash + open monitor | `pio run -e node_a -t upload -t monitor` |
| Unit tests (on a connected board) | `pio test -e node_a` |
| Preview the UI on a PC, no hardware | `python tools/ui_preview.py` → http://localhost:8765 |

The UI lives in `firmware/web/`. It is packed into `web_ui.h` automatically before every build, so edit the files in `web/`, never `web_ui.h`.

More detail:
- [docs/architecture.md](docs/architecture.md): how the firmware is organised and how a message travels
- [docs/security.md](docs/security.md): threat model and how each attack is stopped
- [docs/protocol.md](docs/protocol.md): encrypted frame format and WebSocket API
- [docs/lora.md](docs/lora.md): LoRa frequency rules, setup and AT commands
- [hardware/README.md](hardware/README.md): Groundwave Node v1 hardware design

### Arduino IDE

1. Install the **esp32** board package (Espressif) and select **ESP32 Dev Module**.
2. Install the libraries **ESPAsyncWebServer** and **AsyncTCP** (both by *ESP32Async*), and **ArduinoJson 6.x**.
3. Open `firmware/Groundwave/Groundwave.ino` and upload it to both boards.
4. On the second board, open ⚙ Settings and swap the addresses (this node `2`, other node `1`), or set `DEFAULT_NODE_ADDR` / `DEFAULT_PEER_ADDR` in `config.h` before uploading.
5. For LoRa, set `#define TRANSPORT TRANSPORT_LORA` in `config.h`.

## Troubleshooting

| Symptom | Fix |
|---|---|
| Other node shows **Offline** | Both nodes need the same network ID and channel, with addresses swapped. Check ⚙ Settings or `/status` on each. |
| Messages show **Waiting for …** | The other node is out of range or off. They're delivered automatically when it's back. |
| Phone keeps leaving the Wi-Fi | Android: tap **Use network as is** in the "no internet" prompt. Turn off "switch to mobile data automatically". |
| Page won't open | Browse to `http://192.168.4.1` (plain http, not https). |
| Forgot the Wi-Fi password | Hold BOOT for 5 s (factory reset), or `/factory` over USB. |
| LoRa: nothing arrives | Check the RX/TX wiring (GPIO17 ← module TXD, GPIO16 → module RXD) and the antenna. Check the module with `/at AT` in the USB console ([docs/lora.md](docs/lora.md)). |

## Limitations

- **The chat page is plain HTTP inside the Wi-Fi.** Anyone who knows your Wi-Fi password can join and read it, so treat that password like a room key. The radio link between nodes is always encrypted.
- **Two nodes only.** The design is 1-to-1, not a mesh.
- **History lives in RAM.** A node restart clears it, though undelivered messages are retried until then.
- **LoRa duty cycle.** In regions with duty-cycle limits (e.g. EU 868 MHz), keep range tests short.

## Roadmap

Group chat with per-device keys for more than two nodes, a small OLED + keyboard node, history saved to flash, OTA firmware updates.

## Credits and license

Groundwave is designed and built by **Arafat Ul Islam** ([@arafatsec](https://github.com/arafatsec)).

**Thanks to [SciCraft](https://github.com/SciCraft9)**, whose open-source [Offline_Messenger](https://github.com/SciCraft9/Offline_Messenger) was the starting point for this project. Groundwave's firmware and hardware have since been redesigned from scratch. See [CREDITS.md](CREDITS.md).

Released under the [MIT License](LICENSE).
