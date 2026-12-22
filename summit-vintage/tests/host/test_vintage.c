/* Host tests for the vintage patch: the patch's own C (vintage_model.c,
 * vintage_hooks.c, vintage_inner_stock.c) against a stand-in firmware that
 * follows the documented code (gipfel_mpe docs/findings, "The osc_pitch
 * struct"; osc_drift_update at 0x08013844; patch_apply_osc; mod_tick's
 * order as read in the disassembly):
 *
 *   osc_pitch:  note = FixedNote ? (FixedNote - 1) << 8 : voice_pitch_out[v]
 *               sum  = note + offset[p] - 0x3C00 + master_tune
 *                      + diverge_amount[p] x diverge_rand[3v + o] >> 5 + osc_drift[3p + o]
 *               out  = (s16) sum x 0x5555 >> 14                (4,096 per octave)
 *   mod_tick:   osc_pitch for every voice and oscillator, then osc_drift_update
 *               (osc_drift = (walk >> 23) x drift_amount >> 7), then mod_update(0),
 *               mod_update(1) -- the hook
 *   voice_alloc: voice_glide -- the hook -- then osc_pitch x 3 for the new voice
 *   param apply: patch_apply_osc (diverge_amount, drift_amount = the knobs) -- the hook
 *
 * Build and run: tests/host/run.sh
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "firmware.h"
#include "../../patches/vintage/vintage.h"

/* ---- the stand-in firmware ------------------------------------------- */

volatile uint8_t multi_mode;
volatile uint8_t voice_loop_index;
volatile uint8_t voice_note[16];
volatile uint16_t voice_pitch_out[16];
volatile int16_t master_tune = -1487;        /* the default tune */
uint8_t patches[3][0x201];
uint8_t diverge_amount[2];
uint16_t drift_amount[2];
int8_t osc_drift[6];
int8_t diverge_rand[48];
_Alignas(8) uint8_t osc1_pitch[0xC + 64], osc2_pitch[0xC + 64], osc3_pitch[0xC + 64];
static uint8_t *const OSC[3] = { osc1_pitch, osc2_pitch, osc3_pitch };
static int8_t STOCK_TABLE[48];
static int32_t stock_walk[6];                /* osc_drift_update's state */
static int8_t table_played[48];              /* the table as the last osc_pitch calls read it */
static int32_t walk_played[6];               /* stock's walk as the osc_drift they read came from */
static uint8_t knob_at_update[2], knob_played[2];  /* the Drift knob when that osc_drift was made */

static int32_t to_out(int32_t sum) { return ((int32_t)(int16_t)sum * 0x5555) >> 14; }

static uint32_t part_of(uint32_t v) { return multi_mode && v >= 8 ? 1 : 0; }
static const uint8_t *patch_of(uint32_t p) { return patches[(multi_mode ? 1 : 0) + (p & 1)]; }

/* The sum without Diverge and Drift. */
static int32_t clean_sum(uint32_t v, uint32_t o)
{
    uint32_t p = part_of(v);
    int32_t note = OSC[o][8 + p] ? (OSC[o][8 + p] - 1) << 8 : voice_pitch_out[v];
    int16_t off;
    memcpy(&off, OSC[o] + 4 + 2 * p, 2);
    return note + off - 0x3C00 + master_tune;
}

void osc_pitch(uint8_t *osc, uint32_t part)
{
    uint32_t v = voice_loop_index & 15, o = osc[0] % 3, p = part & 1;
    int32_t out = to_out(clean_sum(v, o) + ((diverge_amount[p] * diverge_rand[3 * v + o]) >> 5) + osc_drift[3 * p + o]);
    memcpy(osc + 0xC + 4 * v, &out, 4);
}

void mod_update(uint32_t part) { (void)part; }
void voice_glide(uint32_t part) { (void)part; }

uint32_t patch_apply_osc(uint32_t part, uint32_t r1, uint32_t r2, uint32_t r3)
{
    (void)r1, (void)r2, (void)r3;
    diverge_amount[part & 1] = patch_of(part & 1)[0x2B];
    drift_amount[part & 1] = patch_of(part & 1)[0x2C];
    return 0;
}

static int32_t out_of(uint32_t v, uint32_t o)
{
    int32_t x;
    memcpy(&x, OSC[o] + 0xC + 4 * v, 4);
    return x;
}

static void set_note(uint32_t v, int midi)   /* C4 = 60: sum -1,983 */
{
    voice_pitch_out[v] = (uint16_t)(midi << 8);
    voice_note[v] = (uint8_t)midi;
}

/* A knob or NRPN: the patch byte, then the param-apply routine's call of
 * patch_apply_osc, which the patch hooks. */
