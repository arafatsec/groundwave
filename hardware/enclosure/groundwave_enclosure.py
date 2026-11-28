"""Groundwave Node v1 enclosure: parametric, 3D-printable industrial design.

    python hardware/enclosure/groundwave_enclosure.py

Parts: body (charcoal), front cover (chalk), TPU gasket, SOS button cap.
Writes STL files to stl/ and studio renders to renders/. Requires:
pip install manifold3d numpy matplotlib

Design language: soft continuous radii, a calm front with no visible
fasteners (screws enter from the back), one flush emergency button,
a pill light bar, a perforated speaker field and an inlaid wordmark.
Mounted upright: x is vertical (x = 0 is the bottom), the cover faces out.

Groundwave · Research by Miyan Research Institute, IUBAT.
"""
import math
import os
import struct

import numpy as np
from manifold3d import CrossSection, FillRule, Manifold

HERE = os.path.dirname(os.path.abspath(__file__))
SEG = 64

# ---------------------------------------------------------------- dimensions (mm)
WALL, FLOOR, TOP = 3.0, 2.4, 2.4
IN_L, IN_W = 140.0, 80.0          # inside length (vertical) and width
BODY_IN_H = 34.0
COVER_H = 12.0
GASKET_T = 1.6
R_PLAN = 18.0                     # corner radius seen from the front
R_EDGE = 7.0                      # soft edge radius (back of body, face of cover)

OL, OW = IN_L + 2 * WALL, IN_W + 2 * WALL
BODY_H = BODY_IN_H + FLOOR
BOSS_D, BOSS_IN = 9.0, 9.5        # boss diameter, boss centre inset from the outer edge
INSERT_D, INSERT_DEPTH = 4.2, 7.0
SCREW_D, CBORE_D, CBORE_DEPTH = 3.4, 6.4, 3.0
BOSS_POS = [(BOSS_IN + 3, BOSS_IN + 3), (OL - BOSS_IN - 3, BOSS_IN + 3),
            (BOSS_IN + 3, OW - BOSS_IN - 3), (OL - BOSS_IN - 3, OW - BOSS_IN - 3)]

# inside layout (inside coordinates)
ESP32 = dict(x=3, y=26, l=55, w=28.5, cradle_h=10.0)
BATTERY = dict(x=61.5, y=2, l=78, w=42)
LORA = dict(x=64, y=55, l=28, w=16)
CHARGER = dict(x=100, y=49, l=37, w=27)

# front composition (cover top face), centred on the width
CY = OW / 2
SOS = dict(x=33.0, hole=16.2, well=30.0, well_depth=1.4)
WORDMARK = dict(x=66.0, width=46.0, depth=0.6)
LIGHT = dict(x=86.0, length=26.0, width=3.2)
GRILLE = dict(x=OL - 33.0, radius=12.0, hole=1.3, pitch=2.7)

# ports
# Groundwave Carrier v1 PCB (hardware/pcb): 60 x 74 mm on 5 mm standoffs, ESP32 DevKitC on sockets
PCB_X0, PCB_Y0, PCB_STANDOFF = WALL + 0.5, WALL + 3.0, 5.0
PCB_HOLES = [(56.0, 4.5), (56.0, 69.5), (28.0, 34.0)]       # PCB coordinates (generate_pcb.py H1-H3)
USB = dict(y=PCB_Y0 + 37.0, z=FLOOR + PCB_STANDOFF + 1.6 + 8.5 + 3.1, w=12.0, h=7.0)
GLAND = dict(y=WALL + 66, z=FLOOR + 14, d=12.6)
SMA = dict(y=WALL + 63, z=FLOOR + 22, d=6.6)
KEYHOLES = [(OL - 40.0, OW / 2 - 22.0), (OL - 40.0, OW / 2 + 22.0)]

