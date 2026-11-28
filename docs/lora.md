# LoRa setup

LoRa mode gives Groundwave several kilometres of range per hop using a REYAX RYLR998 module on the ESP32's UART2. Wiring is in [hardware/README.md](../hardware/README.md).

## 1. Choose a legal frequency

Use only bands your country allows. For **Bangladesh**, the LoRa Alliance's regional parameters list **433.05–434.79 MHz** and **866–868 MHz** ([RP002](https://lora-alliance.org/wp-content/uploads/2020/11/RP_2-1.0.2.pdf)). The RYLR998 covers 868/915 MHz, so Groundwave defaults to **867 MHz**. Change `LORA_BAND_HZ` in [`config.h`](../firmware/Groundwave/config.h) for other regions. Commercial sale of radio equipment also needs national approval (in Bangladesh, from BTRC).

## 2. Flash the LoRa build

```bash
cd firmware
pio run -e lora_a -t upload     # node 1
pio run -e lora_b -t upload     # node 2
```

On first boot the firmware configures the module itself (`AT+ADDRESS`, `AT+NETWORKID`, `AT+BAND`) from the node's settings, and again whenever the address or network ID changes.

## 3. Check the module from the USB console

Open a serial monitor at 115200 baud and send AT commands through the firmware with `/at`:

| Command | Answer | Meaning |
|---|---|---|
| `/at AT` | `+OK` | Module is wired and responding |
| `/at AT+ADDRESS?` | `+ADDRESS=1` | Module address (matches the node address) |
| `/at AT+NETWORKID?` | `+NETWORKID=18` | Must be the same on both nodes; RYLR998 accepts 3–15 or 18 |
| `/at AT+BAND?` | `+BAND=867000000` | Operating frequency in Hz |
| `/at AT+PARAMETER?` | `+PARAMETER=9,7,1,12` | Spreading factor, bandwidth, coding rate, preamble |

The full command set is in the RYLR998 AT-command guide published by [REYAX](https://reyax.com/).

## 4. Test the link

Open the web UI's **signal scope** (the radar icon) and tap **ENGAGE**. Each reply shows both directions: how you hear the other node (▼) and how it hears you (▲). If one direction is much weaker, check that antenna and its connector.

## How Groundwave uses the module

- Every frame is AES-256-GCM encrypted first, then base64-encoded, because the module's AT interface carries text.
- A frame must fit the module's 240-character limit, so LoRa messages are limited to 140 bytes.
- The module accepts one `AT+SEND` at a time; the driver queues commands and waits for `+OK` before sending the next.
- Presence beacons are sent every 30 s (not 2 s as on ESP-NOW) to respect airtime.
