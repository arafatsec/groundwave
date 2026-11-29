# Groundwave Carrier v2 PCB

**Groundwave · Research by Miyan Research Institute, IUBAT**

A 60 × 74 mm two-layer carrier board. The ESP32 DevKitC plugs into sockets; the Ra-01SH LoRa module (2.0 mm pads) and the U.FL connector are the only SMD parts, and everything else is through-hole, so it can be assembled with a basic soldering iron. It mounts on three standoffs inside the [Groundwave enclosure](../enclosure/README.md).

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
| LoRa radio | U2 Ai-Thinker Ra-01SH (SX1262, SMD16, 2.0 mm pads), C1 470 µF + C2 100 nF, J11 U.FL | SCK←GPIO2, MISO→GPIO18, MOSI←GPIO17, NSS←GPIO5, RESET←GPIO4, DIO1→GPIO16, BUSY→GPIO15; the module switches its RF path from DIO2, so TXEN/RXEN stay open |
| Cover harness | J10 (1 × 9, 2.54 mm) | GND, 5 V, LED DIN (via R1 330 Ω ← GPIO14), speaker amp DIN←GPIO27, BCLK←GPIO26, WS←GPIO25, mic→GPIO33, SOS→GPIO32, 3V3 |
| TALK button | J5, R6 10 k pull-up | GPIO39 to GND |
| Power in | J7, D1 1N5819 | 5 V from the boost board → Schottky → DevKit VIN and the speaker amplifier; USB can be plugged in at the same time |
| Battery monitor | J8, R3/R4 100 k / 100 k | Battery voltage ÷ 2 → GPIO35 (ADC) |
| GPS (reserved) | J6 | 3V3, ESP RX GPIO34, GND |
| E-paper display | J9 (JST-PH 8-pin) | 3V3, GND, DIN←GPIO21, CLK←GPIO19, CS←GPIO23, DC←GPIO22, RST←GPIO13, BUSY→GPIO12 |

Routing: every cover signal runs straight up from its DevKit pin to J10. The radio's seven signals drop through vias just inside the module and fan out on the back layer, each at its own level, so no two runs cross.

**First-module check:** before ordering a batch, confirm on one Ra-01SH that it transmits with TXEN/RXEN open (the datasheet shows DIO2 driving the RF switch). If your module revision needs them, bridge TXEN to DIO2 and drive RXEN from a spare GPIO.

Off-board parts plug in (2.54 mm headers and the JST-PH display connector), so the cover with its SOS button, LED, microphone and speaker unplugs from the board with one cable.

## Assembly order

1. The Ra-01SH (U2) and the U.FL connector (J11) first: they are SMD and easiest on a bare board.
2. Resistors R1, R3, R4, R6 and diode D1 (stripe = cathode, toward "K").
3. C2, then C1 (long leg = +, marked on the silkscreen).
4. Headers J5–J10, then the pin sockets J1 and J2.
5. Check with a multimeter that 3V3 and GND are **not** shorted, connect the antenna pigtail, then plug in the DevKit.

## Before ordering: verify against your parts

- **ESP32 DevKitC:** the footprint assumes the 38-pin DevKitC V4 pinout with rows 25.4 mm apart. Some clones use 22.86 mm rows or a different pin order; measure yours and change `DEVKIT_ROW_*` / `J1_PINS` in `generate_pcb.py` if needed.
- **Ra-01SH:** 17 × 16 mm, 16 pads on 2.0 mm pitch, same pin positions as the Ra-01 (KiCad footprint `RF_Module:Ai-Thinker-Ra-01-LoRa`).
- This is v1 of the board and has not been fabricated yet. Order a small batch first.
