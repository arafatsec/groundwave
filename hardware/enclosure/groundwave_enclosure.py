"""Groundwave Node v1 enclosure: parametric, 3D-printable (base, lid, gasket).

    python hardware/enclosure/groundwave_enclosure.py

Writes STL files to hardware/enclosure/stl/ and preview renders to
hardware/enclosure/renders/. Every dimension is a parameter below (mm).
Requires: pip install manifold3d numpy matplotlib

Orientation: the node is mounted upright, long side vertical, lid facing out.
"Bottom wall" (x = 0) has the USB port and solar cable gland, so water runs
away from them; "top wall" (x = max) carries the antenna.
"""
import math
import os
import struct

import numpy as np
from manifold3d import CrossSection, FillRule, Manifold

HERE = os.path.dirname(os.path.abspath(__file__))
SEG = 72  # circle smoothness

# ---------------------------------------------------------------- parameters
WALL = 3.0          # side wall thickness
FLOOR = 2.4         # base floor thickness
TOP = 2.4           # lid top thickness
R_OUT = 7.0         # outer corner radius
IN_L, IN_W = 140.0, 80.0   # inside length (x) and width (y)
BASE_IN_H = 34.0    # inside height of the base
LID_H = 12.0        # total lid height
GASKET_T = 1.6      # TPU gasket thickness

BOSS_D = 9.0        # corner screw bosses
INSERT_D = 4.2      # M3 heat-set insert hole
INSERT_DEPTH = 7.0
SCREW_D = 3.4       # M3 clearance
CBORE_D, CBORE_DEPTH = 6.4, 4.0

OL, OW = IN_L + 2 * WALL, IN_W + 2 * WALL
BASE_H = BASE_IN_H + FLOOR
BOSS_OFF = WALL + BOSS_D / 2 - 0.5   # boss centre from the outer edge
BOSS_POS = [(BOSS_OFF, BOSS_OFF), (OL - BOSS_OFF, BOSS_OFF), (BOSS_OFF, OW - BOSS_OFF), (OL - BOSS_OFF, OW - BOSS_OFF)]

# Component layout inside the base (inside coordinates, origin at the inner corner)
ESP32 = dict(x=3, y=26, l=55, w=28.5, cradle_h=10.0)      # DevKit, header pins hang below
BATTERY = dict(x=60, y=2, l=78, w=42)                     # 2 x 18650 holder
LORA = dict(x=64, y=55, l=28, w=16)                       # RYLR998
CHARGER = dict(x=100, y=49, l=37, w=27)                   # charger + 5 V boost module

# Openings
USB = dict(y=WALL + ESP32["y"] + ESP32["w"] / 2, z=FLOOR + ESP32["cradle_h"] + 3.4, w=13.0, h=8.0)
GLAND = dict(y=WALL + 68, z=FLOOR + 13, d=12.6)           # PG7 cable gland for the solar panel
SMA = dict(y=WALL + 63, z=FLOOR + 22, d=6.6)              # SMA bulkhead antenna connector
BUZZER = dict(x=WALL + 26, z=FLOOR + 17, hole=1.8, pitch=3.2, n=3)

# Lid features (outer coordinates)
SOS = dict(x=WALL + 30, y=OW / 2, hole=16.2, guard_od=33, guard_id=25, guard_h=8)
LED = dict(x=WALL + 58, y=OW / 2, d=5.2)
LOGO = dict(x0=WALL + 80, x1=WALL + 132, y=OW / 2, amp=6.0, periods=1.5, width=2.6, h=0.8)

TAB = dict(l=16, w=36, t=4.0, slot_w=5.2, slot_l=14)      # mounting tabs at both short ends


# ---------------------------------------------------------------- helpers
def cube(x, y, z, l, w, h):
    return Manifold.cube((l, w, h)).translate((x, y, z))


def cyl(x, y, z, h, d, d2=None):
    r2 = (d2 if d2 is not None else d) / 2
    return Manifold.cylinder(h, d / 2, r2, SEG).translate((x, y, z))


def rbox(x, y, z, l, w, h, r):
    """Box with rounded vertical edges."""
    r = max(r, 0.01)
    corners = [cyl(x + r, y + r, z, h, 2 * r), cyl(x + l - r, y + r, z, h, 2 * r),
               cyl(x + r, y + w - r, z, h, 2 * r), cyl(x + l - r, y + w - r, z, h, 2 * r)]
    return Manifold.batch_hull(corners)


