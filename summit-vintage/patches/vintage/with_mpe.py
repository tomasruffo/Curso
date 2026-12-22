"""MPE (patches/mpe, unchanged) plus the vintage oscillator model.

Takes the MPE definition as it is and points its one mod_update(1) hook at
vintage_mod_update, which calls MPE's mpe_mod_update first and then does the
vintage work (vintage_inner_mpe.c). Every other MPE hook stays as it is.
The version labels change to "MPV1", so the boot screen shows which build is
on the synth, and the Filter Diverge factors are the vintage ones (patch.py).
"""

import importlib.util
from pathlib import Path


def _load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


_here = Path(__file__).resolve().parent
_mpe = _load(_here.parent / "mpe" / "patch.py", "patchdef_mpe_for_vintage")
_vintage = _load(_here / "patch.py", "patchdef_vintage_for_mpe")

SOURCE = _mpe.SOURCE
NAME = "mpe-vintage"

_LABELS = {b"MPE3 Ver ": b"MPV1 Ver ", b"MPE3Ver\x00": b"MPV1Ver\x00"}
PATCHES = [(site, old, _LABELS.get(new, new), *rest) for (site, old, new, *rest) in _mpe.PATCHES]
PATCHES.append(_vintage.FLT_PATCH)

SOURCES = [f"../mpe/{s}" for s in _mpe.SOURCES] + [
    "vintage_model.c", "vintage_hooks.c", "vintage_inner_mpe.c"]

_RETARGET = {"mpe_mod_update": "vintage_mod_update"}
HOOKS = [(kind, site, expected, _RETARGET.get(sym, sym), why)
         for (kind, site, expected, sym, why) in _mpe.HOOKS]

# The MPE definition must still have exactly the one hook we take over.
assert sum(h[3] in _RETARGET.values() for h in HOOKS) == 1, "MPE's mod_update(1) hook changed"
assert sum(new != _LABELS.get(new, new) for (_, _, new, *_) in _mpe.PATCHES) == 2, "MPE's labels changed"