static void set_knobs(uint32_t part, int div, int drift)
{
    uint8_t *patch = (uint8_t *)patch_of(part);
    patch[0x2B] = (uint8_t)div;
    patch[0x2C] = (uint8_t)drift;
    vintage_apply_osc(part, 0, 0, 0);
}

/* Any other oscillator parameter change: patch_apply_osc again. */
static void reapply(uint32_t part) { vintage_apply_osc(part, 0, 0, 0); }

static unsigned stock_rng = 12345;
static void stock_drift_update(void)         /* moves on its own, as on the synth */
{
    for (int i = 0; i < 6; i++) {
        stock_rng = stock_rng * 1103515245u + 12345u;
        stock_walk[i] += ((int32_t)(stock_rng >> 1) - (1 << 30) - stock_walk[i]) >> 6;
        osc_drift[i] = (int8_t)(((stock_walk[i] >> 23) * drift_amount[i / 3]) >> 7);
    }
    knob_at_update[0] = patch_of(0)[0x2C];
    knob_at_update[1] = patch_of(1)[0x2C];
}

/* One mod_tick, in the firmware's order. */
static void tick(void)
{
    memcpy(table_played, diverge_rand, 48);
    memcpy(walk_played, stock_walk, sizeof walk_played);
    memcpy(knob_played, knob_at_update, sizeof knob_played);
    for (uint32_t v = 0; v < 16; v++) {
        voice_loop_index = (uint8_t)v;
        for (uint32_t o = 0; o < 3; o++)
            osc_pitch(OSC[o], part_of(v));
    }
    stock_drift_update();
    vintage_mod_update(1);
}

/* voice_alloc giving voice v a new note: voice_glide (hooked), then its osc_pitch calls. */
/* The FPGA writes the patch makes (only vintage_env_write may make any). */
static uint32_t fpga_writes;
static uint8_t fpga_last_target;
static uint16_t fpga_last_param;
static int32_t fpga_last_value;
void fpga_voice_write(uint8_t target, uint16_t param, int32_t value)
{
    fpga_writes++;
    fpga_last_target = target;
    fpga_last_param = param;
    fpga_last_value = value;
}

/* The envelope peaks voice_alloc sends after its osc_pitch calls (stock:
 * env_peak(velocity, the envelope's Velocity knob)); the test chooses them. */
static int32_t note_peak[3] = {0x7FFF, 0x7FFF, 0x7FFF};
static int32_t peak_sent[16][3];
static const uint16_t PEAK_PARAM[3] = {0x40, 0x43, 0x46};

static void note_on(uint32_t v, int midi)
{
    set_note(v, midi);
    voice_loop_index = (uint8_t)v;
    vintage_alloc_glide(part_of(v));
    memcpy(table_played, diverge_rand, 48);
    for (uint32_t o = 0; o < 3; o++)
        osc_pitch(OSC[o], part_of(v));
    for (uint32_t e = 0; e < 3; e++) {
        uint32_t before = fpga_writes;
        vintage_env_write((uint8_t)v, PEAK_PARAM[e], note_peak[e]);
        if (fpga_writes != before + 1 || fpga_last_target != v || fpga_last_param != PEAK_PARAM[e])
            peak_sent[v][e] = -1;          /* not exactly one write, to the same voice and param */
        else
            peak_sent[v][e] = fpga_last_value;
    }
}

/* What stock would play: its own table, and its amounts and drift from the knobs. */
static int32_t stock_out(uint32_t v, uint32_t o)
{
    uint32_t p = part_of(v);
    const uint8_t *patch = patch_of(p);
    int8_t drift = (int8_t)(((walk_played[3 * p + o] >> 23) * knob_played[p]) >> 7);
    return to_out(clean_sum(v, o) + ((patch[0x2B] * STOCK_TABLE[3 * v + o]) >> 5) + drift);
}

static double cents(int32_t units) { return units / 3.41333; }

/* ---- reporting -------------------------------------------------------- */

static int failures;
static void check(int ok, const char *what, const char *fmt, double a, double b)
{
    printf("%s  %s", ok ? "ok  " : "FAIL", what);
    if (fmt)
        printf(fmt, a, b);
    printf("\n");
    if (!ok)
        failures++;
}

static void reset_world(void)
{
    multi_mode = 0;
    memset(patches, 0, sizeof patches);
    vintage_profile = VINTAGE_CEM3340;
    vintage_key_scale = 0;
    for (uint32_t v = 0; v < 16; v++)
        set_note(v, 60);
    for (uint8_t o = 0; o < 3; o++) {        /* +0 index, +4/+6 offsets, +8/+9 FixedNote */
        int16_t off = -496;
        memset(OSC[o], 0, 0xC);
        OSC[o][0] = o;
        memcpy(OSC[o] + 4, &off, 2);
        memcpy(OSC[o] + 6, &off, 2);
    }
    patch_apply_osc(0, 0, 0, 0);
    patch_apply_osc(1, 0, 0, 0);
    vintage_off = 1;                         /* the patch puts stock back and forgets its state */
    tick();
    vintage_off = 0;
    tick();
    vintage_clamp_hits = 0;
}

