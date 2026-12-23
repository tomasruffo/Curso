"""The vintage oscillator model in the simulator (patches/vintage). Emulated.

The stock image and the patch get the same input. Diverge is NRPN 0:9 and
Drift NRPN 0:10 (patch +0x2B / +0x2C, 0-127, read from patch_param_desc);
stock applies a change about 20 ms after it arrives, so knobs() waits 40.

The patch writes the model's offsets into stock's own per-voice table
(diverge_rand) once per tick, with diverge_amount 32 and drift_amount 0 for
a part whose sound has Diverge or Drift above 0 (patches/vintage/
vintage_hooks.c). What is checked:

* Diverge and Drift at 0: every oscillator pitch exactly as stock.
* Diverge: the model replaces stock's table values (small, per oscillator).
* Drift: each voice moves on its own. (Stock's drift picks its first random
  target only after 10 s, every 10 / 13.1 / 15.7 s per oscillator, so it
  doesn't move within these short tests.)
* No FPGA write of its own; switched off, stock's table and amounts back.
* CPU: a fraction of a percent, and no tick lost at the synth's CPU rate,
  with MPE too, where the per-call design lost 44 of 300.
* Limits at the extremes, Multi mode, and MPE's per-note bend with the model.
* Filter Diverge (FltDiverge, NRPN 0:48): the same one write of param 0x4F per
  voice as stock, from the vintage factors instead of stock's alternating
  ones; at 0, as stock.
"""

import collections
import importlib.util
import struct

import pytest

from mpe_expr_sim import member_offset, osc
from mpe_sim import ROOT, Mpe, stock_image, stock_summit, summit  # also puts tools/ on sys.path

import patch  # noqa: E402
import patch_build  # noqa: E402

VINTAGE = ROOT / "patches" / "vintage" / "patch.py"
WITH_MPE = ROOT / "patches" / "vintage" / "with_mpe.py"
MPE = ROOT / "patches" / "mpe" / "patch.py"
CENT = 4096 / 1200
OSC_MIN, OSC_MAX = -43691, 43689
CHORD = (48, 55, 60, 64, 67, 72)
DIVERGE_AMOUNT, DRIFT_AMOUNT, DIVERGE_RAND = 0x20013898, 0x20014B04, 0x200007CC
TICK_PHASE, AFTER_MOD_UPDATE_1 = 0x2000577C, 0x08014582
FLT_PARAM = 0x4F

_spec = importlib.util.spec_from_file_location("vintage_patchdef_for_tests", VINTAGE)
_def = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_def)
FLT_STOCK, FLT_VINTAGE = _def.FLT_STOCK, _def.FLT_VINTAGE

_cache = {}


def booted(definition, tmp_path_factory):
    """A SimulatedSummit running the definition's build, reset."""
    if definition not in _cache:
        stock_image()
        if not patch_build.available():
            pytest.skip("arm-none-eabi-gcc not installed")
        b = patch.build_image(definition, build_dir=tmp_path_factory.mktemp(definition.parent.name + "-" + definition.stem))
        _cache[definition] = (summit(b.patched, flash_from=stock_image()), b.blob)
    s, blob = _cache[definition]
    s.reset()
    return s, blob


@pytest.fixture
def stock():
    s = stock_summit()
    s.reset()
    return s


@pytest.fixture
def vint(tmp_path_factory):
    return booted(VINTAGE, tmp_path_factory)[0]


def knobs(s, diverge, drift, channel=1):
    s.set_cc_nrpn_receive(True)
    s.nrpn(0, 9, diverge, channel=channel)
    s.nrpn(0, 10, drift, channel=channel)
    s.tick(40)


def chord(s, notes=CHORD, ms=40, channel=1):
    for n in notes:
        s.note_on(n, channel=channel)
    s.tick(ms)