BACK_TEXT = [("GROUNDWAVE NODE v1", 4.2, "bold", 46.0),
             ("Research by Miyan Research Institute, IUBAT", 3.0, "normal", 38.0),
             ("Designed in Bangladesh  ·  MIT open hardware", 2.6, "normal", 31.5)]


# ---------------------------------------------------------------- primitives
def cube(x, y, z, l, w, h):
    return Manifold.cube((l, w, h)).translate((x, y, z))


def cyl(x, y, z, h, d, d2=None):
    return Manifold.cylinder(h, d / 2, (d2 if d2 is not None else d) / 2, SEG).translate((x, y, z))


def union(parts):
    out = parts[0]
    for p in parts[1:]:
        out = out + p
    return out


def _ring_end(cx, cy, z, R, r, rounded_up):
    """One corner of a soft box at height z: a torus (rounded) or a thin disc (square)."""
    if r <= 0:
        return Manifold.cylinder(0.01, R, R, SEG).translate((cx, cy, z))
    torus = Manifold.revolve(CrossSection.circle(r, 32).translate((R - r, 0)), SEG)
    return torus.translate((cx, cy, z + (r if rounded_up else -r)))


def soft_box(x, y, z, l, w, h, R, r_bot, r_top):
    """Box with plan radius R and separate edge radii at bottom and top."""
    pts = [(x + R, y + R), (x + l - R, y + R), (x + R, y + w - R), (x + l - R, y + w - R)]
    ends = [_ring_end(cx, cy, z, R, r_bot, True) for cx, cy in pts]
    ends += [_ring_end(cx, cy, z + h, R, r_top, False) for cx, cy in pts]
    return Manifold.batch_hull(ends)


def pill_y(x, y, z, h, length, width):
    """Rounded slot running along y, centred at (x, y)."""
    return Manifold.batch_hull([cyl(x, y - length / 2 + width / 2, z, h, width), cyl(x, y + length / 2 - width / 2, z, h, width)])


def text_solid(text, height, x_c, y_c, z0, depth, weight="normal", target_width=None, back=False):
    """Extruded text. Front: readable from +z with x up. Back: readable from -z."""
    from matplotlib.font_manager import FontProperties
    from matplotlib.textpath import TextPath

    tp = TextPath((0, 0), text, size=10, prop=FontProperties(family="DejaVu Sans", weight=weight))
    polys = [p for p in tp.to_polygons() if len(p) >= 3]
    allp = np.vstack(polys)
    (u0, v0), (u1, v1) = allp.min(axis=0), allp.max(axis=0)
    s = (target_width / (u1 - u0)) if target_width else height / 10 * 1.35
    out = []
    for p in polys:
        u = (p[:, 0] - (u0 + u1) / 2) * s
        v = (p[:, 1] - (v0 + v1) / 2) * s
        ys = y_c + u if back else y_c - u
        out.append([(float(x_c + vv), float(yy)) for vv, yy in zip(v, ys)])
    return Manifold.extrude(CrossSection(out, FillRule.EvenOdd), depth).translate((0, 0, z0))


def fence(x, y, l, w, h=2.0, t=1.2, gap=0.6):
    X, Y = WALL + x - gap - t, WALL + y - gap - t
    L, W = l + 2 * (gap + t), w + 2 * (gap + t)
    frame = cube(X, Y, FLOOR, L, W, h) - cube(X + t, Y + t, FLOOR - 0.1, L - 2 * t, W - 2 * t, h + 0.2)
    gaps = cube(X + L / 2 - 5, Y - 1, FLOOR - 0.1, 10, W + 2, h + 0.2) + cube(X - 1, Y + W / 2 - 4, FLOOR - 0.1, L + 2, 8, h + 0.2)
    return frame - gaps


