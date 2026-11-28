"""Groundwave Carrier v1: schematic + PCB + manufacturing files, from one netlist.

Run with KiCad's bundled Python (it provides `pcbnew`):
    "C:/Program Files/KiCad/9.0/bin/python.exe" hardware/pcb/generate_pcb.py

Outputs (hardware/pcb/):
    groundwave-carrier.kicad_sch / .kicad_pcb / .kicad_pro   KiCad project
    out/groundwave-carrier-schematic.pdf                     schematic
    out/gerbers/ + out/groundwave-carrier-gerbers.zip        for JLCPCB / PCBWay
    out/bom.csv, out/erc.rpt, out/drc.rpt, out/*.png         BOM, checks, 3D renders

A carrier board: off-the-shelf modules plug in (ESP32 DevKitC, REYAX RYLR998),
everything else is through-hole for easy hand assembly.
Groundwave · Research by Miyan Research Institute, IUBAT.
"""
import csv
import os
import re
import subprocess
import uuid
import zipfile

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
NAME = "groundwave-carrier"
KICAD = os.path.dirname(os.path.dirname(pcbnew.__file__)) if False else None
KICAD_BIN = os.path.dirname(os.path.abspath(os.sys.executable))
KICAD_SHARE = os.path.normpath(os.path.join(KICAD_BIN, "..", "share", "kicad"))
SYM_DIR = os.path.join(KICAD_SHARE, "symbols")
FP_DIR = os.path.join(KICAD_SHARE, "footprints")
CLI = os.path.join(KICAD_BIN, "kicad-cli.exe")

BOARD_W, BOARD_H = 60.0, 74.0          # mm; x runs toward the top of the enclosure
NOTCH_X, NOTCH_Y = 14.0, 12.0          # clearance for the enclosure's corner bosses
DEVKIT_PIN19_X, DEVKIT_ROW_R, DEVKIT_ROW_L = 4.0, 24.3, 49.7   # DevKitC: rows 1.0" apart
P = 2.54


def devkit_x(pin):
    return DEVKIT_PIN19_X + (19 - pin) * P


# ESP32-DevKitC V4 header pinout (pin 1 at the antenna end)
J1_PINS = ["3V3", "EN", "IO36", "IO39", "IO34", "IO35", "IO32", "IO33", "IO25", "IO26",
           "IO27", "IO14", "IO12", "GND", "IO13", "SD2", "SD3", "CMD", "5V"]
J2_PINS = ["GND", "IO23", "IO22", "TX0", "RX0", "IO21", "GND", "IO19", "IO18", "IO5",
           "IO17", "IO16", "IO4", "IO0", "IO2", "IO15", "SD1", "SD0", "CLK"]

