/*
 * led.h — RGBW state and output.
 *
 * led.c works exclusively in raw 0-255 PWM duty. It has NO knowledge of
 * brightness steps; brightness scaling is the IR command layer's job
 * (see cmd.c). This keeps full 8-bit granularity available for effects.
 */
#ifndef LED_H
#define LED_H

#include <stdint.h>
#include <stdbool.h>

/* Default power-on state — easy to change in one place. White @ 50%. */
#define BOOT_R   0
#define BOOT_G   0
#define BOOT_B   0
#define BOOT_W   128
#define BOOT_ON  true

typedef struct {
    uint8_t r, g, b, w;   /* raw PWM duty 0-255, NOT pre-scaled */
    bool    on;
} led_state_t;

/* The single global LED state. Owned by led.c. */
extern led_state_t led;

/* The global state is statically initialised to the BOOT_* defaults above;
 * there is no led_init(). */

/* Write the current state to the TCA0 compare registers.
 * When led.on is false, all channels are driven to 0 duty. The LED rail
 * itself is gated separately by the boost enable (PA7) in hw.c. */
void led_apply(void);

#endif /* LED_H */
