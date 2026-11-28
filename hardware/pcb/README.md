# Groundwave Carrier v1 PCB

**Groundwave · Research by Miyan Research Institute, IUBAT**

A 60 × 74 mm two-layer carrier board. The ready-made modules (ESP32 DevKitC and REYAX RYLR998) plug into sockets, and everything else is through-hole, so it can be assembled with a basic soldering iron. It mounts on three standoffs inside the [Groundwave enclosure](../enclosure/README.md).

![Carrier board, top](out/board-top.png)

## The complete pack

| File | What it is |
|---|---|
| [`out/groundwave-carrier-gerbers.zip`](out/groundwave-carrier-gerbers.zip) | **Order the board with this file** (JLCPCB, PCBWay, etc.) |
| [`out/groundwave-carrier-schematic.pdf`](out/groundwave-carrier-schematic.pdf) | Schematic |
| [`out/bom.csv`](out/bom.csv) | Bill of materials |
| [`out/board-top.png`](out/board-top.png), [`out/board-bottom.png`](out/board-bottom.png) | 3D renders |
| [`out/drc.rpt`](out/drc.rpt), [`out/erc.rpt`](out/erc.rpt) | Design-rule and electrical checks (DRC: 0 violations, 0 unconnected) |
| `groundwave-carrier.kicad_pro / .kicad_sch / .kicad_pcb` | KiCad project, editable in KiCad 9 or 10 |
| [`generate_pcb.py`](generate_pcb.py) | Source: one netlist generates the schematic, layout, checks and all outputs |

Regenerate everything after a change (KiCad's own Python provides `pcbnew`):

```powershell
& "$env:LOCALAPPDATA\Programs\KiCad\10.0\bin\python.exe" hardware/pcb/generate_pcb.py
```

## Ordering

Upload the Gerber zip and use these settings: 2 layers, 1.6 mm, any colour, HASL finish. Leave everything else at default. Five boards typically cost a few US dollars plus shipping.

## Circuit

| Block | Parts | Connects |
|---|---|---|
| ESP32 DevKitC | J1, J2 (2 × 19 sockets, rows 25.4 mm apart) | Plug in with USB toward the board's notched end |
| LoRa radio | U2 (1 × 5 socket), C1 470 µF + C2 100 nF | VDD=3V3, RXD←GPIO17, TXD→GPIO16, GND |
| Power in | J7, D1 1N5819 | 5 V from the charger/boost module → Schottky → DevKit VIN; USB can be plugged in at the same time |
| Battery monitor | J8, R3/R4 100 k / 100 k | Battery voltage ÷ 2 → GPIO35 (ADC) |
| Status LED | J3, R1 330 Ω | WS2812 DIN ← GPIO27, 3V3, GND |
| Buzzer | J4, R2 100 Ω | GPIO25 → piezo |
| SOS button | J5 | GPIO32 to GND (internal pull-up) |
| GPS (reserved) | J6 | 3V3, ESP TX GPIO33, ESP RX GPIO34, GND |
| E-paper display | J9 (JST-PH 8-pin) | 3V3, GND, DIN←GPIO23, CLK←GPIO18, CS←GPIO26, DC←GPIO4, RST←GPIO14, BUSY→GPIO13 |

All off-board parts use **JST-PH 2.0 mm** connectors, so the cover (LED, buzzer, button) unplugs from the board.

## Assembly order

1. Resistors R1–R4 and diode D1 (stripe = cathode, toward "K").
2. C2, then C1 (long leg = +, marked on the silkscreen).
3. JST connectors J3–J9, then the pin sockets J1, J2 and U2.
4. Check with a multimeter that 3V3 and GND are **not** shorted, then plug in the DevKit and the RYLR998.

## Before ordering: verify against your parts

- **ESP32 DevKitC:** the footprint assumes the 38-pin DevKitC V4 pinout with rows 25.4 mm apart. Some clones use 22.86 mm rows or a different pin order; measure yours and change `DEVKIT_ROW_*` / `J1_PINS` in `generate_pcb.py` if needed.
- **RYLR998:** pin order VDD, NRST, RXD, TXD, GND (REYAX standard).
- This is v1 of the board and has not been fabricated yet. Order a small batch first.
