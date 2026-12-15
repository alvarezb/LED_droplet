/*
 * 05_red_white_toggle.c — Stage 3b bring-up: Red (PA0) + White (PA6) as plain GPIO.
 *
 * WHY THIS EXISTS:
 *   On the 8-pin ATtiny202 (DS40002318A, p.17) PA0 has NO TCA0 waveform output
 *   (it's RESET/UPDI only), and PA6 is WO0 — not the WO3 the application's
 *   White channel assumes. So neither Red nor White can be driven by the TCA0
 *   split-mode PWM the app uses; the LED-walk test (03) left both UNTESTED
 *   (PA0 never PWM'd; PA6 read flat on a scope).
 *
 *   This test sidesteps PWM entirely: it toggles PA0 and PA6 as plain push-pull
 *   GPIO, ~1 Hz, full on / full off. That exercises the RED and WHITE
 *   FET + LED hardware directly, which is the only way to verify those two
 *   strings on this package right now.
 *
 * WHAT IT DOES:
 *   Boost on (PA7 HIGH, settle), then drive PA0 and PA6 HIGH together for
 *   DWELL_MS, LOW for DWELL_MS, forever. Active-HIGH low-side FETs: gate HIGH =
 *   LED on.
 *
 * WHAT TO LOOK FOR:
 *   - Red LED and White LED both blink ~once per second, full brightness.
 *   - If a channel stays dark: that FET / LED / solder on that pin is the
 *     suspect (now it IS getting a clean drive signal, unlike test 03).
 *   - Scope PA0 / PA6 to confirm a clean 0<->VDD square wave at the gate.
 *
 * !!! PA0 IS THE UPDI/RESET PIN !!!
 *   Driving PA0 as GPIO is fine (HV programmer, no lockout per the hardware
 *   reference), but it disturbs UPDI. If a normal reflash later fails, use
 *   `make ... flash-hv` or `make ... erase` to recover, exactly as before.
 *
 * Pins touched: PA7 (boost), PA0 (Red), PA6 (White).
 * Target: ATtiny202, CLK_PER = 10 MHz.
 */
#include <avr/io.h>
#include <util/delay.h>
#include "../src/updi_window.h"   /* PA0_RELEASE_MS — see that header */

#define PIN_R          0       /* PA0 — Red   (also UPDI/RESET) */
#define PIN_W          6       /* PA6 — White */
#define PIN_BOOST_EN   7       /* PA7 — MT3540 EN, active-HIGH */

/* HIGH/LOW dwell in ms. 1000 each -> ~1 Hz, 50% duty. */
#define DWELL_MS       1000

static void clock_init(void)
{
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

int main(void)
{
    clock_init();

    /* Boost on so the LEDs are visible; settle before driving anything. */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);
    PORTA.OUTSET = (1 << PIN_BOOST_EN);
    _delay_ms(1);

    /* Red + White gates: plain push-pull outputs, start LOW (LEDs off). */
    /* --- UPDI RESCUE WINDOW ---------------------------------------------
     * PA0 is the UPDI pin. HV UPDI activation must land within 8.8 ms of POR,
     * so claiming PA0 straight away makes this chip practically unreflashable
     * (measured 2026-12-09: no ipecmd HV mode could re-enter). Sit high-Z for
     * 10 s first so a programmer has a usable window on every power-up.
     * Red's gate floats during this time -> expect a faint leakage glow.
     * See "UPDI RESCUE WINDOW" in ../src/config.h.
     * ------------------------------------------------------------------- */
    _delay_ms(PA0_RELEASE_MS);

    PORTA.OUTCLR = (1 << PIN_R) | (1 << PIN_W);
    PORTA.DIRSET = (1 << PIN_R) | (1 << PIN_W);

    for (;;) {
        PORTA.OUTSET = (1 << PIN_R) | (1 << PIN_W);   /* both ON  */
        _delay_ms(DWELL_MS);
        PORTA.OUTCLR = (1 << PIN_R) | (1 << PIN_W);   /* both OFF */
        _delay_ms(DWELL_MS);
    }
}
