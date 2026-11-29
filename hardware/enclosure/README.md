# Groundwave Node v1 enclosure

**Groundwave · Research by Miyan Research Institute, IUBAT**

A calm, consumer-grade case for the [Groundwave Node v1](../README.md): soft continuous radii, a two-tone chalk and charcoal finish, and a front with nothing on it but what matters in an emergency. **146 × 86 × 50 mm**, 3D-printable, weather-sealed.

![Groundwave Node](renders/hero.png)

| Back | Exploded |
|---|---|
| ![Back](renders/back.png) | ![Exploded](renders/exploded.png) |

## Full assembly

The carrier PCB (real KiCad 3D model), ESP32 DevKitC, Ra-01SH SX1262 LoRa module with its antenna pigtail, 2 × 18650 cells and the solar charger, all in place:

| Inside | Exploded |
|---|---|
| ![Inside](renders/assembly-open.png) | ![Assembly](renders/assembly-exploded.png) |

Regenerate with `python hardware/enclosure/assembly_render.py` (needs `trimesh` and the KiCad export `hardware/pcb/out/groundwave-carrier.glb`).

## Design

- **Front:** no visible fasteners. From the bottom: a flush red **SOS** button in a recessed well beside the speaker grille (23 mm speaker for push-to-talk and status sounds), the pill-shaped status light bar (LED and buzzer share a closed cavity behind it, with six small sound ports), the framed **1.54″ e-paper** window, the inlaid *groundwave* wordmark and a 0.8 mm recess for a **66 × 44 mm sticker solar panel** whose lead passes straight through the cover.
- **Back:** keyhole wall mounts (the node hangs on two screws and slides down to lock), screws hidden in counterbores, and the engraved line *Research by Miyan Research Institute, IUBAT*.
- **Edges:** an 18 mm corner radius and 7 mm soft edges on the back and the face; the split line sits where the two colours meet.
- **Ports** on the bottom (USB, solar cable gland) and the top (antenna) keep rain off them.

## Files

| Part | File | Material | Colour | Print orientation |
|---|---|---|---|---|
| Body | [`stl/groundwave-body.stl`](stl/groundwave-body.stl) | PETG or ASA | Charcoal | Back face down |
| Front cover | [`stl/groundwave-cover.stl`](stl/groundwave-cover.stl) | PETG or ASA | Chalk; swap to charcoal for the last 0.6 mm (wordmark inlay) | Face down on a smooth plate |
| Gasket | [`stl/groundwave-gasket.stl`](stl/groundwave-gasket.stl) | TPU 95A | Black | Flat |
| SOS cap | [`stl/groundwave-sos-cap.stl`](stl/groundwave-sos-cap.stl) | PETG | Signal red | Top down |

**Wordmark and back text:** both are 0.6 mm deep engravings. Print them as a colour inlay (a filament change at that layer), or leave them plain and fill with paint.

Settings: 0.2 mm layers (0.12 mm for the cover face), 4 walls, 25–30 % infill. Print the cover face-down on a textured PEI sheet for a matte finish.

## Assembly hardware

| Qty | Part |
|---|---|
| 4 | M3 heat-set inserts (4.2 mm hole, ~5.7 mm long) in the cover pillars |
| 4 | M3 × 40 mm screws from the back |
| 2 | M3 × 8 mm countersunk screws + nuts (battery holder) |
| 1 | 16 mm momentary panel-mount button (SOS cap presses on) |
| 1 | PG7 cable gland · 1 SMA bulkhead-to-u.FL pigtail |
| 1 | 12 mm piezo + WS2812 LED in the cavity behind the light bar |
| 1 | 1.54″ e-paper module (48 × 33 mm board) pressed into the frame behind the window; 0.5 mm clear acrylic in front is optional |
| 1 | 66 × 44 mm ETFE sticker solar panel (sticks into the recess; seal the lead hole with silicone) |

Measure your ESP32 board and battery holder before printing (they vary by a few mm) and adjust the parameters at the top of [`groundwave_enclosure.py`](groundwave_enclosure.py).

```bash
pip install manifold3d numpy matplotlib
python hardware/enclosure/groundwave_enclosure.py   # regenerates STLs and renders
```