/* ---- tests ------------------------------------------------------------ */

/* Knobs at 0: the patch touches nothing and every pitch is stock's. With
 * the patch off, the same even with the knobs up, stock's Diverge and
 * Drift included. Switched off at any time, stock's table comes back. */
static void test_off_is_stock(void)
{
    reset_world();
    long diff = 0;
    for (int t = 0; t < 2000; t++) {
        if (t % 20 == 0)
            for (uint32_t v = 0; v < 16; v++)
                note_on(v, 36 + (int)((v * 5 + t / 20) % 48));
        tick();
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++)
                diff += out_of(v, o) != stock_out(v, o);
    }
    check(diff == 0 && !memcmp(diverge_rand, STOCK_TABLE, 48) && !diverge_amount[0] && !drift_amount[0],
          "Diverge 0 + Drift 0: nothing touched, identical to stock", " (%g of %g pitches differ)", (double)diff, 2000.0 * 48);

    vintage_off = 1;
    set_knobs(0, 64, 100);
    diff = 0;
    for (int t = 0; t < 2000; t++) {
        tick();
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++)
                diff += out_of(v, o) != stock_out(v, o);
    }
    check(diff == 0 && !memcmp(diverge_rand, STOCK_TABLE, 48), "patch switched off: identical to stock, knobs up",
          " (%g of %g differ)", (double)diff, 2000.0 * 48);

    /* On, then off at run time: stock's table and the knobs' amounts back. */
    vintage_off = 0;
    for (int t = 0; t < 60; t++)
        tick();
    int was_on = memcmp(diverge_rand, STOCK_TABLE, 48) != 0 && diverge_amount[0] == 32 && drift_amount[0] == 0;
    vintage_off = 1;
    tick();
    check(was_on && !memcmp(diverge_rand, STOCK_TABLE, 48) && diverge_amount[0] == 64 && drift_amount[0] == 100,
          "switched off while on: stock's table and amounts back", NULL, 0, 0);

    /* On, knobs to 0, then off: the table still comes back (review C). */
    vintage_off = 0;
    for (int t = 0; t < 60; t++)
        tick();
    set_knobs(0, 0, 0);
    tick();
    vintage_off = 1;
    tick();
    set_knobs(0, 64, 0);
    tick();
    diff = 0;
    for (uint32_t v = 0; v < 16; v++)
        for (uint32_t o = 0; o < 3; o++)
            diff += out_of(v, o) != stock_out(v, o);
    check(!memcmp(diverge_rand, STOCK_TABLE, 48) && diff == 0, "knobs to 0, then off: stock's table back too", NULL, 0, 0);
    vintage_off = 0;
}

/* Knobs up: stock's shared drift is off and each pitch is the note plus its
 * own table entry, every tick, the first one included. */
static void test_model_through_the_table(void)
{
    reset_world();
    set_knobs(0, 32, 32);
    int amounts = 1, drift_off = 1, exact = 1, in_range = 1, moved = 0;
    for (int t = 0; t < 1000; t++) {
        tick();
        amounts &= diverge_amount[0] == 32 && drift_amount[0] == 0;
        for (int i = 0; i < 3; i++)
            drift_off &= osc_drift[i] == 0;
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++) {
                int32_t x = out_of(v, o);
                exact &= x == to_out(clean_sum(v, o) + table_played[3 * v + o]);
                double c = cents(x - to_out(clean_sum(v, o)));
                in_range &= fabs(c) <= 50.0;
                moved += fabs(c) > 0.05;
            }
    }
    check(amounts, "diverge_amount 32 and drift_amount 0 while on", NULL, 0, 0);
    check(drift_off, "stock's shared drift is 0", NULL, 0, 0);
    check(exact, "each pitch = note + its own table entry, from the first tick", NULL, 0, 0);
    check(in_range, "offset within +-50 cents", NULL, 0, 0);
    check(moved > 1000 * 48 / 2, "the model moves the pitches", " (%g of %g moved)", (double)moved, 1000.0 * 48);

    int all = 1;
    for (uint32_t i = 0; i < 48; i++)
        all &= diverge_rand[i] == vintage_entry(vintage_cents_q8(i, 32, 32, to_out(clean_sum(i / 3, i % 3))))
               || abs(diverge_rand[i] - vintage_entry(vintage_cents_q8(i, 32, 32, to_out(clean_sum(i / 3, i % 3))))) <= 1;
    check(all, "after starting, every entry is the model's", NULL, 0, 0);
}