def grille_holes(z0, h):
    holes = []
    p, R = GRILLE["pitch"], GRILLE["radius"]
    n = int(R / p) + 1
    for i in range(-n, n + 1):
        for j in range(-n, n + 1):
            dx = i * p * 0.866
            dy = j * p + (p / 2 if i % 2 else 0)
            if dx * dx + dy * dy <= (R - GRILLE["hole"]) ** 2:
                holes.append(Manifold.cylinder(h, GRILLE["hole"] / 2, GRILLE["hole"] / 2, 16).translate((GRILLE["x"] + dx, CY + dy, z0)))
    return union(holes)


# ---------------------------------------------------------------- parts
def make_body():
    shell = soft_box(0, 0, 0, OL, OW, BODY_H, R_PLAN, R_EDGE, 0) - \
        soft_box(WALL, WALL, FLOOR, IN_L, IN_W, BODY_H + 1, R_PLAN - WALL, max(R_EDGE - WALL, 1), 0)
    bosses = union([cyl(x, y, 0, BODY_H, BOSS_D) for x, y in BOSS_POS])
    screws = union([cyl(x, y, -0.1, BODY_H + 0.2, SCREW_D) + cyl(x, y, -0.1, CBORE_DEPTH + 0.1, CBORE_D) for x, y in BOSS_POS])

    # PCB standoffs with M3 heat-set inserts (the LoRa module plugs into the PCB)
    cradle = union([cyl(PCB_X0 + hx, PCB_Y0 + hy, 0, FLOOR + PCB_STANDOFF, 7.5) for hx, hy in PCB_HOLES])
    standoff_holes = union([cyl(PCB_X0 + hx, PCB_Y0 + hy, FLOOR + PCB_STANDOFF - 5.0, 5.1, 4.2) for hx, hy in PCB_HOLES])
    fences = fence(**{k: CHARGER[k] for k in "xylw"})
    bx, by, bl, bw = (BATTERY[k] for k in ("x", "y", "l", "w"))
    bat_ridge = cube(WALL + bx - 1.2, WALL + by + bw, FLOOR, bl + 2.4, 1.2, 2.0)
    bat_holes = union([cyl(WALL + bx + bl / 2 + dx, WALL + by + bw / 2, -0.1, FLOOR + 0.2, 3.4) +
                       cyl(WALL + bx + bl / 2 + dx, WALL + by + bw / 2, -0.1, 1.8, 6.8, 3.4) for dx in (-30, 30)])

    def through_wall_x(x, y, z, d):
        return Manifold.cylinder(WALL + 2, d / 2, d / 2, SEG).rotate((0, 90, 0)).translate((x, y, z))

    usb = Manifold.batch_hull([through_wall_x(-1, USB["y"] - USB["w"] / 2 + USB["h"] / 2, USB["z"], USB["h"]),
                               through_wall_x(-1, USB["y"] + USB["w"] / 2 - USB["h"] / 2, USB["z"], USB["h"])])
    gland = through_wall_x(-1, GLAND["y"], GLAND["z"], GLAND["d"])
    sma = through_wall_x(OL - WALL - 1, SMA["y"], SMA["z"], SMA["d"])

    # keyhole: screw head enters the round hole, the node then slides down onto the slot above it
    keyholes = union([cyl(x, y, -0.1, FLOOR + 0.2, 8.0) +
                      Manifold.batch_hull([cyl(x, y, -0.1, FLOOR + 0.2, 4.0), cyl(x + 9, y, -0.1, FLOOR + 0.2, 4.0)])
                      for x, y in KEYHOLES])
    back_text = back_lettering(depth=0.6)

    body = shell + bosses + cradle + fences + bat_ridge
    return body - screws - bat_holes - usb - gland - sma - keyholes - back_text - standoff_holes


def back_lettering(depth, z0=-0.1):
    parts = []
    xc = 30.0   # lettering sits near the bottom of the back, clear of keyholes and screws
    for i, (text, h, weight, width) in enumerate(BACK_TEXT):
        parts.append(text_solid(text, h, OL / 2 + 26 - i * 7.5, CY - 6, z0, depth + 0.1, weight, width, back=True))
    return union(parts)


