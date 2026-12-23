"""Draws docs/reddit/stock-vs-vintage.png from gather.py's output in OUT.
    OUT=/some/dir python3 plot.py 32 stock-vs-vintage.png   (needs matplotlib)"""
import json, os, sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager as fm

SEC = int(sys.argv[1])
OUT = sys.argv[2]
P = os.environ.get("OUT", ".") + "/"
d = {k: json.load(open(P + "%s_%d.json" % (k, SEC))) for k in ("stock", "vintage")}

for f in ("Inter",):
    if any(f in x.name for x in fm.fontManager.ttflist):
        plt.rcParams["font.family"] = f
TEXT, TEXT2, GRID, ZERO = "#191919", "#666666", "#e6e6e6", "#b3b3b3"
COL = ("#257de0", "#f47230", "#00b894")
plt.rcParams.update({"font.size": 10, "axes.edgecolor": GRID, "axes.labelcolor": TEXT2,
                     "xtick.color": TEXT2, "ytick.color": TEXT2, "axes.linewidth": 0.6})

NAMES = {"60": "C4", "64": "E4", "67": "G4"}
OCT = {24: "C1", 36: "C2", 48: "C3", 60: "C4", 72: "C5", 84: "C6", 96: "C7", 108: "C8"}

fig, ax = plt.subplots(2, 2, figsize=(10, 6.9), dpi=200, sharey="row")
fig.patch.set_facecolor("white")


LABELS = []


def end_labels(a, xs, ys, names, x_end, pad=None):
    LABELS.append((a, xs, ys, names, x_end))


def place_labels():
    for a, xs, ys, names, x_end in LABELS:
        lo, hi = a.get_ylim()
        pad = 0.075 * (hi - lo)
        order = sorted(range(len(ys)), key=lambda i: ys[i])
        placed = []
        for i in order:
            y = ys[i]
            if placed and y - placed[-1] < pad:
                y = placed[-1] + pad
            placed.append(y)
        shift = sum(ys) / len(ys) - sum(placed) / len(placed)
        for i, y in zip(order, placed):
            a.annotate(names[i], (xs[i], ys[i]), xytext=(x_end, y + shift), textcoords="data",
                       color=TEXT, fontsize=9, va="center", ha="left", annotation_clip=False)


def style(a):
    a.set_facecolor("white")
    a.grid(True, color=GRID, linewidth=0.6)
    a.axhline(0, color=ZERO, linewidth=0.8, zorder=1)
    for s in ("top", "right"):
        a.spines[s].set_visible(False)
    a.tick_params(length=0)


for col, key in enumerate(("stock", "vintage")):
    # top: a held chord over time
    a = ax[0][col]
    style(a)
    t = d[key]["t"]
    ys = []
    for i, (n, c) in enumerate(d[key]["chord"].items()):
        a.plot(t, c, color=COL[i], linewidth=1.5, solid_capstyle="round", solid_joinstyle="round", zorder=3)
        ys.append(c[-1])
    end_labels(a, [t[-1]] * 3, ys, [NAMES[n] + " voice" for n in d[key]["chord"]], t[-1] * 1.02, 0.55)
    a.set_xlim(0, t[-1])
    a.set_xlabel("seconds, chord held")
    # bottom: one voice's three oscillators across the keyboard
    a = ax[1][col]
    style(a)
    kb = d[key]["keyboard"]
    x = [e["note"] for e in kb]
    ys = []
    for o in range(3):
        y = [e["cents"][o] for e in kb]
        a.plot(x, y, color=COL[o], linewidth=1.5, marker="o", markersize=3.2,
               markeredgecolor="white", markeredgewidth=0.8, zorder=3)
        ys.append(y[-1])
    end_labels(a, [x[-1]] * 3, ys, ["Osc 1", "Osc 2", "Osc 3"], x[-1] + 2.5, 0.55)
    a.set_xticks(list(OCT), list(OCT.values()))
    a.set_xlim(x[0], x[-1])
    a.set_xlabel("note played (one voice)")

ax[0][0].set_ylabel("pitch offset, cents")
ax[1][0].set_ylabel("pitch offset, cents")
ax[0][0].set_title("Stock firmware", loc="left", fontsize=12, color=TEXT, fontweight="semibold", pad=26)
ax[0][1].set_title("Vintage mod", loc="left", fontsize=12, color=TEXT, fontweight="semibold", pad=26)
for c, txt in ((0, "Drift: the whole chord moves together"), (1, "Drift: each voice moves on its own")):
    ax[0][c].text(0, 1.04, txt, transform=ax[0][c].transAxes, fontsize=9.5, color=TEXT2)
for c, txt in ((0, "Diverge: the same cents in every octave"), (1, "Diverge: the error grows away from C4")):
    ax[1][c].text(0, 1.04, txt, transform=ax[1][c].transAxes, fontsize=9.5, color=TEXT2)

fig.suptitle("Novation Summit: Diverge and Drift, stock vs vintage mod", x=0.065, ha="left",
             fontsize=14, color=TEXT, fontweight="bold", y=0.985)
fig.text(0.065, 0.935, "Diverge 32, Drift 32 (top) and Diverge 32, Drift 0 (bottom). Measured in the gipfel_mpe "
         "Summit simulator running the official firmware 2.2.", fontsize=9, color=TEXT2)
fig.text(0.065, 0.012, "Offsets from the pitch with Diverge and Drift at 0. One pitch step of the firmware = 0.29 cents.",
         fontsize=8, color=TEXT2)
place_labels()
fig.subplots_adjust(left=0.065, right=0.9, top=0.84, bottom=0.1, wspace=0.22, hspace=0.62)
fig.savefig(OUT, facecolor="white")
print(OUT)
