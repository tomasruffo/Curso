"""MPE (patches/mpe, unchanged) plus the vintage oscillator model.

Takes the MPE definition as it is and points its mod_update(1) and
voice_alloc glide hooks at vintage_mod_update / vintage_alloc_glide, which
call MPE's mpe_mod_update / mpe_alloc_glide first and then do the vintage
work (vintage_inner_mpe.c). Every other MPE hook stays as it is; the vintage
hooks MPE doesn't have (patch_apply_osc) are added from patch.py.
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

_RETARGET = {"mpe_mod_update": "vintage_mod_update", "mpe_alloc_glide": "vintage_alloc_glide"}
HOOKS = [(kind, site, expected, _RETARGET.get(sym, sym), why)
         for (kind, site, expected, sym, why) in _mpe.HOOKS]
_mpe_sites = {h[1] for h in HOOKS}
HOOKS += [h for h in _vintage.HOOKS if h[1] not in _mpe_sites]

# MPE must still have exactly the two hooks we take over, at our sites.
assert sum(h[3] in _RETARGET.values() for h in HOOKS) == 2, "MPE's mod_update(1) / alloc glide hooks changed"
assert {h[1] for h in HOOKS if h[3].startswith("vintage_")} == {h[1] for h in _vintage.HOOKS}, "hook sites differ"
assert sum(new != _LABELS.get(new, new) for (_, _, new, *_) in _mpe.PATCHES) == 2, "MPE's labels changed"
