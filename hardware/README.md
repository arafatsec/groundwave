# Groundwave Node v1 hardware

A Groundwave node is an ESP32 board plus optional parts. **Two bare ESP32 boards are enough to chat** (ESP-NOW mode). Everything below turns a board into a field node: long range, days on battery, visible and audible status, and an emergency button.

![Groundwave Node v1 wiring](groundwave-node-wiring.svg)

## Pin map

All signal pins avoid the ESP32 strapping pins (GPIO 0, 2, 5, 12, 15), so nothing attached can stop the board from booting. Defined in [`firmware/Groundwave/config.h`](../firmware/Groundwave/config.h).

| Function | ESP32 pin | Connects to | Notes |
|---|---|---|---|
| LoRa UART TX | GPIO17 (TX2) | LoRa module RXD | 115200 8N1 |
| LoRa UART RX | GPIO16 (RX2) | LoRa module TXD | |
| LoRa power | 3V3, GND | LoRa module VDD, GND | **3.3 V only**; 470 µF + 100 nF across VDD–GND at the module |
| Status LED | GPIO27 | WS2812 / SK6812 DIN | 330 Ω in series; LED VCC to 3V3 |
| Buzzer | GPIO25 | Passive piezo (+) | 100 Ω in series; piezo (−) to GND |
| SOS button | GPIO32 | Push button to GND | Internal pull-up; hold 2 s to send SOS |
| Factory reset | GPIO0 | On-board BOOT button | Hold 5 s while running |
| GPS (reserved) | GPIO34 RX, GPIO33 TX | GPS module TX, RX | For location in SOS (roadmap) |
| Battery monitor | GPIO35 | Battery + via 100 k / 100 k divider | On the carrier PCB (J8) |
| Power in | 5V / VIN, GND | Charger + boost module 5 V output | |

## Status signals

The LED and buzzer report events with distinct patterns, readable in the dark or by ear:

| Event | LED | Sound |
|---|---|---|
| Node started | blue, two blinks | two rising beeps |
| Message received | green | rising two-note chirp |
| Message delivered | cyan | silent |
| Message failed | red | falling two notes |
| SOS sent | red, three blinks | three high beeps |
| **SOS received** | red/orange flashing | **alternating alarm**, interrupts everything else |
| Factory reset | purple | falling three notes |

The buzzer can be switched off in ⚙ Settings; the LED always works.

## Parts list (per node)

| Qty | Part | Purpose | Est. cost (৳) |
|---|---|---|---|
| 1 | ESP32 DevKit (ESP32-WROOM-32) | Processor, Wi-Fi hotspot, ESP-NOW | 700–900 |
| 1 | REYAX RYLR998 LoRa module + 868 MHz antenna | Long-range link (optional) | 1,800–2,200 |
| 1 | 470 µF electrolytic + 100 nF ceramic capacitor | LoRa supply decoupling | 30 |
| 1 | WS2812B / SK6812 LED (single) + 330 Ω | Status light | 40 |
| 1 | Passive piezo buzzer + 100 Ω | Status sounds | 40 |
| 1 | Momentary push button, panel mount | SOS | 60 |
| 1 | 1-cell Li-ion charger + 5 V boost module (power-bank type, solar input) | Charging and 5 V supply | 250–350 |
| 2 | 18650 Li-ion cells, protected | ~6,000 mAh battery | 600–800 |
| 1 | 6 V solar panel, 2–3 W | Off-grid charging | 500–700 |
| 1 | 3D-printed enclosure ([enclosure/](enclosure/)) + PG7 gland, inserts, screws | Weather protection | 300–500 |

Costs are estimates from typical Bangladesh retail prices; confirm with supplier quotes.

## Power budget

The ESP32 with its Wi-Fi hotspot running draws roughly 100–150 mA at 5 V; a LoRa transmit adds short peaks of about 140 mA. With two 3,000 mAh cells, expect **one to two days** without sun, and indefinite operation with a 2–3 W panel in normal daylight. Measured figures from the field pilot will replace these estimates.

## Radio choice

| Mode | Hardware | Range (line of sight) | Band |
|---|---|---|---|
| ESP-NOW (default) | ESP32 only | about 100–200 m | 2.4 GHz |
| LoRa | + RYLR998 | several km | 866–868 MHz (Bangladesh) |

See [docs/lora.md](../docs/lora.md) for LoRa setup and frequency rules.

## Build notes

- Fit the antenna before powering a LoRa module; transmitting without one can damage it.
- Keep the LoRa antenna away from the ESP32's own antenna and from the battery.
- Put the node high up (a shelter roof, a mast): height adds more range than power does.
- One common ground for every part.