# ---------------------------------------------------------------- parts
# ref: (value, symbol, footprint, {pin: net}, placement)
# placement: (pin1_xy, pin2_direction) with direction one of +x, -x, +y, -y
PARTS = {
    "J1": ("ESP32 DevKitC left", "Connector_Generic:Conn_01x19",
           "Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical",
           {1: "+3V3", 5: "GPS_RX", 6: "VBAT_SENSE", 7: "SOS", 8: "GPS_TX", 9: "BUZ_IO", 10: "EPD_CS", 11: "LED_IO", 12: "EPD_RST",
            14: "GND", 15: "EPD_BUSY", 19: "VIN"},
           ((devkit_x(1), DEVKIT_ROW_L), "-x")),
    "J2": ("ESP32 DevKitC right", "Connector_Generic:Conn_01x19",
           "Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical",
           {1: "GND", 2: "EPD_DIN", 7: "GND", 9: "EPD_CLK", 11: "LORA_TX", 12: "LORA_RX", 13: "EPD_DC"},
           ((devkit_x(1), DEVKIT_ROW_R), "-x")),
    "U2": ("RYLR998 LoRa", "Connector_Generic:Conn_01x05",
           "Connector_PinSocket_2.54mm:PinSocket_1x05_P2.54mm_Vertical",
           {1: "+3V3", 3: "LORA_TX", 4: "LORA_RX", 5: "GND"}, ((40.0, 14.0), "+x")),
    "C1": ("470uF 10V", "Device:C_Polarized", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
           {1: "+3V3", 2: "GND"}, ((33.0, 10.0), "-y")),
    "C2": ("100nF", "Device:C", "Capacitor_THT:C_Disc_D3.0mm_W1.6mm_P2.50mm",
           {1: "+3V3", 2: "GND"}, ((40.0, 10.0), "+x")),
    "D1": ("1N5819", "Device:D_Schottky", "Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal",
           {1: "VIN", 2: "+5V_IN"}, ((15.43, 40.16), "-y")),
    "R1": ("330", "Device:R", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal",
           {1: "LED_IO", 2: "LED_DIN"}, ((devkit_x(11), 53.0), "+y")),
    "R2": ("100", "Device:R", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal",
           {1: "BUZ_IO", 2: "BUZ"}, ((devkit_x(9), 53.0), "+y")),
    "R3": ("100k", "Device:R", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal",
           {1: "VBAT", 2: "VBAT_SENSE"}, ((25.0, 45.0), "+x")),
    "R4": ("100k", "Device:R", "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal",
           {1: "VBAT_SENSE", 2: "GND"}, ((devkit_x(6), 45.0), "+x")),
    "J3": ("LED (WS2812)", "Connector_Generic:Conn_01x03", "Connector_JST:JST_PH_B3B-PH-K_1x03_P2.00mm_Vertical",
           {1: "+3V3", 2: "LED_DIN", 3: "GND"}, ((16.0, 66.0), "+x")),
    "J4": ("Buzzer", "Connector_Generic:Conn_01x02", "Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",
           {1: "BUZ", 2: "GND"}, ((25.0, 66.0), "+x")),
    "J5": ("SOS button", "Connector_Generic:Conn_01x02", "Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",
           {1: "SOS", 2: "GND"}, ((47.0, 66.0), "+x")),
    "J6": ("GPS", "Connector_Generic:Conn_01x04", "Connector_JST:JST_PH_B4B-PH-K_1x04_P2.00mm_Vertical",
           {1: "+3V3", 2: "GPS_TX", 3: "GPS_RX", 4: "GND"}, ((36.0, 66.0), "+x")),
    "J7": ("5V in (charger)", "Connector_Generic:Conn_01x02", "Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",
           {1: "+5V_IN", 2: "GND"}, ((15.43, 14.0), "+x")),
    "J8": ("Battery sense", "Connector_Generic:Conn_01x02", "Connector_JST:JST_PH_B2B-PH-K_1x02_P2.00mm_Vertical",
           {1: "VBAT", 2: "GND"}, ((23.05, 14.0), "+x")),
    "H1": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((56.0, 4.5), None)),
    "H2": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((56.0, 69.5), None)),
    "H3": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((8.5, 36.0), None)),
    "J9": ("E-paper 1.54in (SPI)", "Connector_Generic:Conn_01x08", "Connector_JST:JST_PH_B8B-PH-K_1x08_P2.00mm_Vertical",
           {1: "+3V3", 2: "GND", 3: "EPD_DIN", 4: "EPD_CLK", 5: "EPD_CS", 6: "EPD_DC", 7: "EPD_RST", 8: "EPD_BUSY"},
           ((56.5, 28.0), "+y")),
}

