# Groundwave Node v1 hardware

A Groundwave node is an ESP32 board plus optional parts. **Two bare ESP32 boards are enough to chat** (ESP-NOW mode). Everything below turns a board into a field node: long range, days on battery, visible and audible status, and an emergency button.

![Groundwave Node v1 wiring](groundwave-node-wiring.svg)

## Pin map

Groundwave Node v2 (carrier PCB v2). Strapping pins (GPIO 0, 2, 5, 12, 15) are used only where the attached part holds them at their safe boot level. Defined in [`firmware/Groundwave/config.h`](../firmware/Groundwave/config.h).

| Function | ESP32 pin | Connects to | Notes |
|---|---|---|---|
| LoRa SPI SCK / MISO / MOSI | GPIO2 / GPIO18 / GPIO17 | Ra-01SH SCK, MISO, MOSI | SX1262 on VSPI through the GPIO matrix |
| LoRa NSS / RESET | GPIO5 / GPIO4 | Ra-01SH NSS, RESET | |
| LoRa DIO1 / BUSY | GPIO16 / GPIO15 | Ra-01SH DIO1, BUSY | DIO1 = packet sent/received interrupt |
| LoRa antenna | — | U.FL on the carrier → pigtail → SMA on the top wall | Fit the antenna before transmitting |
| Microphone | GPIO26 BCLK, GPIO25 WS, GPIO33 data | INMP441 I2S microphone | Cover harness J10 |
| Speaker | GPIO26 BCLK, GPIO25 WS, GPIO27 data | MAX98357A I2S amplifier + 23 mm speaker | Plays voice and every status sound (replaces the buzzer) |
| TALK button | GPIO39 | Push button to GND | 10 k pull-up R6; hold to talk |
| SOS button | GPIO32 | Push button to GND | Internal pull-up; hold 2 s to send SOS |
| Status LED | GPIO14 | WS2812 / SK6812 DIN | 330 Ω in series |
| E-paper SPI | GPIO19 CLK, GPIO21 DIN, GPIO23 CS, GPIO22 DC | Display | Own HSPI bus, carrier J9 |
| E-paper RST / BUSY | GPIO13 / GPIO12 | Display RST, BUSY | BUSY is low when idle, as GPIO12 needs at boot |
| Battery monitor | GPIO35 | Battery + via 100 k / 100 k divider | Carrier J8 |
| GPS (reserved) | GPIO34 | GPS module TX | Receive only; for location in SOS (roadmap) |
| Factory reset | GPIO0 | On-board BOOT button | Hold 5 s while running |
| Power in | 5V / VIN, GND | Boost converter 5 V output (J7) | Also feeds the speaker amplifier |

## Long-range radio and voice

- **Radio:** Ai-Thinker **Ra-01SH** (Semtech SX1262, 803–930 MHz, up to +22 dBm), soldered to the carrier and driven directly over SPI. Three range presets trade speed for distance; both nodes must use the same one (`/preset 0|1|2`):

  | Preset | LoRa setting | Best for | Voice |
  |---|---|---|---|
  | 0 Long range | SF11, 125 kHz | Text and SOS over the longest distance | Voice messages (Codec2 700 bit/s), slow |
  | 1 Balanced (default) | SF9, 125 kHz | Everyday use | Voice messages (1200 bit/s) in a few seconds |
  | 2 Fast | SF7, 250 kHz | Shorter links | Live push-to-talk (1300 bit/s) |

  Default transmit power is 14 dBm (25 mW); `/power` raises it up to 22 dBm within the limit IUBAT obtains from BTRC.
- **Push-to-talk:** hold TALK, speak, release. Speech is compressed with Codec2 and encrypted like any message. Over ESP-NOW or the fast preset it plays on the other node as you speak; otherwise it arrives as a voice message a few seconds later, and waits for the other node if it is offline. Phones play voice messages in the chat; recording from a phone is not possible over plain HTTP, so voice is recorded on the node.
- **Range** (estimates for flat terrain with trees; field tests will replace them): text and SOS 2–5 km handheld, 8–15 km with a rooftop antenna; voice messages 1–3 km / 4–8 km; live voice 0.5–2 km / 2–5 km. Multi-hop relay (roadmap) extends all of them.

## Status signals

The LED and the speaker report events with distinct patterns, readable in the dark or by ear:

| Event | LED | Sound |
|---|---|---|
| Node started | blue, two blinks | two rising beeps |
| Message received | green | rising two-note chirp |
| Message delivered | cyan | silent |
| Message failed | red | falling two notes |
| SOS sent | red, three blinks | three high beeps |
| **SOS received** | red/orange flashing | **alternating alarm**, interrupts everything else |
| Factory reset | purple | falling three notes |

Status sounds can be switched off in ⚙ Settings (voice still plays); the LED always works.

## Parts list (per node)

| Qty | Part | Purpose | Est. cost (৳) |
|---|---|---|---|
| 1 | ESP32 DevKit (ESP32-WROOM-32) | Processor, Wi-Fi hotspot, ESP-NOW | 700–900 |
| 1 | Ai-Thinker Ra-01SH (SX1262) LoRa module + U.FL-SMA pigtail + 868 MHz antenna | Long-range link | 900–1,400 |
| 1 | INMP441 I2S microphone + MAX98357A I2S amplifier + 23 mm 8 Ω speaker | Push-to-talk voice and status sounds | 700–1,000 |
| 1 | 12 mm momentary push button (TALK) + 10 k resistor | Push-to-talk | 80–120 |
| 1 | 470 µF electrolytic + 100 nF ceramic capacitor | LoRa supply decoupling | 30 |
| 1 | WS2812B / SK6812 LED (single) + 330 Ω | Status light | 40 |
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
| LoRa | + Ra-01SH (SX1262) | several km | 866–868 MHz (Bangladesh, approval through IUBAT/BTRC) |

See [docs/lora.md](../docs/lora.md) for LoRa setup and frequency rules.

## Build notes

- Fit the antenna before powering a LoRa module; transmitting without one can damage it.
- Keep the LoRa antenna away from the ESP32's own antenna and from the battery.
- Put the node high up (a shelter roof, a mast): height adds more range than power does.
- One common ground for every part.