/* Review A: any oscillator parameter change re-runs patch_apply_osc, which
 * puts the knobs' amounts back; the patch sets its own again at once, so no
 * tick plays the knob x the model's entries, nor stock's drift. */
static void test_param_apply_no_blip(void)
{
    static const int knob_sets[][2] = { { 127, 0 }, { 100, 64 }, { 64, 32 } };
    for (int k = 0; k < 3; k++) {
        reset_world();
        for (uint32_t v = 0; v < 16; v++)
            note_on(v, 24 + 5 * (int)v);
        set_knobs(0, knob_sets[k][0], knob_sets[k][1]);
        int worst = 0, drift_leak = 0;
        for (int t = 0; t < 600; t++) {
            if (t % 7 == 3)
                reapply(0);
            tick();
            for (int i = 0; i < 3; i++)
                drift_leak |= osc_drift[i] != 0;
            for (uint32_t v = 0; v < 16; v++)
                for (uint32_t o = 0; o < 3; o++) {
                    int d = abs(out_of(v, o) - to_out(clean_sum(v, o) + table_played[3 * v + o]));
                    if (d > worst)
                        worst = d;
                }
        }
        char what[96];
        snprintf(what, sizeof what, "oscillator params re-applied at Diverge %d / Drift %d: no blip, no stock drift",
                 knob_sets[k][0], knob_sets[k][1]);
        check(worst == 0 && !drift_leak, what, " (worst %g unit(s)%.0s)", worst, 0);
    }
}

/* Review B: a new note's first pitch, from voice_alloc, already has the
 * model's entries for that note (no tick in between). */
static void test_new_note_first_pitch(void)
{
    reset_world();
    for (uint32_t v = 0; v < 16; v++)
        note_on(v, 24 + (int)v);              /* C1..D#2 */
    set_knobs(0, 127, 0);
    for (int t = 0; t < 100; t++)
        tick();
    int worst = 0;
    for (uint32_t v = 0; v < 16; v++) {
        note_on(v, 96 + (int)v);              /* C7..D#8, first pitch now */
        for (uint32_t o = 0; o < 3; o++) {
            int32_t want = to_out(clean_sum(v, o) + vintage_entry(vintage_cents_q8(3 * v + o, vintage_amount(127), 0,
                                                                                  to_out(clean_sum(v, o)))));
            int d = abs(out_of(v, o) - want);
            if (d > worst)
                worst = d;
        }
    }
    check(worst == 0, "a new note's first pitch has its own entries (Diverge 127, C1 -> C8)", " (worst %g unit(s)%.0s)", worst, 0);
}

/* Review F: in Single mode only part 0 is touched, whatever the Part A/B
 * buffers hold. */
static void test_single_mode_leaves_part_1(void)
{
    reset_world();
    patches[1][0x2B] = 64;                    /* Part A / B buffers, not playing */
    patches[2][0x2B] = 64;
    patches[2][0x2C] = 64;
    diverge_amount[1] = 7;                    /* whatever stock left there */
    drift_amount[1] = 9;
    set_knobs(0, 0, 0);
    for (int t = 0; t < 100; t++) {
        if (t % 9 == 0)
            reapply(0);
        tick();
    }
    check(diverge_amount[1] == 7 && drift_amount[1] == 9 && !memcmp(diverge_rand, STOCK_TABLE, 48),
          "Single mode, knobs 0: part 1 and the table untouched", NULL, 0, 0);
}

/* Second review: a part that starts again (knobs 0 -> up) with notes held
 * plays no stale entry from an earlier, stronger setting: its entries go to
 * 0 at once and the model's follow. */
static void test_restart_plays_no_stale_entry(void)
{
    reset_world();
    for (uint32_t v = 0; v < 16; v++)
        note_on(v, 30 + 4 * (int)v);
    set_knobs(0, 127, 0);
    for (int t = 0; t < 100; t++)
        tick();
    set_knobs(0, 0, 0);
    for (int t = 0; t < 20; t++)
        tick();
    set_knobs(0, 1, 0);                       /* back on, at the smallest setting */
    int worst = 0;
    for (int t = 0; t < 20; t++) {
        tick();
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++) {
                int d = abs(out_of(v, o) - to_out(clean_sum(v, o)));
                if (d > worst)
                    worst = d;
            }
    }
    check(worst <= 1, "Diverge 127 -> 0 -> 1, notes held: no stale entry plays", " (worst %g unit(s)%.0s)", worst, 0);
}