def union(parts):
    out = parts[0]
    for p in parts[1:]:
        out = out + p
    return out


def slot_x(x, y, z, h, length, width):
    """Rounded slot along x, starting at (x, y)."""
    return Manifold.batch_hull([cyl(x + width / 2, y, z, h, width), cyl(x + length - width / 2, y, z, h, width)])


def slot_y(x, y, z, h, length, width):
    return Manifold.batch_hull([cyl(x, y + width / 2, z, h, width), cyl(x, y + length - width / 2, z, h, width)])


def fence(x, y, l, w, h=2.0, t=1.2, gap=0.6):
    """Low locating frame around a module footprint (inside coordinates)."""
    X, Y = WALL + x - gap - t, WALL + y - gap - t
    L, W = l + 2 * (gap + t), w + 2 * (gap + t)
    outer = cube(X, Y, FLOOR, L, W, h)
    inner = cube(X + t, Y + t, FLOOR - 0.1, L - 2 * t, W - 2 * t, h + 0.2)
    # open the middle of each side so the module can be lifted out
    cut = cube(X + L / 2 - 5, Y - 1, FLOOR - 0.1, 10, W + 2, h + 0.2) + cube(X - 1, Y + W / 2 - 4, FLOOR - 0.1, L + 2, 8, h + 0.2)
    return outer - inner - cut


def wave_logo():
    """Raised sine-wave ribbon: the Groundwave mark."""
    n = 90
    pts_top, pts_bot = [], []
    for i in range(n + 1):
        t = i / n
        x = LOGO["x0"] + t * (LOGO["x1"] - LOGO["x0"])
        y = LOGO["y"] + LOGO["amp"] * math.sin(t * LOGO["periods"] * 2 * math.pi)
        dydx = LOGO["amp"] * LOGO["periods"] * 2 * math.pi / (LOGO["x1"] - LOGO["x0"]) * math.cos(t * LOGO["periods"] * 2 * math.pi)
        nx, ny = -dydx, 1.0
        k = LOGO["width"] / 2 / math.hypot(nx, ny)
        pts_top.append((x + nx * k, y + ny * k))
        pts_bot.append((x - nx * k, y - ny * k))
    poly = pts_top + pts_bot[::-1]
    cs = CrossSection([poly], FillRule.NonZero)  # winding-independent fill
    ribbon = Manifold.extrude(cs, LOGO["h"])
    caps = cyl(pts_top[0][0] * 0.5 + pts_bot[0][0] * 0.5, LOGO["y"], 0, LOGO["h"], LOGO["width"]) + \
        cyl(pts_top[-1][0] * 0.5 + pts_bot[-1][0] * 0.5, (pts_top[-1][1] + pts_bot[-1][1]) / 2, 0, LOGO["h"], LOGO["width"])
    return (ribbon + caps).translate((0, 0, LID_H))


