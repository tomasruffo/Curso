/* Vintage model, firmware side.
 *
 * Stock osc_pitch adds, per voice v and oscillator o (observed, docs/findings
 * "The osc_pitch struct"):
 *     diverge_amount[p] x diverge_rand[3v + o] >> 5     (8.8 semitones)
 *     + osc_drift[3p + o]                                (stock's shared drift)
 * and osc_drift_update (0x08013844) sets osc_drift from its walk times
 * drift_amount[p] (the multiply at 0x08013876, observed).
 *
 * For a part whose sound has Diverge or Drift above 0:
 *   - diverge_amount[p] = 32, so a diverge_rand entry is the offset itself
 *     (1/256 semitone, +-127 = +-49.6 cents), and drift_amount[p] = 0, so
 *     stock's shared drift is 0. Set every tick, and again right after the
 *     param-apply routine's patch_apply_osc (0x08017B54), which puts the
 *     knobs' own values back whenever any oscillator parameter changes.
 *   - The model's offsets go into diverge_rand: a voice's three entries in
 *     voice_alloc, after the voice is chosen and before its osc_pitch calls
 *     (so a new note's first pitch already has them); one oscillator in turn
 *     every tick (each every 48 ms); and, spread over a few ticks, a whole
 *     part when it starts or when Single/Multi changes.
 * The octave the model needs comes from the note, the oscillator's offsets
 * and the master tune, as osc_pitch sums them (without bend and Diverge).
 *
 * Diverge also lowers each voice's envelope peaks a little, by a fixed
 * fraction of its own (vintage_peak): voice_alloc's three peak writes at a
 * note start (0x08016FC2 amp, 0x08016FDA mod env 1, 0x08016FF2 mod env 2)
 * call vintage_env_write instead, which makes the same write with a value
 * never above stock's.
 *
 * Nothing else changes: no osc_pitch wrapper, no other FPGA write, no note
 * handling. A part with both knobs at 0 is not touched; in Single mode only
 * part 0 is. vintage_off puts stock's table and amounts back.
 */

#include "firmware.h"
#include "vintage.h"

/* Names from docs/symbols/summit-2.2-2121.csv. */
extern uint8_t diverge_amount[2];   /* 0x20013898, inferred name; osc_pitch reads it (observed) */
extern uint16_t drift_amount[2];    /* 0x20014B04, inferred name; osc_drift_update multiplies by it */
extern int8_t diverge_rand[48];     /* 0x200007CC: s8 per 3v + o (observed) */
extern uint8_t osc1_pitch[], osc2_pitch[], osc3_pitch[];   /* osc_pitch structs (observed) */
extern volatile uint16_t voice_pitch_out[16];   /* 0x20013EA4: glided note, 8.8 (observed) */
extern volatile int16_t master_tune;            /* 0x20013330: s16 8.8 (observed) */
/* (part, patch): patch -> osc_pitch structs, Diverge, Drift (inferred name);
 * called only from 0x08017B54. Passed r0-r3 through unchanged. */
uint32_t patch_apply_osc(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3);

#define PATCH_DIVERGE 0x2B          /* sound parameter bytes (NRPN 0:9, 0:10) */
#define PATCH_DRIFT 0x2C
#define TABLE_AMOUNT 32
#define WRITES_PER_TICK 12          /* spread a part's start over 2-4 ticks */

static int8_t stock_table[48];
static uint8_t have_stock, table_dirty, last_multi, next, pending_count;
static uint8_t applied[2], touched[2], pending[48], notes[16];
static uint16_t amount_div[2], amount_drift[2];

static uint8_t *osc_struct(uint32_t o)
{
    return o == 0 ? osc1_pitch : o == 1 ? osc2_pitch : osc3_pitch;
}

/* The sound of part p, as the firmware maps it (patches[multi + part]):
 * Single, or Part A / Part B in Multi. */
static const uint8_t *patch_of(uint32_t p)
{
    return patches[(multi_mode ? 1 : 0) + (p & 1)];
}

static uint32_t knob(uint32_t p, uint32_t offset)
{
    uint32_t k = patch_of(p)[offset];
    return k > 127 ? 127 : k;
}

static uint32_t parts_in_use(void)
{
    return multi_mode ? 2 : 1;
}

static uint32_t part_of(uint32_t v)
{
    return multi_mode && v >= 8 ? 1 : 0;
}

/* Oscillator i's pitch in osc_pitch units, without bend, unison, Diverge or
 * Drift: what the model needs for the octave (the findings' formula). */
static int32_t note_pitch(uint32_t i, uint32_t p)
{
    const uint8_t *osc = osc_struct(i % 3);
    uint32_t v = i / 3;
    uint8_t fixed = osc[8 + p];
    int32_t note = fixed ? (int32_t)(fixed - 1) << 8 : voice_pitch_out[v];
    int32_t sum = note + *(const volatile int16_t *)(osc + 4 + 2 * p) - 0x3C00 + master_tune;
    return ((int32_t)(int16_t)sum * 0x5555) >> 14;
}

static void write_entry(uint32_t i, uint32_t p)
{
    int32_t c = vintage_cents_q8(i, amount_div[p], amount_drift[p], note_pitch(i, p));
    diverge_rand[i] = vintage_entry(c);
    table_dirty = 1;
    if (pending[i]) {
        pending[i] = 0;
        pending_count--;
    }
}

static void mark_pending(uint32_t i)
{
    if (!pending[i]) {
        pending[i] = 1;
        pending_count++;
    }
}