/* Every one of the 16 voices has its own character (stock's voices 8-15
 * copy 0-7), and the three oscillators of a voice differ. */
static void test_voices_unique(void)
{
    reset_world();
    int same = 0;
    for (uint32_t i = 0; i < 24; i++) {
        const struct vintage_osc *a = vintage_osc_state(i), *b = vintage_osc_state(i + 24);
        same += a->bias_u == b->bias_u || a->scale_u == b->scale_u || a->tempco_u == b->tempco_u;
    }
    check(same == 0, "voices 9-16 have their own character, not a copy of 1-8", " (%g of %g share a value)", same, 24);
    same = 0;
    for (uint32_t v = 0; v < 16; v++)
        for (uint32_t o = 1; o < 3; o++)
            same += vintage_osc_state(3 * v)->bias_u == vintage_osc_state(3 * v + o)->bias_u;
    check(same == 0, "the three oscillators of a voice differ", " (%g of %g equal)", same, 32);
}

/* Drift: each voice wanders on its own (stock: one walk for all voices). */
static void test_drift_independent(void)
{
    reset_world();
    set_knobs(0, 0, 32);
    enum { SECONDS = 600, EVERY = 50 };
    static double s[16][SECONDS * 1000 / EVERY];
    int n = 0;
    for (int t = 0; t < SECONDS * 1000; t++) {
        tick();
        if (t % EVERY == 0) {
            for (uint32_t v = 0; v < 16; v++)
                s[v][n] = cents(out_of(v, 0) - to_out(clean_sum(v, 0)));
            n++;
        }
    }
    double mean[16], sd[16], sd_min = 1e9, sd_avg = 0;
    for (int v = 0; v < 16; v++) {
        double m = 0, q = 0;
        for (int i = 0; i < n; i++)
            m += s[v][i];
        m /= n;
        for (int i = 0; i < n; i++)
            q += (s[v][i] - m) * (s[v][i] - m);
        mean[v] = m;
        sd[v] = sqrt(q / n);
        sd_avg += sd[v] / 16;
        if (sd[v] < sd_min)
            sd_min = sd[v];
    }
    double corr_abs = 0;
    int pairs = 0;
    for (int a = 0; a < 16; a++)
        for (int b = a + 1; b < 16; b++) {
            double c = 0;
            for (int i = 0; i < n; i++)
                c += (s[a][i] - mean[a]) * (s[b][i] - mean[b]);
            corr_abs += fabs(c / n / (sd[a] * sd[b]));
            pairs++;
        }
    corr_abs /= pairs;
    check(sd_min > 0.3, "all 16 voices wander", " (smallest sd %.2f c, mean %.2f c)", sd_min, sd_avg);
    check(sd_avg > 0.6 && sd_avg < 1.6, "Drift 32 at C4 (CEM3340): about 1 cent sd", " (%.2f c, want %.1f-1.6)", sd_avg, 0.6);
    check(corr_abs < 0.4, "voices move independently", " (mean |correlation| %.2f, want < %.1f)", corr_abs, 0.4);
}

