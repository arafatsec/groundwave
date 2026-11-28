"""Full Groundwave Node v1 assembly: carrier PCB + modules + battery inside the enclosure.

    python hardware/enclosure/assembly_render.py

Uses the real KiCad 3D export of the carrier board (hardware/pcb/out/groundwave-carrier.glb,
regenerate with `kicad-cli pcb export glb`) and dimensionally modelled modules:
ESP32 DevKitC on its sockets, RYLR998 LoRa standing in its socket, 2 x 18650 cells in
holders, and the charger/boost module, plus the cables between them.
Requires: pip install manifold3d numpy matplotlib trimesh
"""
import os

import numpy as np
import trimesh
from manifold3d import Manifold

import groundwave_enclosure as E

HERE = os.path.dirname(os.path.abspath(__file__))
GLB = os.path.join(HERE, "..", "pcb", "out", "groundwave-carrier.glb")
BOARD_H = 74.0
PCB_Z = E.FLOOR + E.PCB_STANDOFF          # underside of the carrier board
SOCKET_TOP = PCB_Z + 1.6 + 8.5            # where plug-in modules sit


def box(x0, y0, z0, x1, y1, z1):
    return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))


def cyl_x(x0, y, z, length, d):
    return Manifold.cylinder(length, d / 2, d / 2, 48).rotate((0, 90, 0)).translate((x0, y, z))


def wire(points, d=1.6):
    """Cable as a chain of hulled spheres through the given points."""
    balls = [Manifold.sphere(d / 2, 16).translate(p) for p in points]
    return E.union([Manifold.batch_hull([a, b]) for a, b in zip(balls, balls[1:])])


def pcb_parts():
    """KiCad GLB -> list of ((verts, tris), colour) in enclosure coordinates."""
    scene = trimesh.load(GLB)
    groups = {}
    for name, g in scene.geometry.items():
        mats = [n for n in scene.graph.geometry_nodes.get(name, [])] or [None]
        for node in mats:
            T = scene.graph.get(node)[0] if node else np.eye(4)
            v = trimesh.transform_points(g.vertices, T) * 1000.0
            try:
                c = np.asarray(g.visual.material.baseColorFactor[:3], dtype=float)
                c = c / 255.0 if c.max() > 1.0 else c
            except Exception:
                c = np.array([0.5, 0.5, 0.5])
            key = "#%02x%02x%02x" % tuple(int(round(x * 255)) for x in np.clip(c, 0, 1))
            # glTF (x, up, kicad_y) -> enclosure (x, y, z)
            ve = np.column_stack([E.PCB_X0 + v[:, 0], E.PCB_Y0 + (BOARD_H - v[:, 2]), PCB_Z + v[:, 1]]).astype(np.float32)
            groups.setdefault(key, []).append((ve, np.asarray(g.faces, dtype=np.uint32)))
    parts = []
    for colour, meshes in groups.items():
        off, vs, ts = 0, [], []
        for v, t in meshes:
            vs.append(v)
            ts.append(t + off)
            off += len(v)
        parts.append(((np.vstack(vs), np.vstack(ts)), colour))
    return parts


def devkit():
    """ESP32 DevKitC V4 (54.4 x 27.9 mm) on its sockets, USB toward the bottom wall."""
    x0, cy, z = E.PCB_X0 + 0.6, E.PCB_Y0 + 37.0, SOCKET_TOP
    board = box(x0, cy - 13.95, z, x0 + 54.4, cy + 13.95, z + 1.6)
    mod_x = x0 + 33.0
    module_pcb = box(mod_x, cy - 9.0, z + 1.6, mod_x + 25.5, cy + 9.0, z + 2.4)
    shield = box(mod_x + 0.5, cy - 8.0, z + 2.4, mod_x + 18.5, cy + 8.0, z + 5.0)
    antenna = box(mod_x + 19.5, cy - 7.0, z + 2.4, mod_x + 24.5, cy + 7.0, z + 2.45)
    usb = box(x0 - 0.8, cy - 3.75, z + 1.6, x0 + 5.0, cy + 3.75, z + 4.2)
    chips = box(x0 + 13.0, cy - 2.5, z + 1.6, x0 + 18.0, cy + 2.5, z + 2.5) + \
        box(x0 + 7.0, cy + 5.0, z + 1.6, x0 + 13.5, cy + 8.5, z + 3.2)          # USB-UART + regulator
    buttons = box(x0 + 3.0, cy - 12.0, z + 1.6, x0 + 6.5, cy - 8.5, z + 3.0) + \
        box(x0 + 3.0, cy + 8.5, z + 1.6, x0 + 6.5, cy + 12.0, z + 3.0)
    return [(board, "#16181c"), (module_pcb, "#1f2b3a"), (shield, "#c9ccd1"), (antenna, "#b8862b"),
            (usb, "#d4d6da"), (chips, "#0e0f12"), (buttons, "#2a2c30")]


