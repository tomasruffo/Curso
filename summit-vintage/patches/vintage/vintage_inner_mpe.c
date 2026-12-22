/* The hooks for MPE + vintage. The MPE patch already hooks mod_tick's
 * mod_update(1) call (0x0801457E, mpe_mod_update) and voice_alloc's
 * voice_glide call (0x08016F5C, mpe_alloc_glide; patches/mpe). These take
 * both sites and call MPE's functions first, so MPE works as before; the
 * vintage work follows. The MPE files stay unchanged. */

#include "firmware.h"
#include "vintage.h"

void mpe_mod_update(uint32_t part);
void mpe_alloc_glide(uint32_t part);

void vintage_mod_update(uint32_t part)
{
    mpe_mod_update(part);
    vintage_after_tick();
}

void vintage_alloc_glide(uint32_t part)
{
    mpe_alloc_glide(part);
    vintage_note_start(voice_loop_index, part);
}
