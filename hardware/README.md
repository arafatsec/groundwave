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
| Battery monitor | GPIO35 | Battery + via 100 k / 100 k divider | On the carrier PCB (J8); shown in the app, console and e-paper |
| E-paper SPI clock | GPIO18 | Display CLK | Carrier J9 (JST-PH 8-pin) |
| E-paper SPI data | GPIO23 | Display DIN (MOSI) | |
| E-paper CS / DC / RST | GPIO26 / GPIO4 / GPIO14 | Display CS, DC, RST | |
| E-paper BUSY | GPIO13 | Display BUSY | Pulled down in firmware, so a node without a panel never hangs |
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
| 1 | 1.54″ e-paper module, 200 × 200, SPI (SSD1681, e.g. Waveshare / GoodDisplay GDEY0154D67) | Status screen: Wi-Fi QR, link, battery, last message, SOS | 1,200–1,600 |
| 1 | CN3791 MPPT solar charger board (set for 6 V panels, 4.2 V output) | Solar charging of the 1S pack | 250–350 |
| 1 | 5 V boost converter (MT3608 class, ≥ 1 A) | Battery → 5 V for the carrier (J7) | 80–150 |
| 1 | ETFE sticker solar panel, 66 × 44 mm, 5–6 V | Built into the front cover; trickle charge | 300–500 |
| 2 | 18650 Li-ion cells, protected | ~6,000 mAh battery | 600–800 |
| 1 | 6 V external solar panel, 5–6 W (through the PG7 gland) | Main off-grid charging | 900–1,300 |
| 1 | 3D-printed enclosure ([enclosure/](enclosure/)) + PG7 gland, inserts, screws | Weather protection | 300–500 |

Costs are estimates from typical Bangladesh retail prices; confirm with supplier quotes.

## Display and solar

- **E-paper status screen** (1.54″, behind the window in the cover). It keeps its image with no power, so it adds almost nothing to the budget: about 5 mA for 1–2 s per refresh, at most one refresh every 4 s and only when something changed. It shows a **Wi-Fi QR code** (scan to join the node, no typing), the peer's status and signal, battery level, unread count and the last message, and switches to a full-screen **SOS** alert. Text is ASCII only; Bangla text shows as `?` on the screen (the phone UI shows it correctly).
- **Charging:** the built-in sticker panel and the external panel connect in parallel to the CN3791 MPPT charger (add a Schottky diode in series with each panel). The charger feeds the 18650 pack; a 5 V boost board powers the carrier through J7.
- **The sticker panel is a top-up, not the main supply.** 66 × 44 mm of cells gives about 0.4–0.5 W in full sun, roughly 1.5 Wh on a good day in Bangladesh. That stretches standby, keeps the battery alive in storage and lets the node recover from empty, but continuous operation needs the external panel.

## Power budget

Estimates; field measurements will replace them.

| Load | Average | Per day |
|---|---|---|
| ESP32, Wi-Fi hotspot always on, ESP-NOW | 100–150 mA at 5 V (≈ 0.6 W) | ≈ 14 Wh |
| LoRa transmit peaks (when fitted) | short 140 mA bursts | small |
| E-paper | ≈ 0 between refreshes | < 0.1 Wh |

- **Battery:** 2 × 3,000 mAh at 3.7 V ≈ 22 Wh, about 18 Wh usable after the boost converter: **about one day** with no sun.
- **Solar:** the built-in panel adds ≈ 1.5 Wh/day. For indefinite operation with the hotspot always on, use a **5–6 W external panel** (≈ 15–20 Wh/day at Bangladesh's 4–5 peak sun hours). A low-power standby mode (hotspot off until a button press or an incoming message) is on the roadmap and would let the small panel carry much more of the load.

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