def make_cover():
    shell = soft_box(0, 0, 0, OL, OW, COVER_H, R_PLAN, 0, R_EDGE) - \
        soft_box(WALL, WALL, -0.1, IN_L, IN_W, COVER_H - TOP + 0.1, R_PLAN - WALL, 0, max(R_EDGE - WALL, 1))
    pillars = union([cyl(x, y, 0, COVER_H - 0.5, BOSS_D) for x, y in BOSS_POS])
    inserts = union([cyl(x, y, -0.1, INSERT_DEPTH + 0.1, INSERT_D) for x, y in BOSS_POS])

    top = COVER_H
    sos_well = cyl(SOS["x"], CY, top - SOS["well_depth"], SOS["well_depth"] + 0.1, SOS["well"])
    sos_hole = cyl(SOS["x"], CY, -0.1, top + 0.2, SOS["hole"])
    light = pill_y(LIGHT["x"], CY, -0.1, top + 0.2, LIGHT["length"], LIGHT["width"])
    light_pipe = pill_y(LIGHT["x"], CY, top - TOP - 5, 5, LIGHT["length"] + 3.2, LIGHT["width"] + 3.2) - \
        pill_y(LIGHT["x"], CY, top - TOP - 5.1, 5.2, LIGHT["length"], LIGHT["width"])
    buzzer_ring = cyl(GRILLE["x"], CY, top - TOP - 3, 3, 15.0) - cyl(GRILLE["x"], CY, top - TOP - 3.1, 3.2, 12.4)
    wordmark = wordmark_solid(WORDMARK["depth"] + 0.1, top - WORDMARK["depth"])

    cover = shell + pillars + light_pipe + buzzer_ring
    return cover - inserts - sos_well - sos_hole - light - grille_holes(top - TOP - 0.1, TOP + 0.2) - wordmark


def wordmark_solid(depth, z0):
    return text_solid("groundwave", 6, WORDMARK["x"], CY, z0, depth, "bold", WORDMARK["width"])


def make_gasket():
    ring = soft_box(0, 0, 0, OL, OW, GASKET_T, R_PLAN, 0, 0) - soft_box(WALL, WALL, -0.1, IN_L, IN_W, GASKET_T + 0.2, R_PLAN - WALL, 0, 0)
    pads = union([cyl(x, y, 0, GASKET_T, BOSS_D) for x, y in BOSS_POS])
    return ring + pads - union([cyl(x, y, -0.1, GASKET_T + 0.2, SCREW_D + 0.4) for x, y in BOSS_POS])


def make_sos_cap():
    """Press-on cap for a 16 mm panel button: sits flush in the cover's well."""
    d = SOS["well"] - 1.6
    cap = cyl(0, 0, 0, 3.0, d) + cyl(0, 0, 3.0, 0.8, d, d - 1.6)
    return cap - cyl(0, 0, -0.1, 2.0, 12.2)


# ---------------------------------------------------------------- output
def mesh_arrays(m):
    if isinstance(m, tuple):   # raw (verts, tris), e.g. a KiCad 3D export
        return m
    mesh = m.to_mesh()
    return np.asarray(mesh.vert_properties, dtype=np.float32)[:, :3], np.asarray(mesh.tri_verts, dtype=np.uint32)


def write_stl(m, path, name):
    verts, tris = mesh_arrays(m)
    with open(path, "wb") as f:
        f.write(name.encode()[:80].ljust(80, b" "))
        f.write(struct.pack("<I", len(tris)))
        for a, b, c in tris:
            v0, v1, v2 = verts[a], verts[b], verts[c]
            n = np.cross(v1 - v0, v2 - v0)
            ln = np.linalg.norm(n)
            f.write(struct.pack("<12fH", *(n / ln if ln > 0 else n), *v0, *v1, *v2, 0))
    return len(tris)