# Manhattan routes: vertical runs on F.Cu, horizontal runs on B.Cu, vias at bends.
# Each route is a polyline of points (mm) starting/ending on pads.
W_SIG, W_PWR = 0.25, 0.5
X = devkit_x
ROUTES = [
    ("LED_IO",     W_SIG, [(X(11), DEVKIT_ROW_L), (X(11), 53.0)]),
    ("LED_DIN",    W_SIG, [(X(11), 60.62), (X(11), 62.0), (18.0, 62.0), (18.0, 66.0)]),
    ("BUZ_IO",     W_SIG, [(X(9), DEVKIT_ROW_L), (X(9), 53.0)]),
    ("BUZ",        W_SIG, [(X(9), 60.62), (X(9), 63.0), (25.0, 63.0), (25.0, 66.0)]),
    ("GPS_TX",     W_SIG, [(X(8), DEVKIT_ROW_L), (X(8), 64.0), (38.0, 64.0), (38.0, 66.0)]),
    ("SOS",        W_SIG, [(X(7), DEVKIT_ROW_L), (X(7), 61.0), (47.0, 61.0), (47.0, 66.0)]),
    ("GPS_RX",     W_SIG, [(X(5), DEVKIT_ROW_L), (X(5), 60.0), (40.0, 60.0), (40.0, 66.0)]),
    ("VBAT_SENSE", W_SIG, [(X(6), DEVKIT_ROW_L), (X(6), 45.0)]),
    ("VBAT_SENSE", W_SIG, [(32.62, 45.0), (X(6), 45.0)]),
    ("VBAT",       W_SIG, [(23.05, 14.0), (23.05, 45.0), (25.0, 45.0)]),
    ("LORA_TX",    W_SIG, [(X(11), DEVKIT_ROW_R), (X(11), 18.0), (45.08, 18.0), (45.08, 14.0)]),
    ("LORA_RX",    W_SIG, [(X(12), DEVKIT_ROW_R), (X(12), 16.0), (47.62, 16.0), (47.62, 14.0)]),
    ("+3V3",       W_PWR, [(X(1), DEVKIT_ROW_L), (X(1), 58.0), (16.0, 58.0), (16.0, 66.0)]),
    ("+3V3",       W_PWR, [(36.0, 58.0), (36.0, 66.0)]),
    ("+3V3",       W_PWR, [(X(1), DEVKIT_ROW_L), (54.0, DEVKIT_ROW_L), (54.0, 12.0), (33.0, 12.0), (33.0, 10.0)]),
    ("+3V3",       W_PWR, [(40.0, 12.0), (40.0, 14.0)]),
    ("+3V3",       W_PWR, [(40.0, 12.0), (40.0, 10.0)]),
    ("+5V_IN",     0.3,   [(15.43, 14.0), (15.43, 30.0)]),
    ("VIN",        0.3,   [(15.43, 40.16), (15.43, 47.0), (X(19), 47.0), (X(19), DEVKIT_ROW_L)]),
    # e-paper display (J9 along the right edge, pins at y = 28..42)
    ("+3V3",       W_PWR, [(54.0, 28.0), (56.5, 28.0)]),
    ("EPD_DIN",    W_SIG, [(X(2), DEVKIT_ROW_R), (X(2), 32.0), (56.5, 32.0)]),
    ("EPD_CLK",    W_SIG, [(X(9), DEVKIT_ROW_R), (X(9), 34.0), (56.5, 34.0)]),
    ("EPD_CS",     W_SIG, [(X(10), DEVKIT_ROW_L), (X(10), 36.0), (56.5, 36.0)]),
    ("EPD_DC",     W_SIG, [(X(13), DEVKIT_ROW_R), (X(13), 38.0), (56.5, 38.0)]),
    ("EPD_RST",    W_SIG, [(X(12), DEVKIT_ROW_L), (X(12), 40.0), (56.5, 40.0)]),
    ("EPD_BUSY",   W_SIG, [(X(15), DEVKIT_ROW_L), (X(15), 42.0), (56.5, 42.0)]),
]
BRANCH_VIAS = [("+3V3", (36.0, 58.0)), ("+3V3", (40.0, 12.0)), ("+3V3", (54.0, 28.0))]


# ---------------------------------------------------------------- PCB
def mm(v):
    return pcbnew.FromMM(v)


def vec(x, y):
    # KiCad's y axis points down; flip so our drawing y (up) reads naturally
    return pcbnew.VECTOR2I(mm(x), mm(BOARD_H - y))


