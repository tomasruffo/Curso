"""Vintage oscillator model on its own, without MPE (summit-vintage/docs/modelo.md).

The sound's Diverge and Drift knobs drive a model of real analog VCOs
(Prophet-5 / OB-Xa class) instead of stock's fixed table and shared walk.
With both knobs at 0 a sound plays exactly as stock.

  bl hook:     mod_tick's mod_update(1) -> vintage_mod_update: mod_update(1),
               then once per tick the model's offsets into stock's own
               per-voice table (diverge_rand), vintage_hooks.c
  byte patches: version labels "VNT1"; the 16 per-voice Filter Diverge
               factors (a random spread instead of stock's alternating one)

For MPE and the model together use with_mpe.py instead: MPE hooks the same
mod_update(1) call.
"""

SOURCE = "summit-firmware-2.2-build2121.syx"
NAME = "vintage"

# Filter Diverge (patch 0x8B FltDiverge, NRPN 0:48): when it changes, and at
# boot, 0x080168EE reads one s8 factor per voice from this flash table and
# sends 853 + FltDiverge x factor >> 5 as the voice's param 0x4F (observed;
# emulated: the only reader of these 16 bytes, at boot, playing, NRPNs, Multi
# and program change). Stock's factors alternate in sign voice by voice; these
# are a bell-shaped random spread with the same RMS (tools/flt_diverge_table.py,
# seed 5). FltDiverge 0 sends 853 to every voice either way: as stock.
FLT_DIVERGE_FACTORS = 0x08049828
FLT_STOCK = (30, -55, 50, -35, 65, -40, 45, -60, 22, -45, 70, -65, 35, -45, 33, -22)
FLT_VINTAGE = (-36, -35, 49, -87, 11, -85, 68, 27, 80, -5, 36, 5, -16, 25, -40, 2)
FLT_PATCH = (FLT_DIVERGE_FACTORS, bytes(x & 0xFF for x in FLT_STOCK), bytes(x & 0xFF for x in FLT_VINTAGE),
             "FltDiverge per-voice factors (flash, read by 0x080168EE): random spread, not alternating")

PATCHES = [
    (0x0804C3B7, b" Version ", b"VNT1 Ver ", "boot screen label (.data initialiser of RAM 0x20000637)"),
    (0x0804B3E4, b"Version\x00", b"VNT1Ver\x00", "Settings 2/33 SYSTEM item name"),
    FLT_PATCH,
]

SOURCES = ["vintage_model.c", "vintage_hooks.c", "vintage_inner_stock.c"]

MOD_UPDATE = 0x080140C4

# (kind, site, expected original, patch symbol, why); the site is the one
# patches/mpe/patch.py hooks with mpe_mod_update.
HOOKS = [
    ("bl", 0x0801457E, MOD_UPDATE, "vintage_mod_update", "mod_tick -> mod_update(1), last part update of the tick"),
]
