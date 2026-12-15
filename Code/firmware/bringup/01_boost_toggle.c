/*
 * 01_boost_toggle.c — Stage 1-2 bring-up: MT3540 boost converter.
 *
 * What it does:
 *   Drives PA7 (MT3540 EN, active-HIGH) as a ~1 Hz square wave: 1 s HIGH,
 *   1 s LOW, forever. Nothing else is touched.
 *
 * Why:
 *   The boost output (VREG) feeds the LED common anode. With this running you
 *   can put a DMM (or scope) on VREG and watch it cleanly rise to the FB-set
 *   target when PA7 is HIGH and collapse to ~0 when PA7 is LOW, once per second.
 *   This isolates the boost hardware from all LED/IR/PWM logic.
 *
 * What to look for:
 *   - PA7 itself: clean 0 <-> VDD square wave, ~1 Hz (scope the EN pin).
 *   - VREG: rises to the FB-programmed voltage on each HIGH, falls to ~0 on LOW.
 *   - Soft-start: scope VREG's rising edge — it should settle well within the
 *     1 ms that hw.c allows in the application before driving PWM.
 *   - Load behaviour: tack a resistive load (or one LED via its gate) on VREG
 *     and confirm it still reaches target and holds.
 *
 * Pins touched: PA7 only. PA0/UPDI is left alone so the programmer keeps working.
 *
 * Target: ATtiny202, CLK_PER = 10 MHz (set below, same as the application).
 */
#include <avr/io.h>
#include <util/delay.h>

#define PIN_BOOST_EN   7        /* PA7 — MT3540 EN, active-HIGH */

/* HIGH/LOW dwell in ms. 1000 each -> ~1 Hz, 50% duty.
 * Bump these up (e.g. 5000) if you want longer settle time for steady DMM reads. */
#define DWELL_MS       1000

static void clock_init(void)
{
    /* Match the application: reset default is OSC20M /6 (3.333 MHz).
     * Set prescaler /2 -> CLK_PER = 10 MHz. CCP-protected write. */
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

int main(void)
{
    clock_init();

    /* PA7 output, start LOW (boost off). */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);

    for (;;) {
        PORTA.OUTSET = (1 << PIN_BOOST_EN);   /* boost ON  */
        _delay_ms(DWELL_MS);
        PORTA.OUTCLR = (1 << PIN_BOOST_EN);   /* boost OFF */
        _delay_ms(DWELL_MS);
    }
}