/* The model's shape, on its pure functions. */
static void test_shape(void)
{
    reset_world();
    int32_t c4 = VINTAGE_C4;
    int lin = 1;
    for (uint32_t i = 0; i < 48; i++) {
        int32_t a = vintage_offset(i / 3, i % 3, 32, 32, c4);
        int32_t b = vintage_offset(i / 3, i % 3, 64, 64, c4);
        lin &= abs(b - 2 * a) <= 2;
    }
    check(lin, "knob 64 = twice knob 32", NULL, 0, 0);
    check(vintage_amount(127) > 8 * 32, "knob 127 = a neglected instrument (amount)", " (%.0f / 32 = %.1fx)", vintage_amount(127), vintage_amount(127) / 32.0);

    double sd4 = 0, sd7 = 0;
    for (uint32_t i = 0; i < 48; i++) {
        double a = cents(vintage_offset(i / 3, i % 3, 32, 0, c4));
        double b = cents(vintage_offset(i / 3, i % 3, 32, 0, c4 + 3 * 4096));
        sd4 += a * a / 48;
        sd7 += b * b / 48;
    }
    check(sqrt(sd7) > 1.5 * sqrt(sd4), "Diverge spreads more three octaves up (tracking)", " (C4 %.2f c, C7 %.2f c rms)", sqrt(sd4), sqrt(sd7));

    int32_t hi = VINTAGE_C0 + (int32_t)(log2(8400.0 / 16.3516) * 4096);
    int32_t lo = 2 * c4 - hi;
    for (int prof = 0; prof < 2; prof++) {
        vintage_profile = (uint8_t)prof;
        double droop = 0;
        for (uint32_t i = 0; i < 48; i++)
            droop += cents(vintage_offset(i / 3, i % 3, 32, 0, hi) + vintage_offset(i / 3, i % 3, 32, 0, lo)
                           - 2 * vintage_offset(i / 3, i % 3, 32, 0, c4)) / 48;
        if (prof == VINTAGE_SSM2030)
            check(droop < -1.0 && droop > -3.5, "SSM2030: 8.4 kHz goes flat ~2 cents (2030 reset time)", " (%.2f c, Profit-5: %.1f)", droop, -1.8);
        else
            check(droop < -0.1 && droop > -0.8, "CEM3340: 8.4 kHz goes flat a little", " (%.2f c, Profit-5: %.1f)", droop, -0.2);
    }
    vintage_profile = VINTAGE_CEM3340;

    int ok = 1;
    for (uint32_t i = 0; i < 48; i++) {
        int32_t up = c4 + 4096, down = c4 - 4096;
        vintage_key_scale = 0;
        int32_t a = vintage_offset(i / 3, i % 3, 32, 32, up), b = vintage_offset(i / 3, i % 3, 32, 32, down);
        vintage_key_scale = -128;
        int32_t a2 = vintage_offset(i / 3, i % 3, 32, 32, up), b2 = vintage_offset(i / 3, i % 3, 32, 32, down);
        ok &= abs(2 * a2 - a) <= 2 && abs(b2 - 2 * b) <= 2;
    }
    vintage_key_scale = 0;
    check(ok, "key scale -100%: half an octave up, double an octave down", NULL, 0, 0);

    int round_ok = 1;
    for (int32_t q8 = -VINTAGE_MAX_Q8; q8 <= VINTAGE_MAX_Q8; q8 += 7) {
        int32_t want = q8 > 12700 ? 12700 : q8 < -12700 ? -12700 : q8;   /* +-127 = +-49.6 c */
        round_ok &= abs(vintage_entry(q8) * 100 - want) <= 50;          /* within half a step (0.2 c) */
    }
    check(round_ok, "table entry = the offset in 1/256 semitone, rounded, +-127", NULL, 0, 0);
}

/* Multi mode: each part reads its own sound's knobs; Part A at 0 is not
 * touched. Switching Single -> Multi redoes the entries. */
static void test_multi(void)
{
    reset_world();
    multi_mode = 1;
    set_knobs(0, 0, 0);     /* Part A: as stock */
    set_knobs(1, 32, 32);   /* Part B: the model */
    long a_diff = 0, b_diff = 0, a_table = 0;
    for (int t = 0; t < 200; t++) {
        tick();
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++) {
                int d = out_of(v, o) != stock_out(v, o);
                if (v < 8) {
                    a_diff += d;
                    a_table += diverge_rand[3 * v + o] != STOCK_TABLE[3 * v + o];
                } else {
                    b_diff += d;
                }
            }
    }
    check(a_diff == 0 && a_table == 0 && diverge_amount[0] == 0, "Multi: Part A (knobs 0) not touched, plays as stock", " (%g differ)", (double)a_diff, 0);
    check(b_diff > 200 * 24 / 2, "Multi: Part B (knobs 32) uses the model", " (%g of %g differ)", (double)b_diff, 200.0 * 24);

    /* Single with the model on, then Multi with Part A on: Part A's entries redone within a few ticks. */
    reset_world();
    set_knobs(0, 64, 0);
    for (int t = 0; t < 60; t++)
        tick();
    multi_mode = 1;
    set_knobs(0, 32, 0);
    set_knobs(1, 0, 0);
    for (int t = 0; t < 6; t++)
        tick();
    int ok = 1;
    for (uint32_t i = 0; i < 24; i++)
        ok &= abs(diverge_rand[i] - vintage_entry(vintage_cents_q8(i, 32, 0, to_out(clean_sum(i / 3, i % 3))))) <= 0;
    check(ok, "Single -> Multi: Part A's entries redone within 6 ticks", NULL, 0, 0);
    multi_mode = 0;
}