def lora():
    """REYAX RYLR998 standing in its 5-pin socket (board 27.6 x 15.6 mm)."""
    cx, y, z = E.PCB_X0 + 45.08, E.PCB_Y0 + 14.0, SOCKET_TOP
    board = box(cx - 7.8, y - 0.5, z, cx + 7.8, y + 0.5, z + 27.6)
    shield = box(cx - 6.5, y + 0.5, z + 3.0, cx + 6.5, y + 2.7, z + 17.0)
    ufl = Manifold.cylinder(1.2, 1.2, 1.2, 24).rotate((-90, 0, 0)).translate((cx + 4.0, y + 0.5, z + 23.5))
    return [(board, "#16355c"), (shield, "#c9ccd1"), (ufl, "#d8b45a")]


def batteries():
    x0, x1 = E.WALL + E.BATTERY["x"], E.WALL + E.BATTERY["x"] + E.BATTERY["l"]
    parts = []
    for yc in (E.WALL + 2 + 10.5, E.WALL + 2 + 31.5):
        holder = box(x0, yc - 10.5, E.FLOOR, x1, yc + 10.5, E.FLOOR + 10.0) - \
            box(x0 + 2.0, yc - 9.3, E.FLOOR + 1.5, x1 - 2.0, yc + 9.3, E.FLOOR + 11.0)
        springs = box(x0 + 2.0, yc - 4, E.FLOOR + 6, x0 + 3.0, yc + 4, E.FLOOR + 16) + \
            box(x1 - 3.0, yc - 4, E.FLOOR + 6, x1 - 2.0, yc + 4, E.FLOOR + 16)
        zc = E.FLOOR + 1.5 + 9.0
        cell = cyl_x(x0 + 6.0, yc, zc, 64.0, 18.2)
        cap = cyl_x(x0 + 70.0, yc, zc, 1.0, 7.0)
        band = cyl_x(x0 + 6.0, yc, zc, 4.0, 18.4)
        parts += [(holder, "#141518"), (springs, "#c0c3c8"), (cell, "#2a8c9a"), (band, "#e6e1d6"), (cap, "#c0c3c8")]
    return parts


def charger():
    x0, y0 = E.WALL + E.CHARGER["x"], E.WALL + E.CHARGER["y"]
    l, w, z = E.CHARGER["l"], E.CHARGER["w"], E.FLOOR
    pcb = box(x0, y0, z, x0 + l, y0 + w, z + 1.6)
    inductor = box(x0 + 14, y0 + 9, z + 1.6, x0 + 21, y0 + 16, z + 5.0)
    ic = box(x0 + 23, y0 + 10, z + 1.6, x0 + 28, y0 + 15, z + 2.6)
    usbc = box(x0 + l - 7.5, y0 + w / 2 - 4.5, z + 1.6, x0 + l + 0.5, y0 + w / 2 + 4.5, z + 4.8)
    leds = box(x0 + 4, y0 + 4, z + 1.6, x0 + 6, y0 + 5.2, z + 2.4) + box(x0 + 8, y0 + 4, z + 1.6, x0 + 10, y0 + 5.2, z + 2.4)
    return [(pcb, "#1d4f9e"), (inductor, "#202226"), (ic, "#0e0f12"), (usbc, "#d4d6da"), (leds, "#d8452f")]


