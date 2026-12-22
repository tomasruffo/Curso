/* The hooks for the vintage patch on its own: mod_tick's mod_update(1) call
 * (0x0801457E) and voice_alloc's voice_glide call (0x08016F5C), each
 * calling the stock function first. */

#include "firmware.h"
#include "vintage.h"

void vintage_mod_update(uint32_t part)
{
    mod_update(part);
    vintage_after_tick();
}

void vintage_alloc_glide(uint32_t part)
{
    voice_glide(part);
    vintage_note_start(voice_loop_index, part);
}