# ---------------------------------------------------------------- parts
def make_base():
    shell = rbox(0, 0, 0, OL, OW, BASE_H, R_OUT) - rbox(WALL, WALL, FLOOR, IN_L, IN_W, BASE_H, R_OUT - WALL)

    bosses = union([cyl(x, y, 0, BASE_H, BOSS_D) for x, y in BOSS_POS])
    inserts = union([cyl(x, y, BASE_H - INSERT_DEPTH, INSERT_DEPTH + 0.1, INSERT_D) for x, y in BOSS_POS])

    # ESP32 end cradles: the board rests on its short ends so the header pins hang free
    ex, ey, el, ew, ch = ESP32["x"], ESP32["y"], ESP32["l"], ESP32["w"], ESP32["cradle_h"]
    cradle = union([
        cube(WALL + ex, WALL + ey - 1.5, FLOOR, 4, ew + 3, ch),
        cube(WALL + ex + el - 4, WALL + ey - 1.5, FLOOR, 4, ew + 3, ch),
        cube(WALL + ex + el - 0.2, WALL + ey - 1.5, FLOOR, 1.6, ew + 3, ch + 2.5),   # end stop (far end)
    ])

    fences = fence(**{k: LORA[k] for k in ("x", "y", "l", "w")}) + fence(**{k: CHARGER[k] for k in ("x", "y", "l", "w")})

    # battery holder: footprint ridge + two countersunk M3 holes through the floor
    bx, by, bl, bw = BATTERY["x"], BATTERY["y"], BATTERY["l"], BATTERY["w"]
    bat_ridge = cube(WALL + bx - 1.2, WALL + by + bw, FLOOR, bl + 2.4, 1.2, 2.0)
    bat_holes = union([cyl(WALL + bx + bl / 2 + dx, WALL + by + bw / 2, -0.1, FLOOR + 0.2, 3.4) +
                       cyl(WALL + bx + bl / 2 + dx, WALL + by + bw / 2, -0.1, 1.8, 6.8, 3.4)
                       for dx in (-30, 30)])

    # mounting tabs at both short ends, flush with the back (floor)
    tabs = []
    tab_cuts = []
    for x0, sign in ((-TAB["l"], 1), (OL, -1)):
        tabs.append(rbox(x0 - (0 if sign > 0 else 0), OW / 2 - TAB["w"] / 2, 0, TAB["l"] + 3, TAB["w"], TAB["t"], 4)
                    .translate((0 if sign > 0 else -3, 0, 0)))
        cx = x0 + TAB["l"] / 2 if sign > 0 else x0 + TAB["l"] / 2
        tab_cuts.append(slot_y(cx, OW / 2 - TAB["slot_l"] / 2, -0.1, TAB["t"] + 0.2, TAB["slot_l"], TAB["slot_w"]))

    body = shell + bosses + cradle + fences + bat_ridge + union(tabs)

    # openings in the walls
    usb = Manifold.batch_hull([
        cyl(0, USB["y"] - USB["w"] / 2 + USB["h"] / 2, USB["z"], 1, USB["h"]).rotate((0, 90, 0)).translate((-1, 0, 0)),
        cyl(0, USB["y"] + USB["w"] / 2 - USB["h"] / 2, USB["z"], 1, USB["h"]).rotate((0, 90, 0)).translate((-1, 0, 0)),
    ])
    usb = Manifold.batch_hull([
        cyl(-1, 0, 0, WALL + 2, USB["h"]).rotate((0, 90, 0)).translate((-1, USB["y"] - USB["w"] / 2 + USB["h"] / 2, USB["z"])),
        cyl(-1, 0, 0, WALL + 2, USB["h"]).rotate((0, 90, 0)).translate((-1, USB["y"] + USB["w"] / 2 - USB["h"] / 2, USB["z"])),
    ])
    gland = Manifold.cylinder(WALL + 2, GLAND["d"] / 2, GLAND["d"] / 2, SEG).rotate((0, 90, 0)).translate((-1, GLAND["y"], GLAND["z"]))
    sma = Manifold.cylinder(WALL + 2, SMA["d"] / 2, SMA["d"] / 2, SEG).rotate((0, 90, 0)).translate((OL - WALL - 1, SMA["y"], SMA["z"]))
    grille = []
    n, p = BUZZER["n"], BUZZER["pitch"]
    for i in range(n):
        for j in range(n):
            x = BUZZER["x"] + (i - (n - 1) / 2) * p
            z = BUZZER["z"] + (j - (n - 1) / 2) * p
            grille.append(Manifold.cylinder(WALL + 2, BUZZER["hole"] / 2, BUZZER["hole"] / 2, 24)
                          .rotate((-90, 0, 0)).translate((x, OW - WALL - 1, z)))

    return body - inserts - bat_holes - union(tab_cuts) - usb - gland - sma - union(grille)


def make_lid():
    shell = rbox(0, 0, 0, OL, OW, LID_H, R_OUT) - rbox(WALL, WALL, -0.1, IN_L, IN_W, LID_H - TOP + 0.1, R_OUT - WALL)
    pillars = union([cyl(x, y, 0, LID_H, BOSS_D) for x, y in BOSS_POS])
    holes = union([cyl(x, y, -0.1, LID_H + 0.2, SCREW_D) + cyl(x, y, LID_H - CBORE_DEPTH, CBORE_DEPTH + 0.1, CBORE_D)
                   for x, y in BOSS_POS])

    guard = cyl(SOS["x"], SOS["y"], LID_H, SOS["guard_h"], SOS["guard_od"]) - \
        cyl(SOS["x"], SOS["y"], LID_H - 0.1, SOS["guard_h"] + 0.2, SOS["guard_id"])
    # finger notch so the button is reachable but not pressed by accident
    notch = cube(SOS["x"] - 5, SOS["y"] - SOS["guard_od"] / 2 - 1, LID_H + SOS["guard_h"] - 3.5, 10, SOS["guard_od"] + 2, 4)
    guard = guard - notch

    sos_hole = cyl(SOS["x"], SOS["y"], -0.1, LID_H + 0.2, SOS["hole"])
    led_hole = cyl(LED["x"], LED["y"], -0.1, LID_H + 0.2, LED["d"]) + \
        cyl(LED["x"], LED["y"], LID_H - 1.0, 1.1, LED["d"], LED["d"] + 2.0)   # chamfer
    led_ring = cyl(LED["x"], LED["y"], LID_H, 0.8, LED["d"] + 6) - cyl(LED["x"], LED["y"], LID_H - 0.1, 1.0, LED["d"] + 2.4)

    return shell + pillars + guard + led_ring + wave_logo() - holes - sos_hole - led_hole


