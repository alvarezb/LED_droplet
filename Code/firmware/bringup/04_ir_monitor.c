/*
 * 04_ir_monitor.c — Stage 6 bring-up: IRM-H638T receiver, no scope required.
 *
 * The IRM-H638T is idle-HIGH / active-LOW on PA3: when it sees a 38 kHz IR
 * carrier (a NEC "mark"), its output goes LOW. Between marks it idles HIGH.
 *
 * This firmware gives you TWO ways to confirm the receiver is alive:
 *
 *   1) COARSE MIRROR (rough, polled):
 *      PA1 (Green gate) mirrors PA3 INVERTED on a 1 ms poll:
 *        IR carrier present (PA3 LOW)  -> PA1 HIGH -> Green LED driven
 *        idle (PA3 HIGH)               -> PA1 LOW  -> Green LED off
 *      CAVEAT: the loop polls every ~1 ms, while NEC bit marks are ~562 us, so
 *      this mirror ALIASES and is only a coarse "is the line wiggling" view —
 *      it does NOT faithfully reproduce the frame. For a true frame capture,
 *      scope PA3 DIRECTLY (the receiver output), not PA1. The mirror exists
 *      only as a quick on-board "something is arriving" indicator.
 *
 *   2) STRETCHED BLINK (for the naked eye):
 *      NEC marks are sub-millisecond, far too fast to see. So whenever ANY IR
 *      activity is detected (PA3 goes LOW), PA6 (White gate) is lit and held on
 *      for STRETCH_MS. Each remote button press -> one clearly visible white
 *      blink. No scope needed: press a button, see a flash = receiver works.
 *
 * What to look for:
 *   - Point a KNOWN-GOOD remote at the receiver and press buttons.
 *   - White LED should blink once per press (stretched activity) — this is the
 *     reliable no-scope test; it works regardless of the coarse poll rate
 *     because any LOW sample during the ~9 ms NEC leader arms the blink.
 *   - For a real frame capture, scope PA3 directly (not the coarse PA1 mirror).
 *   - If nothing happens: scope PA3 directly. Idle should be ~VDD (HIGH).
 *     No idle-HIGH => receiver power/decoupling problem. Idle HIGH but no LOW
 *     pulses on a press => wrong carrier (must be 38 kHz) or dead remote.
 *
 * This test does NOT decode NEC — it only proves the receiver front-end and the
 * PA3 connection. Decoding is validated later by the full application
 * (color button changes the LED).
 *
 * Pins touched: PA7 (boost, so LEDs are visible), PA3 (IR in),
 *               PA1 (Green mirror), PA6 (White stretched-activity).
 * Target: ATtiny202, CLK_PER = 10 MHz.
 */
#include <avr/io.h>
#include <util/delay.h>

#define PIN_IR         3       /* PA3 — IRM-H638T output, idle-HIGH/active-LOW */
#define PIN_MIRROR     1       /* PA1 — Green: real-time inverted mirror of PA3 */
#define PIN_ACTIVITY   6       /* PA6 — White: stretched "saw activity" blink   */
#define PIN_BOOST_EN   7       /* PA7 — MT3540 EN, active-HIGH */

/* How long to hold the White LED on after detecting IR activity, so the eye
 * can see it. 120 ms reads as a crisp blink per button press. */
#define STRETCH_MS     120

static void clock_init(void)
{
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

int main(void)
{
    clock_init();

    /* Boost on so the indicator LEDs are actually visible. */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);
    PORTA.OUTSET = (1 << PIN_BOOST_EN);
    _delay_ms(1);

    /* PA3 = input (no invert: we read the raw idle-HIGH/active-LOW level). */
    PORTA.DIRCLR = (1 << PIN_IR);

    /* Indicator gates = outputs, start off. */
    PORTA.OUTCLR = (1 << PIN_MIRROR) | (1 << PIN_ACTIVITY);
    PORTA.DIRSET = (1 << PIN_MIRROR) | (1 << PIN_ACTIVITY);

    uint16_t stretch = 0;   /* remaining ms to hold the activity LED on */

    for (;;) {
        /* Read PA3 once per pass. */
        uint8_t ir_low = !(PORTA.IN & (1 << PIN_IR));   /* 1 = carrier present */

        /* (1) Real-time inverted mirror onto Green (PA1). */
        if (ir_low) {
            PORTA.OUTSET = (1 << PIN_MIRROR);
            stretch = STRETCH_MS;                       /* (re)arm the blink */
        } else {
            PORTA.OUTCLR = (1 << PIN_MIRROR);
        }

        /* (2) Stretched activity blink on White (PA6). */
        if (stretch) {
            PORTA.OUTSET = (1 << PIN_ACTIVITY);
            stretch--;
        } else {
            PORTA.OUTCLR = (1 << PIN_ACTIVITY);
        }

        _delay_ms(1);   /* 1 ms loop -> stretch counts in milliseconds */
    }
}