/* Limits, and 30 minutes at normal settings. */
static void test_limits_and_long_run(void)
{
    reset_world();
    set_knobs(0, 127, 127);
    vintage_key_scale = 127;
    vintage_profile = VINTAGE_SSM2030;
    int ok = 1;
    for (int t = 0; t < 60000; t++) {
        if (t % 50 == 0)
            for (uint32_t v = 0; v < 16; v++)
                note_on(v, v & 1 ? 0 : 120);
        tick();
        for (uint32_t v = 0; v < 16; v++)
            for (uint32_t o = 0; o < 3; o++) {
                int32_t x = out_of(v, o);
                ok &= x >= -43691 && x <= 43689 && fabs(cents(x - to_out(clean_sum(v, o)))) <= 50.0;
            }
    }
    check(ok, "extreme settings: within +-50 c and osc_pitch's range", " (limit used %g times, as expected%.0s)", vintage_clamp_hits, 0);

    reset_world();
    set_knobs(0, 32, 32);
    double g2 = 0, b2 = 0;
    int32_t gmax = 0, bmax = 0;
    long n = 0;
    for (int t = 0; t < 30 * 60 * 1000; t++) {
        if (t % 1000 == 0)
            for (uint32_t v = 0; v < 16; v++)
                note_on(v, 24 + (int)((v * 7 + t / 1000) % 72));   /* C1..B6, a new note every second */
        tick();
        if (t % 100 == 0) {
            int32_t g = vintage_global_temp(), b = vintage_osc_state(t / 100 % 48)->band[0];
            g2 += (double)g * g;
            b2 += (double)b * b;
            if (abs(g) > gmax) gmax = abs(g);
            if (abs(b) > bmax) bmax = abs(b);
            n++;
        }
    }
    check(vintage_clamp_hits == 0, "30 minutes at knobs 32, C1-B6: limit never used", " (%g hits%.0s)", vintage_clamp_hits, 0);
    double gsd = sqrt(g2 / n) / 65536, bsd = sqrt(b2 / n) / 65536;
    check(gsd > 0.4 && gsd < 1.8 && gmax < 6 * 65536, "temperature stays bounded, about 1 degC sd", " (sd %.2f, max %.2f degC)", gsd, gmax / 65536.0);
    check(bsd > 0.7 && bsd < 1.3 && bmax < 6 * 65536, "1/f wander stays bounded, sd about 1", " (sd %.2f, max %.2f)", bsd, bmax / 65536.0);
}

/* Envelope peaks per voice: Diverge 0 or vintage_off sends stock's peaks;
 * with Diverge up, one write each, never above stock's, a fixed fraction per
 * voice within the documented range, the same for every note on that voice. */