def by_note(s, voices=None):
    """Note -> (Osc 1, Osc 2, Osc 3) pitch of each sounding voice."""
    return {s.voice_note(v): osc(s, v) for v in (voices if voices is not None else s.active_voices())}


def base(s, notes=CHORD):
    """The pitches with Diverge and Drift at 0, on this image."""
    s.reset()
    knobs(s, 0, 0)
    chord(s, notes)
    out = by_note(s)
    s.reset()
    return out


def table(s):
    return list(struct.unpack("<48b", s.board.read(DIVERGE_RAND, 48)))


# -- identity ---------------------------------------------------------------------------


def test_boot_screen_shows_the_build(vint, tmp_path_factory):
    assert vint.boot_screen()[3].strip().startswith("VNT1 Ver")
    s, _ = booted(WITH_MPE, tmp_path_factory)
    assert s.boot_screen()[3].strip().startswith("MPV1 Ver")


def test_knobs_at_zero_play_exactly_as_stock(stock, vint):
    for s in (stock, vint):
        knobs(s, 0, 0)
        chord(s)
    assert by_note(vint) == by_note(stock)
    assert table(vint) == table(stock)
    for s in (stock, vint):
        s.bend(6000)
        s.tick(60)
    assert by_note(vint) == by_note(stock)


# -- Diverge ------------------------------------------------------------------------------


def test_diverge_is_the_model_not_stocks_table(stock, vint):
    ref = base(stock)
    assert base(vint) == ref
    offsets = {}
    for name, s in (("stock", stock), ("vintage", vint)):
        knobs(s, 32, 0)
        chord(s)
        got = by_note(s)
        offsets[name] = {n: tuple(a - b for a, b in zip(got[n], ref[n])) for n in CHORD}
    assert vint.board.read(DIVERGE_AMOUNT, 1)[0] == 32
    model = [x for o in offsets["vintage"].values() for x in o]
    assert offsets["vintage"] != offsets["stock"]
    assert all(abs(x) <= 10 * CENT for x in model)          # a real instrument: cents, not tens
    assert sum(x != 0 for x in model) >= len(model) // 2   # but it moves them
    # The three oscillators of a voice differ (a step is 0.39 c, so two can round alike).
    assert sum(len(set(o)) > 1 for o in offsets["vintage"].values()) >= len(CHORD) - 2


# -- Drift --------------------------------------------------------------------------------


def osc1_deltas(s, notes=(48, 55, 60, 64), hold_ms=800):
    chord(s, notes)
    v = {s.voice_note(x): x for x in s.active_voices()}
    first = {n: osc(s, v[n])[0] for n in notes}
    s.tick(hold_ms)
    return [osc(s, v[n])[0] - first[n] for n in notes]


def test_drift_moves_each_voice_on_its_own(stock, vint):
    knobs(stock, 0, 64)
    knobs(vint, 0, 64)
    assert struct.unpack("<H", vint.board.read(DRIFT_AMOUNT, 2))[0] == 0   # stock's shared drift off
    d_stock = osc1_deltas(stock)
    d_vint = osc1_deltas(vint)
    assert d_stock == [0, 0, 0, 0]                 # stock's drift: no target before 10 s
    assert max(d_vint) - min(d_vint) >= 3, d_vint  # the model: each voice its own way


# -- the FPGA bus, switching off ---------------------------------------------------------


def writes(s, since):
    return [e for e in s.fpga_events() if e.time_ms >= since]


