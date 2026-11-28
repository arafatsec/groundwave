# Hardware

Build **two** nodes.

## Minimum (ESP-NOW mode)

| Qty | Part | Notes |
|---|---|---|
| 1 | ESP32 dev board (ESP32-WROOM-32, "ESP32 Dev Module") | any board with USB; tested with CH343 USB-serial boards |
| 1 | USB cable (data, not charge-only) or 5 V power bank | |

That's all: the radio is built into the ESP32.

## LoRa mode (long range)

| Qty | Part | Notes |
|---|---|---|
| 1 | REYAX RYLR998 (868/915 MHz) or RYLR498 (490 MHz) | **3.3 V only**; pick the band that is legal in your country |
| 1 | Matching antenna | attach before powering the module |
| 1 | 470 µF electrolytic + 100 nF ceramic | across the module's VDD/GND, close to the module |

## Optional (both modes)

| Qty | Part | Notes |
|---|---|---|
| 1 | RGB LED, common anode + 3 × 220–330 Ω | status: blue = sent, green = received, red = failed |
| 1 | Active buzzer | beeps on incoming messages (can be turned off in Settings) |
| 1 | 1–10 µF capacitor ESP32 EN → GND | cleaner cold boot |
| 1 | 18650 cell + TP4056 charger + MT3608 boost | battery power |

## Pin map

| Function | ESP32 GPIO | Connects to |
|---|---|---|
| LoRa UART TX2 | 16 | RYLR998 pin 3 (RXD) |
| LoRa UART RX2 | 17 | RYLR998 pin 4 (TXD) |
| LoRa power | 3V3 / GND | RYLR998 pin 1 (VDD) / pin 5 (GND) |
| LED red / green / blue | 23 / 22 / 21 | LED legs via resistors, common anode to 3V3 |
| Buzzer | 33 | buzzer +, buzzer − to GND |
| BOOT button | 0 | on-board; hold 5 s = factory reset |

Pins are defined in [`firmware/OfflineMessenger/config.h`](../firmware/OfflineMessenger/config.h). Schematics: [schematics/schematic_diagrams.pdf](schematics/schematic_diagrams.pdf). Wiring, power and RF background: [docs/lora-rylr998-design-notes.md](../docs/lora-rylr998-design-notes.md).
