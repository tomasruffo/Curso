/* Vintage oscillator model for the Novation Summit (firmware 2.2, build 2121):
 * the sound's Diverge and Drift knobs drive a model of real analog VCOs
 * instead of stock's fixed table and shared random walk.
 *
 * Model and sources: docs/modelo.md. Short version, per voice v and
 * oscillator o, in cents:
 *
 *   static (Diverge)  autotune residual + tracking error x octaves from C4
 *                     + flat top end from the reset time (cents grow with f)
 *   moving (Drift)    temperature (whole synth + this voice) x tempco
 *                     x octaves above C0, + slow 1/f wander of the oscillator
 *
 *   total = (static x Diverge + moving x Drift) / 32, x key scale, +-50 cents
 *
 * Knob 32 is a typical real instrument, 64 twice that; above 64 it grows
 * fast (a neglected instrument). Knobs at 0 leave the sound as stock.
 *
 * How it reaches the sound (vintage_hooks.c): stock osc_pitch already adds a
 * per-voice, per-oscillator term, diverge_amount[part] x diverge_rand[3v+o]
 * >> 5. Once per tick the patch sets diverge_amount to 32 (the entry is then
 * the offset itself, in 1/256 semitone) and drift_amount to 0 (stock's
 * shared drift off), and writes the model's offsets into diverge_rand. No
 * osc_pitch wrapper, no note handling; parts with both knobs at 0 are not
 * touched at all.
 *
 * Diverge also gives each voice a slightly lower level and mod envelope
 * depth of its own: voice_alloc's three envelope peak writes at a note
 * start go through vintage_env_write, the same write with a value never
 * above stock's. No other FPGA write, and no new one.
 */
#ifndef VINTAGE_H
#define VINTAGE_H

#include <stdint.h>

#define VINTAGE_VOICES 16
#define VINTAGE_OSCS 3
#define VINTAGE_N (VINTAGE_VOICES * VINTAGE_OSCS)

/* osc_pitch's result: 4,096 per octave, C4 at -2,644 with the default tune
 * (docs/findings, "The osc_pitch struct": the sum is -1,983 at C4, x 4/3). */
#define VINTAGE_C4 (-2644)
#define VINTAGE_C0 (VINTAGE_C4 - 4 * 4096)
#define VINTAGE_MAX_Q8 (50 * 256)            /* the most it may move a pitch */
#define VINTAGE_PEAK_MAX 0x7FFF              /* the highest envelope peak stock sends */

/* Oscillator chip families. */
enum { VINTAGE_CEM3340, VINTAGE_SSM2030, VINTAGE_PROFILES };

/* One chip family at knob 32. Every number and its source is in docs/modelo.md. */
struct vintage_profile {
    uint16_t bias_q8;           /* autotune residual, uniform +-, cents Q8 */
    uint16_t scale_q8;          /* tracking error, bell within +-, cents per octave Q8 */
    uint16_t reset_ns;          /* reset time the high-frequency trim leaves, ns */
    uint16_t tempco_q8;         /* scale tempco residual, uniform +-, cents/octave/degC Q8 */
    uint16_t noise_q8;          /* 1/f wander, standard deviation, cents Q8 */
    /* Reserved for later steps (drawn, not applied yet): */
    uint16_t env_spread_q12;    /* #3: per-voice envelope time spread, fraction Q12 */
    uint16_t cutoff_spread_q8;  /* filter: per-voice cutoff spread, cents Q8 */
};

/* Character of one oscillator: random numbers drawn once, -1..+1 in Q15,
 * scaled by the profile when used (so a profile change needs no redraw). */
struct vintage_osc {
    int16_t bias_u, scale_u, tempco_u, reset_u;
    int32_t band[2];            /* 1/f wander: ~0.1 Hz and ~0.4 Hz bands, Q16, sd 1 */
};

/* Character of one voice, drawn once at start-up from a fixed seed, so each
 * voice keeps the same character every time the synth starts. */
struct vintage_voice {
    int32_t temp;               /* this voice's temperature offset, Q16 degC */
    int16_t env_u[3];           /* [1], [2]: mod envelope 1 and 2 depth, -1..+1 Q15;
                                   [0] reserved (envelope times are per part on the FPGA) */
    int16_t level_u;            /* amp envelope peak (the voice's level), -1..+1 Q15 */
    int16_t cutoff_u;           /* filter: cutoff offset, -1..+1 Q15 (reserved) */
};

