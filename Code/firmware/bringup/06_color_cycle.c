/*
 * 06_color_cycle.c — cycle all four LED channels, 1 s each, plain GPIO.
 *
 * WHAT IT DOES:
 *   Boost on (PA7 HIGH, settle), then lights exactly one channel at a time,
 *   full brightness, 1 s per colour, looping forever:
 *
 *     Red (PA0) -> Green (PA1) -> Blue (PA2) -> White (PA6) -> repeat
 *
 *   No off-gap between slots: one channel switches off as the next switches on,
 *   so it reads as a continuous 4-colour cycle at 1 s per colour.
 *
 * WHY PLAIN GPIO AND NOT TCA0 PWM:
 *   On the 8-pin ATtiny202 two of the four channels cannot be driven by TCA0 at
 *   all (DS40002318A p.17, and the Stage 5 finding in Droplet_bringup_plan.md):
 *     - PA0 (Red)   has NO TCA0 waveform output — it is RESET/UPDI only.
 *     - PA6 (White) is WO0, not WO3. HCMP0 drives WO3, whose only pin is PA3.
 *   So 03_led_walk's PWM walk silently leaves Red and White untested (Red shows
 *   only rail leakage, White reads flat on a scope). Driving all four as plain
 *   push-pull GPIO is the only way to exercise all four strings on this
 *   package. Active-HIGH low-side FETs: gate HIGH = LED on.
 *
 *   Consequence: this test is full-on/full-off only. It proves each FET + LED +
 *   resistor path works and that channels don't bleed; it says nothing about
 *   PWM or brightness control.
 *
 * WHAT TO LOOK FOR:
 *   - Each colour lights alone, full brightness, ~1 s, in the order above.
 *   - No other channel glowing during a slot => no bleed between channels.
 *   - A channel that stays dark points at that FET / LED / resistor / solder,
 *     since every gate here gets a clean 0<->VDD drive.
 *
 * !!! PA0 IS THE UPDI/RESET PIN !!!
 *   Driving PA0 as GPIO disturbs UPDI, so a later reflash needs the HV
 *   activation the Makefiles already request by default (see ../README.md).
 *   There is no permanent lockout.
 *
 * Pins touched: PA7 (boost), PA0 (Red), PA1 (Green), PA2 (Blue), PA6 (White).
 * Target: ATtiny202, CLK_PER = 10 MHz.
 */
#include <avr/io.h>
#include <util/delay.h>
#include "../src/updi_window.h"   /* PA0_RELEASE_MS — see that header */

#define PIN_R          0       /* PA0 — Red   (also UPDI/RESET) */
#define PIN_G          1       /* PA1 — Green */
#define PIN_B          2       /* PA2 — Blue  */
#define PIN_W          6       /* PA6 — White */
#define PIN_BOOST_EN   7       /* PA7 — MT3540 EN, active-HIGH */

/* Time each colour stays lit, in ms. */
#define DWELL_MS       1000

#define LED_MASK       ((1 << PIN_R) | (1 << PIN_G) | \
                        (1 << PIN_B) | (1 << PIN_W))

static void clock_init(void)
{
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

/* Light exactly one channel; all others off. */
static void show_only(uint8_t pin)
{
    PORTA.OUTCLR = LED_MASK;
    PORTA.OUTSET = (1 << pin);
}

int main(void)
{
    clock_init();

    /* Boost on so the LEDs are visible; settle before driving the gates. */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);
    PORTA.OUTSET = (1 << PIN_BOOST_EN);
    _delay_ms(1);

    /* --- UPDI RESCUE WINDOW ---------------------------------------------
     * PA0 is the UPDI pin. HV UPDI activation must land within 8.8 ms of POR,
     * so claiming PA0 straight away makes this chip practically unreflashable
     * (measured 2026-12-09: no ipecmd HV mode could re-enter). Sit high-Z for
     * 10 s first so a programmer has a usable window on every power-up.
     * Red's gate floats during this time -> expect a faint leakage glow.
     * See "UPDI RESCUE WINDOW" in ../src/config.h.
     * ------------------------------------------------------------------- */
    _delay_ms(PA0_RELEASE_MS);

    /* All four gates: plain push-pull outputs, start LOW (LEDs off). */
    PORTA.OUTCLR = LED_MASK;
    PORTA.DIRSET = LED_MASK;

    for (;;) {
        show_only(PIN_R); _delay_ms(DWELL_MS);
        show_only(PIN_G); _delay_ms(DWELL_MS);
        show_only(PIN_B); _delay_ms(DWELL_MS);
        show_only(PIN_W); _delay_ms(DWELL_MS);
    }
}
