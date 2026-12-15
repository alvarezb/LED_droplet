/*
 * effects.h — dynamic effects, driven by a software tick from the main loop.
 *
 * Effects modify the global led_state_t each tick. They are advanced by
 * effects_tick(), which the main loop calls at a steady cadence. Using a
 * main-loop tick (not a timer ISR) keeps stack usage minimal.
 */
#ifndef EFFECTS_H
#define EFFECTS_H

#include <stdint.h>

typedef enum {
    FX_NONE = 0,   /* static color, no animation */
    FX_FLASH,      /* ~10 Hz on/off */
    FX_STROBE,     /* ~20 Hz on/off */
    FX_FADE,       /* brightness 0->max->0 */
    FX_SMOOTH,     /* hue cycle via waypoint interpolation */
} effect_t;

/* Select the active effect. FX_NONE restores a steady color. */
void effects_set(effect_t fx);

/* Returns the active effect. */
effect_t effects_get(void);

/* Shared speed for FADE and SMOOTH; larger = faster. This is how the remote's
 * brightness buttons act while either effect runs. Write 1..11 only: 0 would
 * freeze both. FADE round trip = 20.4 / fx_step s; SMOOTH loop = 61.4 / fx_step s. */
extern uint8_t fx_step;

/* Advance the active effect by one tick. Call at a steady rate from main().
 * Writes into the global led state but does NOT call led_apply(); the caller
 * applies after polling so a single redraw covers IR + effects. Returns true
 * if the led state changed this tick (so the caller can skip redundant applies). */
int effects_tick(void);

#endif /* EFFECTS_H */
