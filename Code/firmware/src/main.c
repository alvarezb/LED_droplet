/*
 * main.c — Droplet NEC IR-controlled RGBW pendant.
 *
 * Main loop:
 *   - poll the IR decoder; dispatch commands to cmd_handle()
 *   - advance the active effect at a fixed cadence
 *   - redraw the LEDs when state changed
 *
 * The effect tick cadence is derived from a simple busy-wait so no extra timer
 * is consumed (TCA0=PWM, TCB0=IR capture are both spoken for).
 */
#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>
#include <stdbool.h>

#include "config.h"
#include "hw.h"
#include "led.h"
#include "ir.h"
#include "cmd.h"
#include "effects.h"

/* Main loop period. effects.c assumes TICK_HZ = 100 -> 10 ms per tick. */
#define LOOP_MS   10

int main(void)
{
    hw_init();
    cmd_init();
    ir_init();
    led_apply();        /* show boot state (white @ 50%) */

    /* Counts up to PA0_RELEASE_TICKS, then stops. See config.h. */
    uint16_t boot_ticks = 0;

    for (;;) {
        bool dirty = false;

        uint8_t cmd;
        bool    is_repeat;
        if (ir_poll(&cmd, &is_repeat)) {
            dirty |= cmd_handle(cmd, is_repeat);
            /* A remote press means somebody is using the lamp, not programming
             * it — close the UPDI window now so Red obeys THIS command. */
            if (boot_ticks < PA0_RELEASE_TICKS) {
                boot_ticks = PA0_RELEASE_TICKS - 1;
            }
        }

        /* Hand PA0 to the Red gate once the UPDI rescue window has elapsed.
         * Done from the loop, not as a blocking delay, so IR and the other
         * three channels are live from the first tick. */
        if (boot_ticks < PA0_RELEASE_TICKS) {
            if (++boot_ticks == PA0_RELEASE_TICKS) {
                hw_release_pa0();
                dirty = true;          /* re-apply so Red picks up its duty */
            }
        }

        /* Advance dynamic effects (no-op when FX_NONE). */
        dirty |= (effects_tick() != 0);

        if (dirty) {
            led_apply();
        }

        _delay_ms(LOOP_MS);
    }
}