def _rasterize(parts, elev, azim, W, H, margin):
    ea, aa = math.radians(elev), math.radians(azim)
    fwd = np.array([math.cos(ea) * math.cos(aa), math.cos(ea) * math.sin(aa), math.sin(ea)])
    right = np.cross([0, 0, 1], fwd)
    right /= np.linalg.norm(right)
    up = np.cross(fwd, right)
    key = fwd + 0.55 * up - 0.45 * right; key /= np.linalg.norm(key)      # studio key light follows the camera
    rim = -fwd + 0.9 * up + 0.5 * right; rim /= np.linalg.norm(rim)

    tris_all, cols_all = [], []
    for m, color in parts:
        verts, tris = mesh_arrays(m)
        tri = verts[tris].astype(np.float64)
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-12
        n = np.where((n @ fwd)[:, None] < 0, -n, n)
        facing = np.clip(n @ fwd, 0, 1)
        shade = 0.42 + 0.48 * np.clip(n @ key, 0, 1) + 0.12 * facing + 0.10 * np.clip(n @ rim, 0, 1)
        rgb = np.array([int(color[i:i + 2], 16) / 255 for i in (1, 3, 5)])
        cols_all.append(np.clip(shade[:, None] * rgb[None, :], 0, 1))
        tris_all.append(tri)
    tri, cols = np.vstack(tris_all), np.vstack(cols_all)

    sx, sy, depth = tri @ right, tri @ up, tri @ fwd
    scale = min(W * (1 - 2 * margin) / (sx.max() - sx.min()), H * (1 - 2 * margin) / (sy.max() - sy.min()))
    px = (sx - (sx.min() + sx.max()) / 2) * scale + W / 2
    py = H * 0.53 - (sy - (sy.min() + sy.max()) / 2) * scale

    zbuf = np.full((H, W), -np.inf)
    img = np.zeros((H, W, 3))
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
    return img, np.isfinite(zbuf), zbuf


def render(parts, path, title, subtitle, elev=18, azim=-58, rotate=None, W=1600, H=1100, ss=2, margin=0.14):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    if rotate:
        parts = [(m.rotate(rotate), c) for m, c in parts]
    img, mask, zbuf = _rasterize(parts, elev, azim, W * ss, H * ss, margin)
    z = np.where(mask, zbuf, zbuf[mask].min() - 50)
    edge = (np.abs(np.diff(z, axis=0, prepend=z[:1])) > 0.35) | (np.abs(np.diff(z, axis=1, prepend=z[:, :1])) > 0.35)
    img[edge & mask] *= 0.72
    # studio backdrop: soft vertical gradient + contact shadow under the object
    yy = np.linspace(0, 1, H * ss)[:, None, None]
    bg = (1 - yy) * np.array([0.965, 0.961, 0.949]) + yy * np.array([0.878, 0.870, 0.851])
    bg = np.broadcast_to(bg, img.shape).copy()
    cols = np.where(mask.any(axis=0))[0]
    rows = np.where(mask.any(axis=1))[0]
    if len(cols):
        cx, cyy = (cols.min() + cols.max()) / 2, rows.max()
        gy, gx = np.mgrid[0:H * ss, 0:W * ss]
        sh = np.exp(-(((gx - cx) / ((cols.max() - cols.min()) * 0.55)) ** 2 + ((gy - cyy) / (H * ss * 0.035)) ** 2))
        bg *= (1 - 0.28 * sh)[..., None]
    img[~mask] = bg[~mask]
    img = img.reshape(H, ss, W, ss, 3).mean(axis=(1, 3))

    fig = plt.figure(figsize=(W / 160, H / 160), dpi=160)
    ax = fig.add_axes((0, 0, 1, 1))
    ax.imshow(img, interpolation="lanczos")
    ax.set_axis_off()
    fig.text(0.05, 0.92, title, color="#202124", fontsize=17, fontweight="bold")
    fig.text(0.05, 0.885, subtitle, color="#5f6368", fontsize=10)
    fig.text(0.95, 0.05, "Groundwave  ·  Research by Miyan Research Institute, IUBAT", color="#80868b", fontsize=8.5, ha="right")
    fig.savefig(path, facecolor="#f6f5f2")
    plt.close(fig)


