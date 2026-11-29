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
HDR = "Connector_PinHeader_2.54mm:PinHeader_1x{:02d}_P2.54mm_Vertical"
AXIAL = "Resistor_THT:R_Axial_DIN0207_L6.3mm_D2.5mm_P7.62mm_Horizontal"
PARTS = {
    "J1": ("ESP32 DevKitC left", "Connector_Generic:Conn_01x19",
           "Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical",
           {1: "+3V3", 4: "TALK", 5: "GPS_RX", 6: "VBAT_SENSE", 7: "SOS", 8: "I2S_MIC", 9: "I2S_WS",
            10: "I2S_BCLK", 11: "I2S_AMP", 12: "LED_IO", 13: "EPD_BUSY", 14: "GND", 15: "EPD_RST", 19: "VIN"},
           ((devkit_x(1), DEVKIT_ROW_L), "-x")),
    "J2": ("ESP32 DevKitC right", "Connector_Generic:Conn_01x19",
           "Connector_PinSocket_2.54mm:PinSocket_1x19_P2.54mm_Vertical",
           {1: "GND", 2: "EPD_CS", 3: "EPD_DC", 6: "EPD_DIN", 7: "GND", 8: "EPD_CLK", 9: "LORA_MISO",
            10: "LORA_SCK", 11: "LORA_DIO1", 12: "LORA_RST", 13: "LORA_BUSY", 15: "LORA_MOSI", 16: "LORA_NSS"},
           ((devkit_x(1), DEVKIT_ROW_R), "-x")),
    # Ai-Thinker Ra-01SH (SX1262, 803-930 MHz, +22 dBm): same SMD16 package and pin positions as the Ra-01.
    # 1 ANT 2 GND 3 3V3 4 RESET 5 TXEN 6 DIO1 7 DIO2 8 DIO3 | 9 GND 10 BUSY 11 RXEN 12 SCK 13 MISO 14 MOSI 15 NSS 16 GND
    # The module switches its RF path from DIO2 internally, so TXEN/RXEN stay open.
    "U2": ("Ra-01SH SX1262", "RF_Module:Ai-Thinker-Ra-01", "RF_Module:Ai-Thinker-Ra-01-LoRa",
           {1: "ANT", 2: "GND", 3: "+3V3", 4: "LORA_RST", 6: "LORA_DIO1", 9: "GND", 10: "LORA_BUSY",
            12: "LORA_SCK", 13: "LORA_MISO", 14: "LORA_MOSI", 15: "LORA_NSS", 16: "GND"},
           ((31.0, 3.0), "+x")),
    "J11": ("U.FL antenna", "Connector:Conn_Coaxial", "Connector_Coaxial:U.FL_Hirose_U.FL-R-SMT-1_Vertical",
            {1: "ANT", 2: "GND"}, ((27.3, 3.0), "rot180")),
    "C1": ("470uF 10V", "Device:C_Polarized", "Capacitor_THT:CP_Radial_D6.3mm_P2.50mm",
           {1: "+3V3", 2: "GND"}, ((54.0, 18.0), "+x")),
    "C2": ("100nF", "Device:C", "Capacitor_THT:C_Disc_D3.0mm_W1.6mm_P2.50mm",
           {1: "+3V3", 2: "GND"}, ((50.0, 8.0), "+y")),
    "D1": ("1N5819", "Device:D_Schottky", "Diode_THT:D_DO-41_SOD81_P10.16mm_Horizontal",
           {1: "VIN", 2: "+5V_IN"}, ((4.0, 56.0), "+x")),
    "R1": ("330", "Device:R", "Resistor_THT:R_Axial_DIN0204_L3.6mm_D1.6mm_P5.08mm_Horizontal",
           {1: "LED_IO", 2: "LED_DIN"}, ((devkit_x(12), 52.6), "+y")),
    "R3": ("100k", "Device:R", AXIAL, {1: "VBAT", 2: "VBAT_SENSE"}, ((25.59, 45.0), "+x")),
    "R4": ("100k", "Device:R", AXIAL, {1: "VBAT_SENSE", 2: "GND"}, ((devkit_x(6), 45.0), "+x")),
    "R6": ("10k", "Device:R", AXIAL, {1: "TALK", 2: "+3V3"}, ((devkit_x(4), 57.0), "+x")),
    # Front-cover harness: SOS button, status LED, microphone, speaker amplifier
    "J10": ("Cover (SOS, LED, mic, speaker)", "Connector_Generic:Conn_01x09", HDR.format(9),
            {1: "GND", 2: "VIN", 3: "LED_DIN", 4: "I2S_AMP", 5: "I2S_BCLK", 6: "I2S_WS", 7: "I2S_MIC",
             8: "SOS", 9: "+3V3"}, ((devkit_x(14), 63.0), "+x")),
    "J5": ("TALK button", "Connector_Generic:Conn_01x02", HDR.format(2),
           {1: "TALK", 2: "GND"}, ((devkit_x(4), 63.0), "+x")),
    "J6": ("GPS", "Connector_Generic:Conn_01x04", HDR.format(4),
           {1: "GPS_RX", 2: "+3V3", 3: "GND"}, ((devkit_x(5), 67.0), "+x")),
    "J7": ("5V in (boost)", "Connector_Generic:Conn_01x02", HDR.format(2),
           {1: "+5V_IN", 2: "GND"}, ((9.08, 60.0), "+x")),
    "J8": ("Battery sense", "Connector_Generic:Conn_01x02", HDR.format(2),
           {1: "VBAT", 2: "GND"}, ((25.59, 67.0), "+x")),
    "J9": ("E-paper 1.54in (SPI)", "Connector_Generic:Conn_01x08", "Connector_JST:JST_PH_B8B-PH-K_1x08_P2.00mm_Vertical",
           {1: "+3V3", 2: "GND", 3: "EPD_DIN", 4: "EPD_CLK", 5: "EPD_CS", 6: "EPD_DC", 7: "EPD_RST", 8: "EPD_BUSY"},
           ((56.5, 28.0), "+y")),
    "H1": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((56.0, 4.5), None)),
    "H2": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((56.0, 69.5), None)),
    "H3": ("M3", "Mechanical:MountingHole", "MountingHole:MountingHole_3.2mm_M3", {}, ((8.5, 36.0), None)),
}

