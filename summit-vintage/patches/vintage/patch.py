"""Vintage oscillator model on its own, without MPE (summit-vintage/docs/modelo.md).

The sound's Diverge and Drift knobs drive a model of real analog VCOs
(Prophet-5 / OB-Xa class) instead of stock's fixed table and shared walk.
With both knobs at 0 a sound plays exactly as stock.

  bl hooks:    mod_tick's mod_update(1) -> vintage_mod_update: mod_update(1),
               then once per tick the model's offsets into stock's own
               per-voice table (diverge_rand), vintage_hooks.c;
               voice_alloc's voice_glide -> vintage_alloc_glide: a new note's
               entries before its first osc_pitch;
               the param-apply routine's patch_apply_osc -> vintage_apply_osc:
               our amounts again right after it puts the knobs' back
  byte patches: version labels "VNT1"; the 16 per-voice Filter Diverge
               factors (a random spread instead of stock's alternating one)

For MPE and the model together use with_mpe.py instead: MPE hooks the same
mod_update(1) and voice_alloc glide calls.
"""

SOURCE = "summit-firmware-2.2-build2121.syx"
NAME = "vintage"

# Filter Diverge (patch 0x8B FltDiverge, NRPN 0:48): when it changes, and at
# boot, 0x080168EE reads one s8 factor per voice from this flash table and
# sends 853 + FltDiverge x factor >> 5 as the voice's param 0x4F (observed;
# emulated: the only reader of these 16 bytes, at boot, playing, NRPNs, Multi
# and program change). Stock's factors alternate in sign voice by voice; these
# are a random spread with the same RMS, kept within stock's own -65..70 so
# 0x4F never leaves the range stock sends, and each engine's 8 voices
# averaging 0 so neither Multi part is darker (tools/flt_diverge_table.py,
# seed 6213). FltDiverge 0 sends 853 to every voice either way: as stock.
FLT_DIVERGE_FACTORS = 0x08049828
FLT_STOCK = (30, -55, 50, -35, 65, -40, 45, -60, 22, -45, 70, -65, 35, -45, 33, -22)
FLT_VINTAGE = (19, 38, 62, -60, -58, 20, -51, 30, -61, 46, -16, -65, -44, 42, 57, 41)
FLT_PATCH = (FLT_DIVERGE_FACTORS, bytes(x & 0xFF for x in FLT_STOCK), bytes(x & 0xFF for x in FLT_VINTAGE),
             "FltDiverge per-voice factors (flash, read by 0x080168EE): random spread, not alternating")

PATCHES = [
    (0x0804C3B7, b" Version ", b"VNT1 Ver ", "boot screen label (.data initialiser of RAM 0x20000637)"),
    (0x0804B3E4, b"Version\x00", b"VNT1Ver\x00", "Settings 2/33 SYSTEM item name"),
    FLT_PATCH,
]

SOURCES = ["vintage_model.c", "vintage_hooks.c", "vintage_inner_stock.c"]

MOD_UPDATE = 0x080140C4
VOICE_GLIDE = 0x08013914
PATCH_APPLY_OSC = 0x08017874
FPGA_VOICE_WRITE = 0x08012B94

# (kind, site, expected original, patch symbol, why). patches/mpe/patch.py
# hooks the first two sites too (mpe_mod_update, mpe_alloc_glide); with_mpe.py
# chains them. Nothing else calls patch_apply_osc (0x08017B54 is its one caller).
# The three envelope peak writes are voice_alloc's only writes of 0x40/0x43/0x46
# (and env_peak 0x08013318 is called only there); MPE hooks none of them.
HOOKS = [
    ("bl", 0x0801457E, MOD_UPDATE, "vintage_mod_update", "mod_tick -> mod_update(1), last part update of the tick"),
    ("bl", 0x08016F5C, VOICE_GLIDE, "vintage_alloc_glide", "voice_alloc: voice chosen, before osc_pitch"),
    ("bl", 0x08017B54, PATCH_APPLY_OSC, "vintage_apply_osc", "param apply: patch_apply_osc puts the knobs' amounts back"),
    ("bl", 0x08016FC2, FPGA_VOICE_WRITE, "vintage_env_write", "voice_alloc: amp envelope peak (0x40) at note start"),
    ("bl", 0x08016FDA, FPGA_VOICE_WRITE, "vintage_env_write", "voice_alloc: mod envelope 1 peak (0x43) at note start"),
    ("bl", 0x08016FF2, FPGA_VOICE_WRITE, "vintage_env_write", "voice_alloc: mod envelope 2 peak (0x46) at note start"),
]