def main():
    stl_dir, ren_dir = os.path.join(HERE, "stl"), os.path.join(HERE, "renders")
    os.makedirs(stl_dir, exist_ok=True)
    os.makedirs(ren_dir, exist_ok=True)
    for old in os.listdir(stl_dir):
        os.remove(os.path.join(stl_dir, old))
    for old in os.listdir(ren_dir):
        os.remove(os.path.join(ren_dir, old))

    body, cover, gasket, cap = make_body(), make_cover(), make_gasket(), make_sos_cap()
    for part, name in ((body, "body"), (cover, "cover"), (gasket, "gasket"), (cap, "sos-cap")):
        assert part.status().name == "NoError", f"{name}: {part.status()}"
        tris = write_stl(part, os.path.join(stl_dir, f"groundwave-{name}.stl"), f"Groundwave Node v1 {name}")
        print(f"{name:8s} {tris:7d} triangles  {part.volume() / 1000:6.1f} cm3")

    charcoal, chalk, red, amber, ink, back_ink = "#3a3d42", "#ece9e2", "#e04a3a", "#ffb02e", "#3a3d42", "#d8d3c8"
    zc = BODY_H + GASKET_T
    word_ink = wordmark_solid(WORDMARK["depth"], COVER_H - WORDMARK["depth"])
    glow = pill_y(LIGHT["x"], CY, COVER_H - 0.8, 0.7, LIGHT["length"] - 0.4, LIGHT["width"] - 0.4)
    cap_placed = cap.translate((SOS["x"], CY, COVER_H - SOS["well_depth"]))
    assembled = [(body, charcoal), (gasket, "#2a2c30", ), (cover.translate((0, 0, zc)), chalk),
                 (word_ink.translate((0, 0, zc)), ink), (glow.translate((0, 0, zc)), amber), (cap_placed.translate((0, 0, zc)), red)]
    assembled[1] = (gasket.translate((0, 0, BODY_H)), "#2a2c30")
    upright = (0, -90, 0)   # x becomes vertical, cover faces the camera

    size = f"Groundwave Node v1  ·  {OL:.0f} × {OW:.0f} × {BODY_H + GASKET_T + COVER_H:.0f} mm  ·  3D-printable"
    render(assembled, os.path.join(ren_dir, "hero.png"), "Groundwave Node", size, elev=14, azim=205, rotate=upright)
    render(assembled + [(back_lettering(0.6).translate((0, 0, 0.05)), back_ink)], os.path.join(ren_dir, "back.png"),
           "Back · wall mount", "Keyhole mounts, hidden screws, research credit", elev=12, azim=20, rotate=upright)
    exploded = [(body, charcoal), (gasket.translate((0, 0, BODY_H + 16)), "#2a2c30"),
                (cover.translate((0, 0, BODY_H + 38)), chalk), (word_ink.translate((0, 0, BODY_H + 38)), ink),
                (glow.translate((0, 0, BODY_H + 38)), amber), (cap.translate((SOS["x"], CY, BODY_H + 38 + COVER_H + 10)), red)]
    render(exploded, os.path.join(ren_dir, "exploded.png"), "Exploded view", "Body · TPU gasket · front cover · SOS cap",
           elev=26, azim=-58, margin=0.1)
    render([(body, charcoal)], os.path.join(ren_dir, "inside.png"), "Inside layout",
           "Carrier PCB standoffs · battery bay · charger locator", elev=60, azim=-90, margin=0.12)
    print("renders written to", ren_dir)


if __name__ == "__main__":
    main()
