"""The per-voice Filter Diverge factors for the vintage patch.

Stock (firmware 2.2, flash 0x08049828, read only by 0x080168EE): each voice's
filter offset sent to the FPGA (param 0x4F) when FltDiverge (patch 0x8B,
NRPN 0:48) changes is

    853 + FltDiverge x factor[voice] >> 5

and stock's 16 factors alternate in sign voice by voice (one voice brighter,
the next darker), so notes that take consecutive voices alternate too. The
vintage patch replaces them with a random spread, as a real instrument's
voice cards would have, with the same overall spread (RMS), so the knob
covers the same range, and within stock's own -65..70, so the FPGA never
gets a value stock wouldn't send.

    python3 -I tools/flt_diverge_table.py          print the table and its checks
    python3 -I tools/flt_diverge_table.py --check  exit 1 if the table in the
                                                   patch definitions fails a check
"""

import importlib.util
import math
import random
import sys
from pathlib import Path

# The tables as the patch definition writes them (patches/vintage/patch.py).
_spec = importlib.util.spec_from_file_location(
    "vintage_patchdef", Path(__file__).resolve().parent.parent / "patches" / "vintage" / "patch.py")
_patchdef = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_patchdef)
STOCK = _patchdef.FLT_STOCK
VINTAGE = _patchdef.FLT_VINTAGE


def rms(t):
    return math.sqrt(sum(x * x for x in t) / len(t))


def lag1(t):
    """Correlation of each voice's factor with the next voice's."""
    m = sum(t) / len(t)
    num = sum((t[i] - m) * (t[i + 1] - m) for i in range(len(t) - 1))
    den = sum((x - m) ** 2 for x in t)
    return num / den


def problems(t):
    out = []
    if len(t) != 16:
        out.append("16 values")
    if any(not -127 <= x <= 127 for x in t):
        out.append("s8 range")
    if abs(rms(t) - rms(STOCK)) > 0.05 * rms(STOCK):
        out.append(f"RMS {rms(t):.1f} not within 5 % of stock's {rms(STOCK):.1f}")
    if abs(sum(t) / len(t)) > 2:
        out.append(f"mean {sum(t) / len(t):.2f} not about 0")
    # Within stock's own factors (-65..70), so param 0x4F never leaves the
    # range stock sends at the same knob (the FPGA's own limits are unknown).
    if min(t) < min(STOCK) or max(t) > max(STOCK):
        out.append(f"a factor outside stock's {min(STOCK)}..{max(STOCK)}")
    if len(set(t)) != len(t):
        out.append("two voices share a factor")
    # Each engine's 8 voices balanced (Part A is voices 1-8 in Multi, Part B
    # 9-16): stock's halves average 0 and -2.
    for name, half in (("voices 1-8", t[:8]), ("voices 9-16", t[8:])):
        if abs(sum(half) / 8) > 3:
            out.append(f"{name} average {sum(half) / 8:+.1f}, not about 0")
    if abs(lag1(t)) > 0.3:
        out.append(f"neighbouring voices correlate ({lag1(t):+.2f})")
    return out


def generate():
    """The first seed whose gaussian draw, each half centred and the whole
    scaled to stock's RMS, passes."""
    for seed in range(1, 10000):
        r = random.Random(seed)
        g = [r.gauss(0.0, 1.0) for _ in range(16)]
        for half in (slice(0, 8), slice(8, 16)):   # each engine's voices centred on 0
            m = sum(g[half]) / 8
            g[half] = [x - m for x in g[half]]
        scale = rms(STOCK) / rms(g)
        t = tuple(int(round(x * scale)) for x in g)
        if not problems(t):
            return seed, t
    raise SystemExit("no seed found")


if __name__ == "__main__":
    if "--check" in sys.argv:
        p = problems(VINTAGE)
        print("vintage table:", "ok" if not p else "; ".join(p))
        sys.exit(1 if p else 0)
    seed, t = generate()
    print(f"seed {seed}: {t}")
    for name, tab in (("stock", STOCK), ("vintage", VINTAGE)):
        print(f"{name:8s} RMS {rms(tab):5.1f}  mean {sum(tab) / 16:+5.2f}  "
              f"max {max(abs(x) for x in tab):3d}  neighbour correlation {lag1(tab):+.2f}  "
              f"problems: {problems(tab) or 'none'}")