static void test_envelope_peaks(void)
{
    static const int32_t peaks[] = {0x7FFF, 20472, 512, 1, 0};
    reset_world();
    set_knobs(0, 0, 64);                                      /* Drift only */
    for (int t = 0; t < 2; t++)
        tick();
    int same = 1;
    for (uint32_t k = 0; k < 5; k++)
        for (uint32_t v = 0; v < 16; v++) {
            note_peak[0] = note_peak[1] = note_peak[2] = peaks[k];
            note_on(v, 60);
            for (uint32_t e = 0; e < 3; e++)
                same &= peak_sent[v][e] == peaks[k];
        }
    check(same, "envelope peaks: Diverge 0, one write each, stock's values", NULL, 0, 0);

    set_knobs(0, 32, 0);
    tick();
    vintage_off = 1;
    same = 1;
    for (uint32_t v = 0; v < 16; v++) {
        note_peak[0] = note_peak[1] = note_peak[2] = 0x7FFF;
        note_on(v, 60);
        for (uint32_t e = 0; e < 3; e++)
            same &= peak_sent[v][e] == 0x7FFF;
    }
    vintage_off = 0;
    check(same, "envelope peaks: patch off, stock's values", NULL, 0, 0);

    /* Diverge 32: the fraction per voice, from the full peak. */
    double lo[3] = {1, 1, 1}, hi[3] = {0, 0, 0}, sum[3] = {0, 0, 0};
    int ok = 1, steady = 1, monotone = 1;
    for (uint32_t v = 0; v < 16; v++) {
        note_peak[0] = note_peak[1] = note_peak[2] = 0x7FFF;
        note_on(v, 48);
        int32_t first[3] = {peak_sent[v][0], peak_sent[v][1], peak_sent[v][2]};
        for (uint32_t e = 0; e < 3; e++) {
            double f = first[e] / 32767.0;
            ok &= first[e] >= 0 && first[e] <= 0x7FFF;
            lo[e] = f < lo[e] ? f : lo[e];
            hi[e] = f > hi[e] ? f : hi[e];
            sum[e] += f;
        }
        for (int n = 0; n < 5; n++) {                         /* other notes, later: the same */
            for (int t = 0; t < 7; t++)
                tick();
            note_on(v, 36 + 12 * n);
            for (uint32_t e = 0; e < 3; e++)
                steady &= peak_sent[v][e] == first[e];
        }
        for (uint32_t k = 1; k < 5; k++) {                    /* lower peaks: never raised, order kept */
            note_peak[0] = note_peak[1] = note_peak[2] = peaks[k];
            note_on(v, 60);
            for (uint32_t e = 0; e < 3; e++)
                monotone &= peak_sent[v][e] >= 0 && peak_sent[v][e] <= peaks[k]
                            && peak_sent[v][e] >= peaks[k] / 2;
        }
    }
    check(ok, "envelope peaks, Diverge 32: one write each, within 0..0x7FFF", NULL, 0, 0);
    check(steady, "envelope peaks: the same fraction for every note on a voice", NULL, 0, 0);
    check(monotone, "envelope peaks: never above stock's, never below half", NULL, 0, 0);
    check(lo[0] >= 1 - 0.168 - 1e-4 && hi[0] <= 1 && hi[0] - lo[0] > 0.06,
          "level per voice at Diverge 32: within 0..-16.8 %, spread out",
          " (%.1f %% to %.1f %%)", 100 * (lo[0] - 1), 100 * (hi[0] - 1));
    check(hi[0] == 1 && sum[0] / 16 > 1 - 0.168 * 0.5 && sum[0] / 16 < 1 - 0.168 * 0.1,
          "level per voice at Diverge 32: the loudest voice as stock, a few % lower on average",
          " (%.1f %%)", 100 * (sum[0] / 16 - 1), 0);
    check(lo[1] >= 1 - 0.03 - 1e-4 && lo[2] >= 1 - 0.03 - 1e-4 && hi[1] - lo[1] > 0.005,
          "mod envelope depth per voice at Diverge 32: within 0..-3 %",
          " (env 1 down to %.2f %%, env 2 down to %.2f %%)", 100 * (lo[1] - 1), 100 * (lo[2] - 1));

    /* Voices differ from each other (each its own fixed fraction). */
    double before = 0;
    note_peak[0] = 0x7FFF;
    note_on(5, 60);
    before = peak_sent[5][0];
    int other = 0;
    for (uint32_t v = 0; v < 16; v++)
        if (v != 5 && peak_sent[v][0] != before)
            other = 1;
    check(other, "level per voice: voices differ from each other", NULL, 0, 0);

    /* Diverge 64 twice the fraction; 127 never below half. */
    set_knobs(0, 64, 0);
    tick();
    double lo64 = 1;
    for (uint32_t v = 0; v < 16; v++) {
        note_peak[0] = 0x7FFF;
        note_on(v, 60);
        double f = peak_sent[v][0] / 32767.0;
        lo64 = f < lo64 ? f : lo64;
    }
    set_knobs(0, 127, 0);
    tick();
    double lo127 = 1;
    for (uint32_t v = 0; v < 16; v++) {
        note_peak[0] = 0x7FFF;
        note_on(v, 60);
        double f = peak_sent[v][0] / 32767.0;
        lo127 = f < lo127 ? f : lo127;
    }
    check(lo64 >= 1 - 2 * 0.168 - 1e-4 && 1 - lo64 > 1.5 * (1 - lo[0]),
          "level per voice at Diverge 64: about twice as far", " (lowest %.1f %%)", 100 * (lo64 - 1), 0);
    check(lo127 >= 0.5 - 1e-4, "level per voice at Diverge 127: never below half", " (lowest %.1f %%)",
          100 * (lo127 - 1), 0);

    /* Multi: Part B's voices follow Part B's Diverge only. */
    multi_mode = 1;
    set_knobs(0, 0, 0);                                       /* in Multi: 0 = Part A, 1 = Part B */
    set_knobs(1, 0, 0);
    tick();
    set_knobs(0, 32, 0);                                      /* Part A up, Part B at 0 */
    tick();
    int partb_stock = 1, parta_moved = 0;
    for (uint32_t v = 0; v < 16; v++) {
        note_peak[0] = 0x7FFF;
        note_on(v, 60);
        if (v >= 8)
            partb_stock &= peak_sent[v][0] == 0x7FFF;
        else
            parta_moved |= peak_sent[v][0] != 0x7FFF;
    }
    multi_mode = 0;
    check(partb_stock && parta_moved, "envelope peaks in Multi: each part by its own Diverge", NULL, 0, 0);
    note_peak[0] = note_peak[1] = note_peak[2] = 0x7FFF;
}

int main(void)
{
    for (int i = 0; i < 48; i++)
        STOCK_TABLE[i] = (int8_t)((i * 7) % 23 - 11);       /* stock-like +-11 */
    for (int i = 0; i < 6; i++)
        stock_walk[i] = (i - 3) * (1 << 28);
    memcpy(diverge_rand, STOCK_TABLE, 48);
    test_off_is_stock();
    test_model_through_the_table();
    test_param_apply_no_blip();
    test_new_note_first_pitch();
    test_single_mode_leaves_part_1();
    test_restart_plays_no_stale_entry();
    test_voices_unique();
    test_drift_independent();
    test_shape();
    test_multi();
    test_limits_and_long_run();
    test_envelope_peaks();
    printf("%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