# Routes: polylines (mm) from pad to pad. By default vertical runs go on F.Cu and
# horizontal runs on B.Cu; an optional layer string ("F"/"B" per segment) overrides
# that. A via is placed wherever two consecutive segments change layer.
W_SIG, W_PWR = 0.25, 0.5
X = devkit_x
ROUTES = [
    # --- LoRa radio: SMD pads -> via just inside the module -> back-layer fan-out -> DevKit.
    # Upper row (y 19): NSS 33, MOSI 35, MISO 37, SCK 39, BUSY 43. Lower row (y 3): ANT 31, 3V3 35, RST 37, DIO1 41.
    # The further right a signal starts, the lower its back-layer level, so no two runs cross.
    ("LORA_NSS",   W_SIG, [(33, 19), (33, 17.4), (33, 14.0), (X(16), 14.0), (X(16), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_MOSI",  W_SIG, [(35, 19), (35, 17.4), (35, 13.2), (X(15), 13.2), (X(15), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_MISO",  W_SIG, [(37, 19), (37, 17.4), (37, 10.4), (X(9), 10.4), (X(9), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_SCK",   W_SIG, [(39, 19), (39, 17.4), (39, 9.6), (X(10), 9.6), (X(10), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_BUSY",  W_SIG, [(43, 19), (43, 17.4), (43, 8.8), (X(13), 8.8), (X(13), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_RST",   W_SIG, [(37, 3), (37, 4.6), (37, 5.8), (X(12), 5.8), (X(12), DEVKIT_ROW_R)], "FBBF"),
    ("LORA_DIO1",  W_SIG, [(41, 3), (41, 4.6), (41, 6.6), (X(11), 6.6), (X(11), DEVKIT_ROW_R)], "FBBF"),
    ("ANT",        1.0,   [(27.3, 3), (31, 3)], "F"),
    # 3V3 reaches the module along the board edge, under the lower pad row
    ("+3V3",       W_PWR, [(X(1), DEVKIT_ROW_L), (54, DEVKIT_ROW_L), (54, 8), (48, 8), (48, 1.0), (35, 1.0), (35, 3)],
     "BFBFFF"),
    # module ground pads: short stubs to stitching vias
    ("GND",        0.4,   [(31, 19), (31, 21)]),
    ("GND",        0.4,   [(45, 19), (45, 21)]),
    ("GND",        0.4,   [(33, 3), (33, 1.2)]),
    # --- e-paper display (J9 along the right edge, pins at y = 28..42)
    ("+3V3",       W_PWR, [(54.0, 28.0), (56.5, 28.0)]),
    ("EPD_DIN",    W_SIG, [(X(6), DEVKIT_ROW_R), (X(6), 32.0), (56.5, 32.0)]),
    ("EPD_CLK",    W_SIG, [(X(8), DEVKIT_ROW_R), (X(8), 34.0), (56.5, 34.0)]),
    ("EPD_CS",     W_SIG, [(X(2), DEVKIT_ROW_R), (X(2), 36.0), (56.5, 36.0)]),
    ("EPD_DC",     W_SIG, [(X(3), DEVKIT_ROW_R), (X(3), 38.0), (56.5, 38.0)]),
    ("EPD_RST",    W_SIG, [(X(15), DEVKIT_ROW_L), (X(15), 40.0), (56.5, 40.0)]),
    ("EPD_BUSY",   W_SIG, [(X(13), DEVKIT_ROW_L), (X(13), 42.0), (56.5, 42.0)]),
    # --- battery divider under the DevKit
    ("VBAT",       W_SIG, [(25.59, 67.0), (25.59, 45.0)]),
    ("VBAT_SENSE", W_SIG, [(X(6), DEVKIT_ROW_L), (X(6), 45.0)]),
    ("VBAT_SENSE", W_SIG, [(33.21, 45.0), (X(6), 45.0)]),
    # --- front-cover harness J10: every signal runs straight up from its DevKit pin
    ("SOS",        W_SIG, [(X(7), DEVKIT_ROW_L), (X(7), 63.0)]),
    ("I2S_MIC",    W_SIG, [(X(8), DEVKIT_ROW_L), (X(8), 63.0)]),
    ("I2S_WS",     W_SIG, [(X(9), DEVKIT_ROW_L), (X(9), 63.0)]),
    ("I2S_BCLK",   W_SIG, [(X(10), DEVKIT_ROW_L), (X(10), 63.0)]),
    ("I2S_AMP",    W_SIG, [(X(11), DEVKIT_ROW_L), (X(11), 63.0)]),
    ("LED_IO",     W_SIG, [(X(12), DEVKIT_ROW_L), (X(12), 52.6)]),
    ("LED_DIN",    W_SIG, [(X(12), 57.68), (X(12), 63.0)]),
    ("+3V3",       W_PWR, [(X(1), DEVKIT_ROW_L), (X(1), 65.0), (X(4), 65.0), (X(4), 67.0)], "FBF"),
    ("+3V3",       W_PWR, [(X(1), 52.0), (X(6), 52.0), (X(6), 63.0)], "BF"),
    # --- TALK button (pull-up R6) and GPS
    ("TALK",       W_SIG, [(X(4), DEVKIT_ROW_L), (X(4), 63.0)]),
    ("GPS_RX",     W_SIG, [(X(5), DEVKIT_ROW_L), (X(5), 67.0)]),
    # --- power: 5 V from the boost board -> D1 -> DevKit VIN and the speaker amplifier
    ("+5V_IN",     W_PWR, [(14.16, 56.0), (14.16, 58.0), (9.08, 58.0), (9.08, 60.0)], "FBF"),
    ("VIN",        W_PWR, [(X(19), DEVKIT_ROW_L), (4.0, 56.0)]),
    ("VIN",        W_PWR, [(4.0, 54.0), (X(13), 54.0), (X(13), 63.0)], "BF"),
]
BRANCH_VIAS = [("+3V3", (54.0, 28.0)), ("+3V3", (X(1), 52.0)), ("VIN", (4.0, 54.0)),
               ("GND", (31, 21)), ("GND", (45, 21)), ("GND", (33, 1.2))]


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
    rots = (int(direction[3:]),) if direction and direction.startswith("rot") else (0, 90, 180, 270)
    for rot in rots:
        fp.SetOrientationDegrees(rot)
        pads = {p.GetNumber(): p for p in fp.Pads()}
        if want is None or len(rots) == 1 or "1" not in pads or "2" not in pads:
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

    def via(net, xy):
        v = pcbnew.PCB_VIA(board)
        v.SetPosition(vec(*xy))
        v.SetWidth(mm(0.8))
        v.SetDrill(mm(0.4))
        v.SetNet(nets[net])
        board.Add(v)

    for route in ROUTES:
        net, width, pts = route[:3]
        layers = route[3] if len(route) > 3 else None
        segs = list(zip(pts, pts[1:]))
        lay = []
        for i, (a, b) in enumerate(segs):
            if layers:
                lay.append(pcbnew.F_Cu if (layers[i] if len(layers) > 1 else layers) == "F" else pcbnew.B_Cu)
            else:
                lay.append(pcbnew.F_Cu if abs(a[0] - b[0]) < 1e-6 else pcbnew.B_Cu)
        for i, (a, b) in enumerate(segs):
            t = pcbnew.PCB_TRACK(board)
            t.SetStart(vec(*a))
            t.SetEnd(vec(*b))
            t.SetWidth(mm(width))
            t.SetLayer(lay[i])
            t.SetNet(nets[net])
            board.Add(t)
            if i > 0 and lay[i] != lay[i - 1]:   # layer change -> via
                via(net, a)

    for net, xy in BRANCH_VIAS:   # branches that start mid-track need a via
        via(net, xy)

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
    text("Carrier v2", 53, 52, 1.0, pcbnew.F_SilkS)
    text("Groundwave Carrier v2 · Research by Miyan Research Institute, IUBAT", 30, 23.0, 0.9, pcbnew.B_SilkS)
    text("Ra-01SH LoRa", 38.0, 15.0, 0.9, pcbnew.F_SilkS)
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
             '  (title_block (title "Groundwave Carrier v2") (company "Research by Miyan Research Institute, IUBAT") (rev "2"))']
    # PWR_FLAGs: +3V3 and GND come from the DevKit through connector pins, which ERC
    # cannot see as a power source.
    flags = {"#FLG01": ("+3V3", (50.8, 182.88)), "#FLG02": ("GND", (76.2, 182.88)), "#FLG03": ("VIN", (101.6, 182.88))}
    lib_ids = sorted({p[1] for p in PARTS.values()} | {"power:PWR_FLAG"})
    lines.append("  (lib_symbols")
    for lid in lib_ids:
        block, pins = load_symbol(lid)
        syms[lid] = pins
        lines.append("    " + block)
    lines.append("  )")

    # grid placement: columns of parts, generous spacing (mm, 1.27 mm grid)
    order = ["J1", "J2", "U2", "J11", "C1", "C2", "D1", "R1", "R3", "R4", "R6", "J10", "J5", "J6", "J7", "J8", "J9",
             "H1", "H2", "H3"]
    slots = {"J1": (50.8, 60.96), "J2": (127.0, 60.96), "U2": (203.2, 50.8), "J11": (254.0, 30.48), "C1": (203.2, 101.6),
             "C2": (228.6, 101.6), "D1": (203.2, 132.08), "R1": (254.0, 60.96), "R3": (254.0, 86.36), "R4": (254.0, 111.76),
             "R6": (254.0, 137.16), "J10": (330.2, 50.8), "J5": (330.2, 91.44), "J6": (330.2, 111.76),
             "J7": (330.2, 137.16), "J8": (330.2, 160.02), "J9": (127.0, 160.02), "H1": (50.8, 200.66),
             "H2": (76.2, 200.66), "H3": (101.6, 200.66)}
    for ref, (net, (x, y)) in flags.items():
        lines.append(f'  (symbol (lib_id "power:PWR_FLAG") (at {x} {y} 0) (unit 1) (in_bom no) (on_board no) (dnp no) (uuid "{uid()}")')
        lines.append(f'    (property "Reference" "{ref}" (at {x} {y + 2.54} 0) (effects (font (size 1.27 1.27)) (hide yes)))')
        lines.append(f'    (property "Value" "PWR_FLAG" (at {x} {y - 3.81} 0) (effects (font (size 1.27 1.27))))')
        lines.append(f'    (pin "1" (uuid "{uid()}"))')
        lines.append("  )")
        lines.append(f'  (label "{net}" (at {x} {y} 270) (effects (font (size 1.27 1.27)) (justify right bottom)) (uuid "{uid()}"))')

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