def place(board, ref, value, fpid, pinnets, placement, nets):
    lib, name = fpid.split(":")
    fp = pcbnew.FootprintLoad(os.path.join(FP_DIR, lib + ".pretty"), name)
    fp.SetReference(ref)
    fp.SetValue(value)
    board.Add(fp)
    (x1, y1), direction = placement
    target = vec(x1, y1)
    want = {"+x": (1, 0), "-x": (-1, 0), "+y": (0, -1), "-y": (0, 1)}.get(direction)  # KiCad y is down
    for rot in (0, 90, 180, 270):
        fp.SetOrientationDegrees(rot)
        pads = {p.GetNumber(): p for p in fp.Pads()}
        if want is None or "1" not in pads or "2" not in pads:
            break
        d = pads["2"].GetPosition() - pads["1"].GetPosition()
        dx, dy = (d.x > 0) - (d.x < 0), (d.y > 0) - (d.y < 0)
        if (dx, dy) == want:
            break
    pads = {p.GetNumber(): p for p in fp.Pads()}
    anchor = pads["1"].GetPosition() if "1" in pads else fp.GetPosition()
    fp.SetPosition(fp.GetPosition() + (target - anchor))
    for p in fp.Pads():
        net = pinnets.get(int(p.GetNumber())) if p.GetNumber().isdigit() else None
        if net:
            p.SetNet(nets[net])
    return fp


def build_pcb(path):
    board = pcbnew.BOARD()
    nets = {}
    for _, _, _, pinnets, _ in PARTS.values():
        for n in pinnets.values():
            if n not in nets:
                nets[n] = pcbnew.NETINFO_ITEM(board, n)
                board.Add(nets[n])

    ds = board.GetDesignSettings()
    ds.SetCopperLayerCount(2)
    outline = [(0, NOTCH_Y), (NOTCH_X, NOTCH_Y), (NOTCH_X, 0), (BOARD_W, 0), (BOARD_W, BOARD_H),
               (NOTCH_X, BOARD_H), (NOTCH_X, BOARD_H - NOTCH_Y), (0, BOARD_H - NOTCH_Y)]
    for a, b in zip(outline, outline[1:] + outline[:1]):
        seg = pcbnew.PCB_SHAPE(board)
        seg.SetShape(pcbnew.SHAPE_T_SEGMENT)
        seg.SetStart(vec(*a))
        seg.SetEnd(vec(*b))
        seg.SetLayer(pcbnew.Edge_Cuts)
        seg.SetWidth(mm(0.1))
        board.Add(seg)

    for ref, (value, _, fpid, pinnets, placement) in PARTS.items():
        place(board, ref, value, fpid, pinnets, placement, nets)

    for net, width, pts in ROUTES:
        for i, (a, b) in enumerate(zip(pts, pts[1:])):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(vec(*a))
            t.SetEnd(vec(*b))
            t.SetWidth(mm(width))
            t.SetLayer(pcbnew.F_Cu if abs(a[0] - b[0]) < 1e-6 else pcbnew.B_Cu)
            t.SetNet(nets[net])
            board.Add(t)
            if 0 < i:   # bend between segments -> via
                v = pcbnew.PCB_VIA(board)
                v.SetPosition(vec(*a))
                v.SetWidth(mm(0.8))
                v.SetDrill(mm(0.4))
                v.SetNet(nets[net])
                board.Add(v)

    for net, (x, y) in BRANCH_VIAS:   # branches that start mid-track need a via
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(vec(x, y))
        v.SetWidth(mm(0.8))
        v.SetDrill(mm(0.4))
        v.SetNet(nets[net])
        board.Add(v)

    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(board)
        z.SetLayer(layer)
        z.SetNet(nets["GND"])
        z.SetLocalClearance(mm(0.3))
        z.SetMinThickness(mm(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        poly = z.Outline()
        poly.NewOutline()
        for x, y in outline:
            poly.Append(vec(x, y))
        board.Add(z)

    def text(s, x, y, size, layer, bold=False):
        t = pcbnew.PCB_TEXT(board)
        t.SetText(s)
        t.SetPosition(vec(x, y))
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size)))
        t.SetTextThickness(mm(size * (0.2 if bold else 0.13)))
        t.SetLayer(layer)
        if layer == pcbnew.B_SilkS:
            t.SetMirrored(True)
        board.Add(t)

    text("GROUNDWAVE", 30, 71.2, 1.8, pcbnew.F_SilkS, True)
    text("Carrier v1", 52, 60, 1.0, pcbnew.F_SilkS)
    text("Groundwave Carrier v1 · Research by Miyan Research Institute, IUBAT", 33, 3.2, 0.9, pcbnew.B_SilkS)
    text("<- USB end  ·  ESP32 DevKitC", 27, 30.5, 0.9, pcbnew.F_SilkS)

    pcbnew.ZONE_FILLER(board).Fill(board.Zones())
    board.Save(path)
    return board