/* Envelope peaks per voice. At a note start the firmware sends each voice
 * the peak of its three envelopes after velocity (0..0x7FFF): amp (its
 * level), mod envelope 1 and mod envelope 2. Each voice's peaks come out a
 * little lower than stock's, by a fixed fraction of its own, never higher,
 * so the value stays within what stock sends. The voice with the lowest
 * draw keeps stock's peak; the others are lower by up to the range below
 * at Diverge 32 (vintage_amount scales it), and never by more than half.
 * Sources and assumptions: docs/modelo.md. */
#define VINTAGE_LEVEL_RANGE_Q15 5505   /* 16.8 % (0..-1.6 dB): OB-Xf's Level Slop default, +-8.4 % */
#define VINTAGE_DEPTH_RANGE_Q15 983    /* 3 %: mod envelope depth, assumed */
#define VINTAGE_PEAK_MIN_Q15 16384     /* never below half the stock peak */

/* Settings (a Settings page later). All default to 0: patch RAM starts
 * zeroed and the patch builder refuses initialised data. */
extern uint8_t vintage_off;          /* nonzero: stock table and amounts back, nothing touched */
extern uint8_t vintage_profile;      /* VINTAGE_CEM3340 (0, default) or VINTAGE_SSM2030 */
extern int8_t vintage_key_scale;     /* -128..127 = -1..+1; 0 = the model as is */
extern uint32_t vintage_clamp_hits;  /* times the +-50 cent limit kicked in (tests expect 0) */

void vintage_init(void);             /* draws the character; runs once */

/* Advances oscillator i's wander (0..47), its voice's temperature when
 * i % 3 == 0, the whole synth's when i == 0. Run for one oscillator per
 * tick in turn: each one every 48 ms. */
void vintage_step(uint32_t i);

/* Knob 0..127 -> amount, 32 = 1.0 (Q5): linear to 64, then steeper. */
uint32_t vintage_amount(uint32_t knob);

/* The model's offset for oscillator i (3v + o) at this pitch (osc_pitch
 * units), in cents Q8, the +-50 cent limit applied and counted. */
int32_t vintage_cents_q8(uint32_t i, uint32_t div_amount, uint32_t drift_amount, int32_t pitch);

/* The diverge_rand entry for that offset with diverge_amount 32:
 * 1/256 semitone (0.39 cents), rounded, +-127. */
int8_t vintage_entry(int32_t cents_q8);

/* The same offset in osc_pitch units (4,096 per octave), for tests. */
int32_t vintage_offset(uint32_t v, uint32_t o, uint32_t div_amount,
                       uint32_t drift_amount, int32_t pitch);

/* Envelope env's peak (0 amp, 1 mod envelope 1, 2 mod envelope 2) for
 * voice v at Diverge amount (vintage_amount, 32 = 1.0): peak lowered by the
 * voice's own fraction. Peaks outside 0..0x7FFF come back unchanged. */
uint32_t vintage_peak(uint32_t v, uint32_t env, uint32_t amount, uint32_t peak);

/* The model's state, read-only, for tests and later steps. */
const struct vintage_osc *vintage_osc_state(uint32_t i);
const struct vintage_voice *vintage_voice_state(uint32_t v);
int32_t vintage_global_temp(void);

/* The firmware side (vintage_hooks.c), reached through these hooks:
 *
 *   vintage_mod_update   mod_tick's mod_update(1), once per tick, before its
 *                        FPGA writes: vintage_after_tick
 *   vintage_alloc_glide  voice_alloc's voice_glide, after the voice is chosen
 *                        and before its osc_pitch calls: vintage_note_start
 *   vintage_apply_osc    the param-apply routine's patch_apply_osc, which puts
 *                        the knobs' own amounts back: set ours again at once
 *
 * vintage_mod_update and vintage_alloc_glide are in vintage_inner_stock.c
 * (calling mod_update / voice_glide) or vintage_inner_mpe.c (calling the MPE
 * patch's mpe_mod_update / mpe_alloc_glide). */
void vintage_after_tick(void);
void vintage_note_start(uint32_t voice, uint32_t part);
void vintage_mod_update(uint32_t part);
void vintage_alloc_glide(uint32_t part);
uint32_t vintage_apply_osc(uint32_t r0, uint32_t r1, uint32_t r2, uint32_t r3);

/* voice_alloc's three envelope peak writes at a note start (params 0x40,
 * 0x43, 0x46): the same fpga_voice_write, with the peak from vintage_peak
 * for the voice's part's Diverge. */
void vintage_env_write(uint8_t target, uint16_t param, int32_t value);

#endif
