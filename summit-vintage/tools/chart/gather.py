"""Data for docs/reddit/stock-vs-vintage.png: stock vs vintage in gipfel_mpe's simulator.

Run from a gipfel_mpe checkout's tests/ (with this project copied in by
scripts/copy-into-gipfel.sh), once per build, into the folder OUT:
    PYTHONPATH=.:.. OUT=/some/dir python3 -I gather.py 32 stock
    PYTHONPATH=.:.. OUT=/some/dir python3 -I gather.py 32 vintage
The simulator slows down the longer a note is held: 32 s takes about 17 min.
Nothing from the firmware is written to OUT, only pitch offsets in cents."""
import json, os, pathlib, sys, struct, time
sys.path.insert(0, "."); sys.path.insert(0, ".."); sys.path.insert(0, "../tools")
from mpe_expr_sim import osc
from mpe_sim import ROOT, stock_image, stock_summit, summit
import patch

CENT = 4096 / 1200
SECONDS = float(sys.argv[1]) if len(sys.argv) > 1 else 32
OUT = pathlib.Path(os.environ.get("OUT", "."))
TRIAD = (60, 64, 67)
NOTES = list(range(24, 109, 6))


def knobs(s, div, drift):
    s.set_cc_nrpn_receive(True)
    s.nrpn(0, 9, div)
    s.nrpn(0, 10, drift)
    s.tick(40)


def held(s, div, drift, seconds=None):
    seconds = SECONDS if seconds is None else seconds
    s.reset()
    knobs(s, div, drift)
    for n in TRIAD:
        s.note_on(n)
    s.tick(40)
    voices = {s.voice_note(v): v for v in s.active_voices()}
    out = {n: [] for n in TRIAD}
    t = []
    for i in range(max(1, int(seconds * 20))):
        t.append(i * 0.05)
        for n in TRIAD:
            out[n].append(osc(s, voices[n])[0])
        s.tick(50)
        if i % 100 == 0:
            print('held', div, drift, i / 20, time.time(), file=sys.stderr, flush=True)
    return t, out


def keyboard(s, div):
    """Mono: one voice's three oscillators at notes across the keyboard."""
    s.reset()
    knobs(s, div, 0)
    s.nrpn(0, 2, 0)
    s.tick(40)
    out = []
    for n in NOTES:
        s.note_on(n)
        s.tick(60)
        v = s.active_voices()
        assert len(v) == 1, v
        out.append((n, v[0], list(osc(s, v[0]))))
        s.note_off(n)
        s.tick(40)
    return out


def run(s, name):
    t0 = time.time()
    _, base = held(s, 0, 0, 0)
    base = {n: x[0] for n, x in base.items()}
    t, moved = held(s, 32, 32)
    kb0 = keyboard(s, 0)
    kb = keyboard(s, 32)
    print(name, "%.0f s" % (time.time() - t0), file=sys.stderr)
    return {
        "t": t,
        "chord": {str(n): [(p - base[n]) / CENT for p in moved[n]] for n in TRIAD},
        "keyboard": [{"note": n, "voice": v, "cents": [(p - q) / CENT for p, q in zip(o, o0)]}
                     for (n, v, o), (_, _, o0) in zip(kb, kb0)],
    }


WHICH = sys.argv[2]
if WHICH == "stock":
    sim = stock_summit()
else:
    b = patch.build_image(ROOT / "patches" / "vintage" / "patch.py",
                          build_dir=OUT / ("build%d" % SECONDS))
    sim = summit(b.patched, flash_from=stock_image())
json.dump(run(sim, WHICH), open(OUT / ("%s_%d.json" % (WHICH, SECONDS)), "w"))