/* A part that starts (or whose voices change part): its entries go to 0 at
 * once, so no voice plays a stale value from an earlier setting, and the
 * model's values follow over the next few ticks (a short fade-in from in
 * tune). */
static void start_part(uint32_t p)
{
    for (uint32_t i = 0; i < 48; i++)
        if (part_of(i / 3) == p) {
            if (diverge_rand[i]) {
                diverge_rand[i] = 0;
                table_dirty = 1;
            }
            mark_pending(i);
        }
    applied[p] = 1;
}

/* Our amounts for every part in use whose knobs are up. */
static void set_amounts(void)
{
    for (uint32_t p = 0; p < parts_in_use(); p++)
        if (knob(p, PATCH_DIVERGE) | knob(p, PATCH_DRIFT)) {
            if (!applied[p])
                start_part(p);
            diverge_amount[p] = TABLE_AMOUNT;
            drift_amount[p] = 0;
            touched[p] = 1;
        }
}

static void restore_stock(void)
{
    for (uint32_t i = 0; i < 48; i++) {
        diverge_rand[i] = stock_table[i];
        pending[i] = 0;
    }
    pending_count = 0;
    for (uint32_t p = 0; p < 2; p++) {
        if (touched[p]) {                  /* what patch_apply_osc would set */
            diverge_amount[p] = (uint8_t)knob(p, PATCH_DIVERGE);
            drift_amount[p] = (uint16_t)knob(p, PATCH_DRIFT);
        }
        touched[p] = 0;
        applied[p] = 0;
    }
    table_dirty = 0;
}

/* Hook: the param-apply routine's call of patch_apply_osc (0x08017B54). */
uint32_t vintage_apply_osc(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3)
{
    uint32_t ret = patch_apply_osc(r0, r1, r2, r3);
    if (!vintage_off && have_stock)
        set_amounts();
    return ret;
}

/* Hook: voice_alloc's three envelope peak writes at a note start. Same
 * voice, same parameter, the peak lowered by the voice's own fraction for
 * its part's Diverge; anything else goes through unchanged. */
void vintage_env_write(uint8_t target, uint16_t param, int32_t value)
{
    uint32_t env = param == 0x40 ? 0 : param == 0x43 ? 1 : param == 0x46 ? 2 : 3;
    if (env < 3 && !vintage_off && have_stock && target < 16
        && value >= 0 && value <= VINTAGE_PEAK_MAX) {
        uint32_t a = vintage_amount(knob(part_of(target), PATCH_DIVERGE));
        if (a)
            value = (int32_t)vintage_peak(target, env, a, (uint32_t)value);
    }
    fpga_voice_write(target, param, value);
}

/* From the voice_alloc hook: the voice's entries for its new note, before
 * voice_alloc's osc_pitch calls play them. */
void vintage_note_start(uint32_t voice, uint32_t part)
{
    uint32_t v = voice & 15, p = part & 1;
    if (!vintage_off && have_stock && applied[p])
        for (uint32_t o = 0; o < 3; o++)
            write_entry(3 * v + o, p);
    notes[v] = voice_note[v];
}

void vintage_after_tick(void)
{
    if (!have_stock) {                     /* first tick after boot */
        for (uint32_t i = 0; i < 48; i++)
            stock_table[i] = diverge_rand[i];
        have_stock = 1;
        last_multi = multi_mode ? 1 : 0;
        vintage_init();
        return;
    }
    if (vintage_off) {
        if (table_dirty | touched[0] | touched[1])
            restore_stock();
        return;
    }

    /* Single <-> Multi moves voices between parts: redo every entry. */
    uint8_t multi = multi_mode ? 1 : 0;
    uint32_t remap = multi != last_multi;
    last_multi = multi;

    uint32_t any = 0;
    for (uint32_t p = 0; p < 2; p++) {
        uint32_t on = 0;
        if (p < parts_in_use()) {
            amount_div[p] = (uint16_t)vintage_amount(knob(p, PATCH_DIVERGE));
            amount_drift[p] = (uint16_t)vintage_amount(knob(p, PATCH_DRIFT));
            on = (amount_div[p] | amount_drift[p]) != 0;
        }
        if (on && (!applied[p] || remap))   /* just started: 0 now, the model soon */
            start_part(p);
        if (!on)
            applied[p] = 0;
        any |= on;
    }
    if (!any)
        return;
    set_amounts();

    /* A note that changed without voice_alloc (mono, legato): soon. */
    for (uint32_t v = 0; v < 16; v++) {
        uint8_t n = voice_note[v];
        if (n != notes[v]) {
            notes[v] = n;
            for (uint32_t o = 0; o < 3; o++)
                mark_pending(3 * v + o);
        }
    }

    /* Pending entries, a few per tick. */
    for (uint32_t i = 0, done = 0; pending_count && i < 48 && done < WRITES_PER_TICK; i++)
        if (pending[i]) {
            uint32_t p = part_of(i / 3);
            if (applied[p]) {
                write_entry(i, p);
                done++;
            } else {
                pending[i] = 0;
                pending_count--;
            }
        }

    /* One oscillator in turn: its wander moves, its entry follows. */
    uint32_t i = next;
    next = (uint8_t)(i + 1 < 48 ? i + 1 : 0);
    vintage_step(i);
    uint32_t p = part_of(i / 3);
    if (applied[p])
        write_entry(i, p);
}