# ---------------------------------------------------------------- schematic (net-label style)
def _sexpr_block(text, start):
    depth, i = 0, start
    while True:
        c = text[i]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return text[start:i + 1]
        elif c == '"':
            i += 1
            while text[i] != '"':
                i += 2 if text[i] == "\\" else 1
        i += 1


def load_symbol(lib_id):
    lib, name = lib_id.split(":")
    text = open(os.path.join(SYM_DIR, lib + ".kicad_sym"), encoding="utf-8").read()
    start = text.index(f'(symbol "{name}"')
    block = _sexpr_block(text, start)
    block = block.replace(f'(symbol "{name}"', f'(symbol "{lib_id}"', 1)
    pins = {}
    for m in re.finditer(r'\(pin \w+ \w+\s*\(at ([-\d.]+) ([-\d.]+) ([-\d.]+)\).*?\(number "([^"]+)"', block, re.S):
        pins[m.group(4)] = (float(m.group(1)), float(m.group(2)))
    return block, pins


def uid():
    return str(uuid.uuid4())


def build_schematic(path):
    syms, placed = {}, []
    lines = ['(kicad_sch (version 20250114) (generator "groundwave") (generator_version "9.0")',
             f'  (uuid "{uid()}") (paper "A3")',
             '  (title_block (title "Groundwave Carrier v1") (company "Research by Miyan Research Institute, IUBAT") (rev "1"))']
    lib_ids = sorted({p[1] for p in PARTS.values()})
    lines.append("  (lib_symbols")
    for lid in lib_ids:
        block, pins = load_symbol(lid)
        syms[lid] = pins
        lines.append("    " + block)
    lines.append("  )")

    # grid placement: columns of parts, generous spacing (mm, 1.27 mm grid)
    order = ["J1", "J2", "U2", "C1", "C2", "D1", "R1", "R2", "R3", "R4", "J3", "J4", "J5", "J6", "J7", "J8", "J9", "H1", "H2", "H3"]
    slots = {"J1": (50.8, 60.96), "J2": (127.0, 60.96), "U2": (203.2, 45.72), "C1": (203.2, 88.9), "C2": (228.6, 88.9),
             "D1": (203.2, 121.92), "R1": (254.0, 45.72), "R2": (254.0, 71.12), "R3": (254.0, 96.52), "R4": (254.0, 121.92),
             "J3": (330.2, 40.64), "J4": (330.2, 66.04), "J5": (330.2, 86.36), "J6": (330.2, 109.22), "J7": (330.2, 137.16),
             "J8": (330.2, 160.02), "J9": (127.0, 160.02), "H1": (50.8, 200.66), "H2": (76.2, 200.66), "H3": (101.6, 200.66)}
    for ref in order:
        value, lid, fpid, pinnets, _ = PARTS[ref]
        x, y = slots[ref]
        lines.append(f'  (symbol (lib_id "{lid}") (at {x} {y} 0) (unit 1) (in_bom yes) (on_board yes) (dnp no) (uuid "{uid()}")')
        lines.append(f'    (property "Reference" "{ref}" (at {x} {y - 5.08} 0) (effects (font (size 1.27 1.27))))')
        lines.append(f'    (property "Value" "{value}" (at {x} {y - 7.62} 0) (effects (font (size 1.27 1.27))))')
        lines.append(f'    (property "Footprint" "{fpid}" (at {x} {y} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        for num in syms[lid]:
            lines.append(f'    (pin "{num}" (uuid "{uid()}"))')
        lines.append("  )")
        for num, (px, py) in syms[lid].items():
            ax, ay = round(x + px, 2), round(y - py, 2)
            n = int(num) if num.isdigit() else None
            if n in pinnets:
                angle = 180 if px < 0 else 0
                lines.append(f'  (label "{pinnets[n]}" (at {ax} {ay} {angle}) (effects (font (size 1.27 1.27)) (justify {"right" if px < 0 else "left"} bottom)) (uuid "{uid()}"))')
            else:
                lines.append(f'  (no_connect (at {ax} {ay}) (uuid "{uid()}"))')
        if ref in ("J1", "J2"):
            names = J1_PINS if ref == "J1" else J2_PINS
            for i, nm in enumerate(names, 1):
                px, py = syms[lid][str(i)]
                lines.append(f'  (text "{nm}" (at {x + 3.81} {y - py} 0) (effects (font (size 1.0 1.0)) (justify left)) (uuid "{uid()}"))')
    lines.append(f'  (text "Groundwave Carrier v1 - plug-in ESP32 DevKitC + RYLR998 carrier. Research by Miyan Research Institute, IUBAT." (at 50.8 236.22 0) (effects (font (size 2 2))) (uuid "{uid()}"))')
    lines.append("  (sheet_instances (path \"/\" (page \"1\")))")
    lines.append(")")
    open(path, "w", encoding="utf-8").write("\n".join(lines))


# ---------------------------------------------------------------- outputs
def cli(*args):
    r = subprocess.run([CLI, *args], capture_output=True, text=True)
    print(" ".join(args[:3]), "->", r.returncode, (r.stdout + r.stderr).strip().splitlines()[-1:] if (r.stdout + r.stderr).strip() else "")
    return r.returncode


def main():
    os.makedirs(OUT, exist_ok=True)
    sch, pcb = os.path.join(HERE, NAME + ".kicad_sch"), os.path.join(HERE, NAME + ".kicad_pcb")
    open(os.path.join(HERE, NAME + ".kicad_pro"), "w").write('{"meta": {"filename": "%s.kicad_pro", "version": 1}}\n' % NAME)
    build_schematic(sch)
    build_pcb(pcb)

    cli("sch", "erc", "--output", os.path.join(OUT, "erc.rpt"), sch)
    cli("sch", "export", "pdf", "--output", os.path.join(OUT, NAME + "-schematic.pdf"), sch)
    cli("pcb", "drc", "--output", os.path.join(OUT, "drc.rpt"), "--schematic-parity" if False else "--severity-error", pcb)
    gerb = os.path.join(OUT, "gerbers")
    os.makedirs(gerb, exist_ok=True)
    cli("pcb", "export", "gerbers", "--output", gerb + os.sep, pcb)
    cli("pcb", "export", "drill", "--output", gerb + os.sep, pcb)
    with zipfile.ZipFile(os.path.join(OUT, NAME + "-gerbers.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        for f in os.listdir(gerb):
            z.write(os.path.join(gerb, f), f)
    for side in ("top", "bottom"):
        cli("pcb", "render", "--side", side, "--quality", "high", "--width", "1600", "--height", "1100",
            "--background", "opaque", "--output", os.path.join(OUT, f"board-{side}.png"), pcb)

    with open(os.path.join(OUT, "bom.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Reference", "Value", "Footprint", "Qty"])
        groups = {}
        for ref, (value, _, fpid, _, _) in PARTS.items():
            groups.setdefault((value, fpid), []).append(ref)
        for (value, fpid), refs in groups.items():
            w.writerow([" ".join(refs), value, fpid.split(":")[1], len(refs)])
    print("done:", OUT)


if __name__ == "__main__":
    main()
