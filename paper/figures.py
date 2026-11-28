"""Figures for the Groundwave paper from the bench data in paper/data.

    python paper/figures.py
"""
import csv
import os
import shutil

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DATA, FIG = os.path.join(HERE, "data"), os.path.join(HERE, "figures")
os.makedirs(FIG, exist_ok=True)
plt.rcParams.update({"font.family": "serif", "font.size": 8, "axes.spines.top": False, "axes.spines.right": False,
                     "axes.linewidth": 0.6, "xtick.major.width": 0.6, "ytick.major.width": 0.6})
INK, C1, C2, C3 = "#222222", "#1f4e79", "#c0504d", "#6b8e23"


def rows(name):
    with open(os.path.join(DATA, name)) as f:
        return list(csv.DictReader(f))


# Fig: delivery round-trip CDF by payload size
lat = rows("latency.csv")
fig, ax = plt.subplots(figsize=(3.4, 2.1))
for size, c, ls in (("16", C1, "-"), ("100", C3, "--"), ("200", C2, "-.")):
    v = np.sort([float(r["rtt_ms"]) for r in lat if r["bytes"] == size and r["rtt_ms"]])
    ax.step(v, np.arange(1, len(v) + 1) / len(v), where="post", color=c, ls=ls, lw=1.1, label=f"{size} B")
ax.set_xlabel("Delivery round trip (ms)")
ax.set_ylabel("CDF")
ax.set_xlim(4, 20)
ax.set_ylim(0, 1.02)
ax.grid(True, lw=0.3, alpha=0.5)
ax.legend(frameon=False, title="Message size", title_fontsize=7, fontsize=7, loc="lower right")
fig.tight_layout()
fig.savefig(os.path.join(FIG, "latency_cdf.pdf"))

# Fig: store-and-forward delivery after the peer rejoins, before/after the fix
fig, ax = plt.subplots(figsize=(3.4, 1.7))
for y, (name, label, c) in enumerate((("sf_before_fix.csv", "v2.6.0", C2), ("sf.csv", "with fix", C1))):
    v = np.array([float(r["seconds_after_peer_release"]) for r in rows(name) if r["seconds_after_peer_release"]])
    jitter = (np.random.RandomState(y).rand(len(v)) - 0.5) * 0.25
    ax.scatter(v, y + jitter, s=10, color=c, alpha=0.8, lw=0)
    ax.text(v.max() + 0.4, y, f"max {v.max():.1f} s", va="center", fontsize=7, color=INK)
ax.set_yticks([0, 1], ["v2.6.0", "with fix"])
ax.set_ylim(-0.6, 1.6)
ax.set_xlim(0, 20.5)
ax.set_xlabel("Delivery time after the peer restarts (s)")
ax.grid(True, axis="x", lw=0.3, alpha=0.5)
fig.tight_layout()
fig.savefig(os.path.join(FIG, "store_forward.pdf"))

# renders from the hardware design
ren = os.path.join(HERE, "..", "hardware", "enclosure", "renders")
for name in ("hero.png", "assembly-open.png"):
    shutil.copy(os.path.join(ren, name), os.path.join(FIG, name))
shutil.copy(os.path.join(HERE, "..", "hardware", "pcb", "out", "board-top.png"), os.path.join(FIG, "board-top.png"))
print("figures written to", FIG)