def make_gasket():
    ring = rbox(0, 0, 0, OL, OW, GASKET_T, R_OUT) - rbox(WALL, WALL, -0.1, IN_L, IN_W, GASKET_T + 0.2, R_OUT - WALL)
    pads = union([cyl(x, y, 0, GASKET_T, BOSS_D) for x, y in BOSS_POS])
    holes = union([cyl(x, y, -0.1, GASKET_T + 0.2, SCREW_D + 0.4) for x, y in BOSS_POS])
    return ring + pads - holes


# ---------------------------------------------------------------- output
def mesh_arrays(m):
    mesh = m.to_mesh()
    verts = np.asarray(mesh.vert_properties, dtype=np.float32)[:, :3]
    tris = np.asarray(mesh.tri_verts, dtype=np.uint32)
    return verts, tris


def write_stl(m, path, name):
    verts, tris = mesh_arrays(m)
    with open(path, "wb") as f:
        f.write(name.encode()[:80].ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for a, b, c in tris:
            v0, v1, v2 = verts[a], verts[b], verts[c]
            n = np.cross(v1 - v0, v2 - v0)
            ln = np.linalg.norm(n)
            n = n / ln if ln > 0 else n
            f.write(struct.pack("<12fH", *n, *v0, *v1, *v2, 0))
    return len(tris)


def _rasterize(parts, elev, azim, W, H, margin=0.13):
    """Tiny z-buffer renderer: orthographic camera, flat shading, two lights."""
    ea, aa = math.radians(elev), math.radians(azim)
    # camera basis: view direction from spherical angles, z is up
    fwd = np.array([math.cos(ea) * math.cos(aa), math.cos(ea) * math.sin(aa), math.sin(ea)])
    right = np.cross([0, 0, 1], fwd)
    right /= np.linalg.norm(right)
    up = np.cross(fwd, right)
    key = np.array([0.35, -0.55, 0.76]); key /= np.linalg.norm(key)
    fill = np.array([-0.6, 0.4, 0.3]); fill /= np.linalg.norm(fill)

    tris_all, cols_all = [], []
    for m, color, offset in parts:
        verts, tris = mesh_arrays(m)
        tri = (verts + np.asarray(offset, dtype=np.float32))[tris].astype(np.float64)
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        n = np.where((n @ fwd)[:, None] < 0, -n, n)   # two-sided: face the camera
        shade = 0.30 + 0.62 * np.clip(n @ key, 0, 1) + 0.18 * np.clip(n @ fill, 0, 1)
        rgb = np.array([int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)])
        cols_all.append(np.clip(shade[:, None] * rgb[None, :], 0, 1))
        tris_all.append(tri)
    tri = np.vstack(tris_all)
    cols = np.vstack(cols_all)

    sx = tri @ right
    sy = tri @ up
    depth = tri @ fwd
    lo_x, hi_x, lo_y, hi_y = sx.min(), sx.max(), sy.min(), sy.max()
    scale = min(W * (1 - 2 * margin) / (hi_x - lo_x), H * (1 - 2 * margin) / (hi_y - lo_y))
    px = (sx - (lo_x + hi_x) / 2) * scale + W / 2
    py = H / 2 + H * 0.04 - (sy - (lo_y + hi_y) / 2) * scale

    zbuf = np.full((H, W), -np.inf)
    img = np.zeros((H, W, 3))
    mask = np.zeros((H, W), dtype=bool)
    for i in range(len(tri)):
        x0, x1, x2 = px[i]
        y0, y1, y2 = py[i]
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-9:
            continue
        xmin, xmax = max(int(min(x0, x1, x2)), 0), min(int(max(x0, x1, x2)) + 1, W - 1)
        ymin, ymax = max(int(min(y0, y1, y2)), 0), min(int(max(y0, y1, y2)) + 1, H - 1)
        if xmin > xmax or ymin > ymax:
            continue
        gx, gy = np.meshgrid(np.arange(xmin, xmax + 1) + 0.5, np.arange(ymin, ymax + 1) + 0.5)
        w0 = ((x1 - gx) * (y2 - gy) - (x2 - gx) * (y1 - gy)) / area
        w1 = ((x2 - gx) * (y0 - gy) - (x0 - gx) * (y2 - gy)) / area
        w2 = 1 - w0 - w1
        inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
        if not inside.any():
            continue
        z = w0 * depth[i, 0] + w1 * depth[i, 1] + w2 * depth[i, 2]
        region = zbuf[ymin:ymax + 1, xmin:xmax + 1]
        closer = inside & (z > region)
        region[closer] = z[closer]
        img[ymin:ymax + 1, xmin:xmax + 1][closer] = cols[i]
        mask[ymin:ymax + 1, xmin:xmax + 1] |= closer
    return img, mask, zbuf


