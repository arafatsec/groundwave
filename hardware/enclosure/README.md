# Groundwave Node v1 enclosure

Weather-sealed, wall- or pole-mounted case for the [Groundwave Node v1](../README.md). **146 × 86 × 50 mm.**

![Exploded view](renders/exploded.png)

| Assembled | Inside layout |
|---|---|
| ![Assembled](renders/assembled.png) | ![Base inside](renders/base-inside.png) |

## Files

| File | Print in | Notes |
|---|---|---|
| [`stl/groundwave-base.stl`](stl/groundwave-base.stl) | PETG or ASA | Print floor-down, no supports |
| [`stl/groundwave-lid.stl`](stl/groundwave-lid.stl) | PETG or ASA | Print **top-down** (flip in the slicer), supports only for the logo if your slicer asks |
| [`stl/groundwave-gasket.stl`](stl/groundwave-gasket.stl) | TPU 95A | Flat, no supports |
| [`groundwave_enclosure.py`](groundwave_enclosure.py) | | Parametric source: change any dimension and re-run |

Regenerate after changing parameters (`pip install manifold3d numpy matplotlib`):

```bash
python hardware/enclosure/groundwave_enclosure.py
```

## Print settings

Use PETG or ASA outdoors; PLA softens in the sun. Layer height 0.2 mm, 4 walls, 5 top/bottom layers, 25–30 % infill.

## Features

- **Lid:** 16 mm panel-mount SOS button inside a raised guard ring with a finger notch (hard to press by accident), a 5 mm LED window, and a raised Groundwave wave mark.
- **Bottom wall** (faces down when mounted): USB opening for the ESP32 and a 12.6 mm hole for a PG7 cable gland (solar panel cable).
- **Top wall:** 6.6 mm hole for an SMA bulkhead antenna connector, so the antenna points up.
- **Side wall:** 3 × 3 buzzer grille; cover it inside with an adhesive acoustic vent membrane to keep water out.
- **Inside:** ESP32 end cradles (the header pins hang free), a battery-holder footprint with two countersunk M3 holes, and locating fences for the LoRa module and the charger.
- **Mounting:** slotted tabs at both ends for screws or cable ties around a pole.

## Hardware to assemble

| Qty | Part |
|---|---|
| 4 | M3 heat-set inserts (≤ 4.2 mm OD, ~5.7 mm long) pressed into the corner bosses |
| 4 | M3 × 16 mm screws (lid) |
| 2 | M3 × 8 mm countersunk screws + nuts (battery holder) |
| 1 | PG7 cable gland |
| 1 | 16 mm momentary panel-mount push button (SOS) |
| 1 | SMA bulkhead to u.FL pigtail (LoRa antenna) |

Fit the TPU gasket between base and lid, then tighten the four screws evenly. Measure your actual parts before printing: ESP32 boards and battery holders vary by a few millimetres. Adjust the `ESP32`, `BATTERY` and other layout parameters at the top of the script.