def cables():
    """Wires routed like a real build: along the floor and walls, never over the cells."""
    top = PCB_Z + 1.6
    f = E.FLOOR + 1.2                      # cable resting on the floor
    bx = E.WALL + E.BATTERY["x"] + E.BATTERY["l"] - 2      # battery terminals (far end of holders)
    cx, cy = E.WALL + E.CHARGER["x"], E.WALL + E.CHARGER["y"]
    j7 = (E.PCB_X0 + 15.43, E.PCB_Y0 + 14.0, top + 5)
    j8 = (E.PCB_X0 + 23.05, E.PCB_Y0 + 14.0, top + 5)
    gap_y = E.WALL + E.BATTERY["y"] + E.BATTERY["w"] + 2.5  # channel between battery bay and charger
    edge_y = E.PCB_Y0 + 3.0                                 # along the PCB's bottom edge
    red, black, yellow = "#c8382c", "#151618", "#e0a030"
    return [
        # battery -> charger (short pair)
        (wire([(bx, E.WALL + 2 + 31.5, E.FLOOR + 14), (bx + 1, gap_y, f), (cx + 30, cy + 3, f), (cx + 30, cy + 6, E.FLOOR + 2.4)]), red),
        (wire([(bx - 2, E.WALL + 2 + 31.5, E.FLOOR + 14), (bx - 1, gap_y + 1.8, f), (cx + 27, cy + 3, f), (cx + 27, cy + 6, E.FLOOR + 2.4)]), black),
        # charger 5 V out -> J7, through the channel and along the PCB edge
        (wire([(cx + 4, cy + 4, E.FLOOR + 2.4), (cx - 2, gap_y, f), (E.PCB_X0 + 62, gap_y, f), (E.PCB_X0 + 61, edge_y, top + 2),
               (j7[0] + 4, edge_y, top + 2), j7]), red),
        (wire([(cx + 4, cy + 7, E.FLOOR + 2.4), (cx - 2, gap_y + 1.8, f), (E.PCB_X0 + 63, gap_y + 1.8, f), (E.PCB_X0 + 62.5, edge_y + 1.8, top + 2),
               (j7[0] + 6, edge_y + 1.8, top + 2), (j7[0] + 2, j7[1], j7[2])]), black),
        # battery + -> J8 sense
        (wire([(bx - 4, E.WALL + 2 + 31.5, E.FLOOR + 14), (bx - 3, gap_y + 3.6, f), (E.PCB_X0 + 64, gap_y + 3.6, f),
               (E.PCB_X0 + 63.5, edge_y - 1.8, top + 2), (j8[0] + 3, edge_y - 1.8, top + 2), j8]), yellow),
    ]


def main():
    body, cover, gasket = E.make_body(), E.make_cover(), E.make_gasket()
    internals = pcb_parts() + devkit() + lora() + batteries() + charger() + cables()
    ren = os.path.join(HERE, "renders")
    charcoal, chalk = "#3a3d42", "#ece9e2"

    E.render([(body, charcoal)] + internals, os.path.join(ren, "assembly-open.png"), "Inside the Groundwave Node",
             "Carrier PCB · ESP32 DevKitC · RYLR998 LoRa · 2 × 18650 · solar charger", elev=48, azim=-62, margin=0.13)

    lift = 70.0
    cap = E.make_sos_cap().translate((E.SOS["x"], E.CY, E.COVER_H - E.SOS["well_depth"]))
    ink = E.wordmark_solid(E.WORDMARK["depth"], E.COVER_H - E.WORDMARK["depth"])
    zc = E.BODY_H + lift
    E.render([(body, charcoal)] + internals +
             [(gasket.translate((0, 0, E.BODY_H + lift * 0.45)), "#2a2c30"), (cover.translate((0, 0, zc)), chalk),
              (ink.translate((0, 0, zc)), charcoal), (cap.translate((0, 0, zc)), "#e04a3a")],
             os.path.join(ren, "assembly-exploded.png"), "Groundwave Node · full assembly",
             "Every part in place, cover lifted", elev=24, azim=-58, margin=0.12)
    print("assembly renders written")


if __name__ == "__main__":
    main()