def test_no_fpga_writes_of_its_own(stock, vint):
    seen = {}
    for name, s in (("stock", stock), ("vintage", vint)):
        knobs(s, 32, 32)
        t = s.time_ms
        chord(s, ms=300)
        w = writes(s, t)
        seen[name] = (len(w), {(e.target, e.param) for e in w}, sum(e.target < 0x10 for e in w))
    (n_stock, kinds_stock, voice_stock), (n_vint, kinds_vint, voice_vint) = seen["stock"], seen["vintage"]
    assert kinds_vint == kinds_stock
    assert abs(voice_vint - voice_stock) <= max(3, voice_stock // 200), (voice_vint, voice_stock)
    assert abs(n_vint - n_stock) <= max(3, n_stock // 100), (n_vint, n_stock)


def test_switched_off_puts_stock_back(stock, tmp_path_factory):
    s, blob = booted(VINTAGE, tmp_path_factory)
    stock_table = table(stock)
    knobs(s, 50, 40)                       # not 32: the knob must differ from the table amount
    chord(s)
    assert table(s) != stock_table
    s.board.write(blob.address("vintage_off"), b"\x01")
    s.tick(5)
    assert table(s) == stock_table
    assert s.board.read(DIVERGE_AMOUNT, 1)[0] == 50                      # the knobs' own values
    assert struct.unpack("<H", s.board.read(DRIFT_AMOUNT, 2))[0] == 40
    s.board.write(blob.address("vintage_off"), b"\x00")


def test_switched_off_after_knobs_at_zero_puts_stock_back(stock, tmp_path_factory):
    """Review C: the table comes back even when the knobs went to 0 first."""
    s, blob = booted(VINTAGE, tmp_path_factory)
    stock_table = table(stock)
    knobs(s, 50, 0)
    chord(s)
    knobs(s, 0, 0)
    s.board.write(blob.address("vintage_off"), b"\x01")
    s.tick(5)
    assert table(s) == stock_table
    s.board.write(blob.address("vintage_off"), b"\x00")


# -- review A and B: re-applied parameters, a new note's first pitch ---------------------


def osc_writes(s, since):
    """(voice, param) -> the values of each oscillator pitch write since then."""
    out = collections.defaultdict(list)
    for e in s.fpga_events(param=(0x000, 0x001, 0x002)):
        if e.time_ms >= since and e.target < 0x10:
            out[(e.target, e.param)].append(e.value)
    return out


def test_oscillator_parameter_changes_make_no_pitch_blip(tmp_path_factory):
    """Review A: changing an oscillator parameter re-runs patch_apply_osc,
    which puts the knobs' amounts back. With Diverge 127 and Drift 0 (a
    static offset) and the bend at 0, the pitches sent must not move at all
    while BendRange (NRPN 0:29) changes back and forth."""
    from unicorn import UC_HOOK_CODE

    s, _ = booted(VINTAGE, tmp_path_factory)
    knobs(s, 127, 0)
    chord(s, ms=80)
    applied = [0]
    h = s.board.uc.hook_add(UC_HOOK_CODE, lambda uc, a, z, u: applied.__setitem__(0, applied[0] + 1),
                            begin=0x08017874, end=0x08017874)
    t = s.time_ms
    for k in range(6):
        s.nrpn(0, 29, 77 if k % 2 == 0 else 76)
        s.tick(15)
    s.board.uc.hook_del(h)
    assert applied[0] >= 3, applied[0]                    # patch_apply_osc really ran
    spread = {k: max(v) - min(v) for k, v in osc_writes(s, t).items()}
    assert spread and max(spread.values()) == 0, {k: v for k, v in spread.items() if v}


def test_a_new_notes_first_pitch_has_its_own_entries(tmp_path_factory):
    """Review B: the pitch voice_alloc sends at note-on already has the
    model's entries for the new note (Diverge 127, Drift 0: it never moves)."""
    s, _ = booted(VINTAGE, tmp_path_factory)
    knobs(s, 127, 0)
    for n in (24, 26, 28, 29, 31, 33):     # low notes first, on some voices
        s.note_on(n)
    s.tick(60)
    for n in (24, 26, 28, 29, 31, 33):
        s.note_off(n)
    s.tick(400)
    t = s.time_ms
    for n in (96, 98, 100, 101, 103, 105):  # then high ones
        s.note_on(n)
    s.tick(100)
    checked = 0
    for k, values in osc_writes(s, t).items():
        # Writes of the old note's pitch still come (idle voices are refreshed
        # every 2 ms, and a refresh queued before note-on can land after
        # voice_alloc's direct write, on stock too): compare only the writes
        # near the new pitch. A stale entry would be off by up to ~250 units.
        steady = values[-1]
        new = [x for x in values if abs(x - steady) < 2 * 341]
        checked += len(new) < len(values)
        assert max(new) - min(new) <= 1, (k, new[:6])   # the new note's first write equals the rest
    assert checked >= 6 * 3 - 3, checked                 # most oscillators really changed note


def test_a_part_that_starts_again_plays_no_stale_entry(tmp_path_factory):
    """Second review: Diverge 127, then 0, then 1 with notes held. The part's
    entries go to 0 when it starts again and the model's follow, so no pitch
    carries a value from the earlier Diverge 127 (before: 25.8 cents)."""
    s, _ = booted(VINTAGE, tmp_path_factory)
    notes = (36, 43, 48, 55, 60, 67)
    ref = base(s, notes)
    knobs(s, 127, 0)
    chord(s, notes, ms=100)
    knobs(s, 0, 0)
    t = s.time_ms
    s.nrpn(0, 9, 1)
    s.tick(60)
    v = {s.voice_note(x): x for x in s.active_voices()}
    worst = 0
    for (voice, param), values in osc_writes(s, t).items():
        note = next((n for n, x in v.items() if x == voice), None)
        if note is None:
            continue
        clean = ref[note][param]
        worst = max(worst, max(abs(x - clean) for x in values))
    assert worst <= 2, worst / CENT       # stock's own Diverge 1 gives about 0.6 c


# -- envelope peaks per voice: level and mod envelope depth -------------------------------

PEAKS = (0x40, 0x43, 0x46)                               # amp, mod env 1, mod env 2
PEAK_SITES = {0x08016FC6, 0x08016FDE, 0x08016FF6}        # after voice_alloc's three peak writes
FPGA_VOICE_WRITE = 0x08012B94


def peak_session(s, diverge=0, drift=0):
    """Notes in poly, unison 2 and mono legato, each at its own velocity, with
    velocity-sensitive envelopes: (voice, param, value) of every peak write."""
    knobs(s, diverge, drift)
    s.nrpn(0, 55, 127)                                   # the envelopes' Velocity amounts
    s.nrpn(0, 60, 96)
    s.nrpn(0, 64, 20)                                    # (below 64: inverted)
    s.tick(40)
    t = s.time_ms
    vel = iter(range(5, 128, 3))

    def play(notes):
        for n in notes:
            s.note_on(n, velocity=next(vel))
            s.tick(30)
            s.note_off(n)
            s.tick(30)

    play((36, 48, 55, 60, 64, 67, 72, 79, 84, 91, 96, 60, 48, 36, 72, 84, 60, 64))   # every voice
    s.nrpn(0, 3, 2)                                      # unison 2
    s.tick(40)
    play((48, 60, 72))
    s.nrpn(0, 3, 0)
    s.nrpn(0, 2, 1)                                      # a mono mode, legato
    s.tick(40)
    s.note_on(48, velocity=next(vel))
    s.tick(30)
    s.note_on(55, velocity=next(vel))
    s.tick(30)
    s.note_off(55)
    s.note_off(48)
    s.tick(40)
    s.nrpn(0, 2, 3)
    s.tick(40)
    return [(e.target, e.param, e.value) for e in s.fpga_events(param=PEAKS) if e.time_ms >= t]


def test_only_voice_alloc_writes_envelope_peaks(stock):
    """The three hooked writes are the only way the peaks reach the FPGA."""
    from unicorn import UC_HOOK_CODE
    from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R1

    callers = collections.Counter()

    def hit(uc, address, size, user):
        if uc.reg_read(UC_ARM_REG_R1) in PEAKS:
            callers[uc.reg_read(UC_ARM_REG_LR) & ~1] += 1

    h = stock.board.uc.hook_add(UC_HOOK_CODE, hit, begin=FPGA_VOICE_WRITE, end=FPGA_VOICE_WRITE)
    writes = peak_session(stock)
    stock.board.uc.hook_del(h)
    assert set(callers) == PEAK_SITES, {hex(a): n for a, n in callers.items()}
    assert sum(callers.values()) == len(writes) >= 3 * 24   # no other path (the queue) sends them


def test_envelope_peaks_at_diverge_0_are_stock(stock, vint):
    assert peak_session(vint, 0, 64) == peak_session(stock, 0, 64)


def test_envelope_peaks_per_voice(stock, vint):
    """Diverge 32: the same writes in the same order; each value at most
    stock's (never below half), a fixed fraction per voice and envelope; the
    loudest voice as stock, the others within 16.8 % (level) or 3 % (mod
    envelope depth) below."""
    ref = peak_session(stock, 32, 0)
    got = peak_session(vint, 32, 0)
    assert [w[:2] for w in got] == [w[:2] for w in ref]
    pairs = collections.defaultdict(list)
    for (v, p, x), (_, _, y) in zip(ref, got):
        assert x // 2 <= y <= x, (v, p, x, y)
        pairs[(v, p)].append((x, y))
    frac = {}
    for k, xy in pairs.items():
        x0, y0 = max(xy)
        if x0 < 256:
            continue
        f = y0 / x0                                        # this voice's fraction, from its largest peak
        assert all(abs(y - x * f) <= 1.5 for x, y in xy), (k, f, xy)   # the same for every note
        frac[k] = f
    level = {v: f for (v, p), f in frac.items() if p == 0x40}
    depth = [f for (v, p), f in frac.items() if p != 0x40]
    assert len(level) == 16
    assert max(level.values()) == 1.0                      # the loudest voice: stock's
    assert min(level.values()) >= 1 - 0.168 - 0.001
    assert max(level.values()) - min(level.values()) > 0.04
    assert depth and min(depth) >= 1 - 0.03 - 0.001
    vint.board.write(_blob_of(vint).address("vintage_off"), b"\x01")
    try:
        assert peak_session(vint, 32, 0) == peak_session(stock, 32, 0)   # off: stock's
    finally:
        vint.board.write(_blob_of(vint).address("vintage_off"), b"\x00")


def _blob_of(s):
    return next(blob for (sim, blob) in _cache.values() if sim is s)


# -- CPU ----------------------------------------------------------------------------------


def blob_instructions_per_ms(s, blob, bend=False, ms=200):
    """Instructions executed inside the patch blob, per millisecond (the
    simulator's budget is 120,000 per millisecond)."""
    from unicorn import UC_HOOK_CODE

    count = [0]

    def hook(uc, address, size, data):
        count[0] += 1

    lo = blob.origin
    h = s.board.uc.hook_add(UC_HOOK_CODE, hook, begin=lo, end=lo + len(blob.data) - 1)
    try:
        t = s.time_ms
        for k in range(ms // 10):
            if bend:
                s.bend(8191 if k % 2 else -8192)
            s.tick(10)
        return count[0] / (s.time_ms - t)
    finally:
        s.board.uc.hook_del(h)


def test_cpu_is_a_fraction_of_a_percent(tmp_path_factory):
    s, blob = booted(VINTAGE, tmp_path_factory)
    chord(s)
    idle = blob_instructions_per_ms(s, blob)
    s.reset()
    knobs(s, 32, 32)
    chord(s)
    held = blob_instructions_per_ms(s, blob)
    bending = blob_instructions_per_ms(s, blob, bend=True)
    # Measured 2026-12-22: about 0.1 %, 0.5 %, about the same bending.
    assert idle < 0.005 * 120000, idle
    assert held < 0.01 * 120000, held
    assert bending < 0.01 * 120000, bending


def test_no_tick_takes_more_than_a_few_thousand_instructions(tmp_path_factory):
    """Review E: the busiest single tick (the first one with the knobs up,
    right after a chord) stays small: the start-up draw happens at boot and
    a part's start is spread over a few ticks."""
    from unicorn import UC_HOOK_CODE

    s, blob = booted(VINTAGE, tmp_path_factory)
    per_tick, count = [], [0]
    lo = blob.origin
    h1 = s.board.uc.hook_add(UC_HOOK_CODE, lambda uc, a, z, u: count.__setitem__(0, count[0] + 1),
                             begin=lo, end=lo + len(blob.data) - 1)

    def tick_end(uc, a, z, u):
        per_tick.append(count[0])
        count[0] = 0

    # One bucket per 1 ms: from one tick's return from mod_update(1) (the hook) to the next.
    h2 = s.board.uc.hook_add(UC_HOOK_CODE, tick_end, begin=AFTER_MOD_UPDATE_1, end=AFTER_MOD_UPDATE_1)
    s.set_cc_nrpn_receive(True)
    for n in CHORD:
        s.note_on(n)
    s.nrpn(0, 9, 127)
    s.nrpn(0, 10, 127)
    s.tick(100)
    s.board.uc.hook_del(h1)
    s.board.uc.hook_del(h2)
    assert per_tick and max(per_tick) < 6000, max(per_tick)


def ticks_and_phases(s, ms=300):
    """mod_tick runs in ms simulated, and the tick phase after mod_update(1)."""
    from unicorn import UC_HOOK_CODE

    seen = collections.Counter()

    def hit(uc, _a, _s, _u):
        seen[uc.mem_read(TICK_PHASE, 1)[0]] += 1

    h = s.board.uc.hook_add(UC_HOOK_CODE, hit, begin=AFTER_MOD_UPDATE_1, end=AFTER_MOD_UPDATE_1)
    try:
        t = s.time_ms
        s.tick(ms)
        return sum(seen.values()), round(s.time_ms - t), seen
    finally:
        s.board.uc.hook_del(h)


@pytest.mark.slow
def test_no_tick_lost_at_the_synths_cpu_rate_with_mpe(tmp_path_factory):
    """At the CPU rate that reproduces the synth (0.3 with the SPI cost,
    tests/test_mpe_slide_timing.py), MPE + vintage with both knobs up keeps
    every 1 kHz tick, as MPE alone does."""
    for definition in (MPE, WITH_MPE):
        s, _ = booted(definition, tmp_path_factory)
        s.set_timing(0.3, spi_cost=True)
        knobs(s, 32, 32)
        chord(s, ms=20)
        ticks, ms, phases = ticks_and_phases(s)
        s.set_timing(1.0)
        assert ticks >= ms - 1, (definition.name, ticks, ms, dict(phases))
        assert max(phases) <= 9 and min(phases) >= 5, (definition.name, dict(phases))  # no tick runs late into the next


# -- limits -------------------------------------------------------------------------------


def test_extreme_settings_stay_within_50_cents_and_range(vint):
    notes = (24, 36, 96, 108)
    ref = base(vint, notes)
    knobs(vint, 127, 127)
    chord(vint, notes, ms=300)
    got = by_note(vint)
    for n in notes:
        for a, b in zip(got[n], ref[n]):
            assert OSC_MIN <= a <= OSC_MAX
            assert abs(a - b) <= 50 * CENT + 1, (n, a - b)


# -- Multi mode ---------------------------------------------------------------------------


def test_multi_each_part_reads_its_own_knobs(stock, vint):
    out = {}
    for name, s in (("stock", stock), ("vintage", vint)):
        s.set_mode("multi")
        _, ch_a, ch_b = s.channels
        knobs(s, 0, 0, channel=ch_a)
        knobs(s, 32, 32, channel=ch_b)
        s.note_on(60, channel=ch_a)
        s.note_on(64, channel=ch_a)
        s.note_on(60, channel=ch_b)
        s.tick(60)
        part_a = [v for v in s.active_voices() if v < 8]
        part_b = [v for v in s.active_voices() if v >= 8]
        out[name] = (by_note(s, part_a), by_note(s, part_b), table(s)[:24])
    assert out["vintage"][0] == out["stock"][0]   # Part A, knobs 0: as stock
    assert out["vintage"][2] == out["stock"][2]   # and its table entries untouched
    assert out["vintage"][1] != out["stock"][1]   # Part B, knobs 32: the model


# -- with MPE -----------------------------------------------------------------------------


def test_mpe_member_bend_still_lands_with_the_model(tmp_path_factory):
    s, blob = booted(WITH_MPE, tmp_path_factory)
    knobs(s, 32, 0)
    m = Mpe(s, blob)
    m.zone_setting(1, 5)   # Lower zone, members 2-6
    m.flag()
    for ch, n in ((2, 60), (3, 64), (4, 67)):
        m.on(n, ch)
    s.tick(20)
    v = {ch: m.bound(ch)[0] for ch in (2, 3, 4)}
    before = {ch: osc(s, x) for ch, x in v.items()}
    s.bend(683, channel=3)  # +4 semitones at the default 48
    s.tick(50)
    shift = member_offset(683)
    after = osc(s, v[3])
    # The bend lands; the model's entry may move a step (0.39 c) with the new octave.
    assert all(abs((a - b) - shift) <= 3 for a, b in zip(after, before[3])), (after, before[3], shift)
    assert osc(s, v[2]) == before[2] and osc(s, v[4]) == before[4]
    m.all_off()


# -- Filter Diverge -----------------------------------------------------------------------


def filter_diverge(s, value, channel=1):
    """The param 0x4F writes per voice after FltDiverge (NRPN 0:48) is set."""
    s.set_cc_nrpn_receive(True)
    t = s.time_ms
    s.nrpn(0, 48, value, channel=channel)
    s.tick(40)
    writes = [e for e in s.fpga_events(param=FLT_PARAM) if e.time_ms >= t and e.target < 0x10]
    return len(writes), {e.target: e.value for e in writes}


@pytest.mark.parametrize("value", [32, 64, 127])
def test_filter_diverge_uses_the_vintage_spread(stock, vint, value):
    n_stock, got_stock = filter_diverge(stock, value)
    n_vint, got_vint = filter_diverge(vint, value)
    assert n_vint == n_stock == 16                                   # one write per voice, as stock
    assert [got_stock[v] for v in range(16)] == [853 + (value * f >> 5) for f in FLT_STOCK]
    assert [got_vint[v] for v in range(16)] == [853 + (value * f >> 5) for f in FLT_VINTAGE]


def test_filter_diverge_at_zero_is_stock(stock, vint):
    filter_diverge(stock, 64)
    filter_diverge(vint, 64)
    assert filter_diverge(vint, 0) == filter_diverge(stock, 0)


def test_filter_diverge_vintage_spread_has_no_pattern():
    """Stock's factors alternate voice by voice; the vintage ones don't, and
    keep stock's overall spread (tools/flt_diverge_table.py checks the rest)."""

    def lag1(t):
        m = sum(t) / len(t)
        return sum((t[i] - m) * (t[i + 1] - m) for i in range(15)) / sum((x - m) ** 2 for x in t)

    def rms(t):
        return (sum(x * x for x in t) / len(t)) ** 0.5

    assert lag1(FLT_STOCK) < -0.8
    assert abs(lag1(FLT_VINTAGE)) <= 0.3
    assert abs(rms(FLT_VINTAGE) - rms(FLT_STOCK)) <= 0.05 * rms(FLT_STOCK)
    assert len(set(FLT_VINTAGE)) == 16