def render(parts, path, title, elev=28, azim=-58, W=1500, H=1000, ss=2):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    img, mask, zbuf = _rasterize(parts, elev, azim, W * ss, H * ss)
    # outline: darken pixels at depth discontinuities, so edges read crisply
    z = np.where(mask, zbuf, zbuf[mask].min() - 50 if mask.any() else 0)
    edge = (np.abs(np.diff(z, axis=0, prepend=z[:1])) > 1.5) | (np.abs(np.diff(z, axis=1, prepend=z[:, :1])) > 1.5)
    img[edge & mask] *= 0.55
    bg = np.array([0x0e, 0x0d, 0x0b]) / 255
    img[~mask] = bg
    img = img.reshape(H, ss, W, ss, 3).mean(axis=(1, 3))   # supersample -> antialias

    fig = plt.figure(figsize=(W / 150, H / 150), dpi=150)
    ax = fig.add_axes((0, 0, 1, 1))
    ax.imshow(img, interpolation="lanczos")
    ax.set_axis_off()
    fig.text(0.04, 0.93, title, color="#ffad1f", fontsize=15, fontweight="bold", family="monospace")
    fig.text(0.04, 0.895, f"Groundwave Node v1 enclosure  ·  {OL:.0f} x {OW:.0f} x {BASE_H + LID_H + GASKET_T:.0f} mm",
             color="#a39883", fontsize=10, family="monospace")
    fig.savefig(path, facecolor=bg)
    plt.close(fig)


def main():
    stl_dir = os.path.join(HERE, "stl")
    ren_dir = os.path.join(HERE, "renders")
    os.makedirs(stl_dir, exist_ok=True)
    os.makedirs(ren_dir, exist_ok=True)

    base, lid, gasket = make_base(), make_lid(), make_gasket()
    for part, name in ((base, "base"), (lid, "lid"), (gasket, "gasket")):
        assert part.status().name == "NoError", f"{name}: {part.status()}"
        tris = write_stl(part, os.path.join(stl_dir, f"groundwave-{name}.stl"), f"Groundwave Node v1 {name}")
        print(f"{name:7s} {tris:7d} triangles  volume {part.volume() / 1000:6.1f} cm3")

    amber, bone, sage = "#ffad1f", "#d8cdb6", "#3a3530"
    render([(base, bone, (0, 0, 0)), (gasket, sage, (0, 0, BASE_H + 18)), (lid, amber, (0, 0, BASE_H + 40))],
           os.path.join(ren_dir, "exploded.png"), "EXPLODED VIEW")
    render([(base, bone, (0, 0, 0)), (gasket, sage, (0, 0, BASE_H)), (lid, amber, (0, 0, BASE_H + GASKET_T))],
           os.path.join(ren_dir, "assembled.png"), "ASSEMBLED", elev=24, azim=-122)
    render([(base, bone, (0, 0, 0))], os.path.join(ren_dir, "base-inside.png"), "BASE · INSIDE LAYOUT", elev=62, azim=-90)
    print("renders written to", ren_dir)


if __name__ == "__main__":
    main()
