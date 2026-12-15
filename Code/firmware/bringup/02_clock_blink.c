/*
 * 02_clock_blink.c — Stage 3 bring-up: MCU alive + clock is really 10 MHz.
 *
 * What it does:
 *   Toggles PA1 (Green gate) as a precise 1 kHz square wave (0.5 ms HIGH,
 *   0.5 ms LOW). PA1 is chosen deliberately: it is a safe GPIO and NOT the
 *   UPDI pin (PA0), so programming is never disturbed.
 *
 * Why a 1 kHz square wave:
 *   _delay_ms()/_delay_us() are derived from F_CPU (10 MHz). If the CCP-
 *   protected prescaler write in clock_init() did NOT take, the part stays at
 *   the reset default CLK_PER = 3.333 MHz, and every delay runs 3x too long.
 *   You'd then measure ~333 Hz instead of 1 kHz on the scope. So the measured
 *   frequency is a direct, quantitative check that CLK_PER = 10 MHz.
 *
 * What to look for:
 *   - PA1: clean square wave.
 *   - Period 1.000 ms (1 kHz) => clock prescaler took, CLK_PER = 10 MHz. GOOD.
 *   - Period ~3 ms (~333 Hz)  => prescaler write FAILED, still at 3.333 MHz.
 *   - No edges at all         => MCU not running your code (power/UPDI/flash).
 *
 * NOTE: the Green LED will also flicker, but at 1 kHz it looks like steady,
 * roughly half-brightness green (50% duty). That visual alone confirms the MCU
 * is running; the scope confirms the exact clock.
 *
 * To prove the test works: temporarily comment out clock_init() and you should
 * measure ~333 Hz, confirming the diagnostic is sensitive to the clock.
 *
 * Pins touched: PA1 only.
 * Target: ATtiny202.
 */
#include <avr/io.h>
#include <util/delay.h>

#define PIN_GREEN   1          /* PA1 — Green gate, safe non-UPDI GPIO */

static void clock_init(void)
{
    /* /2 prescaler -> CLK_PER = 10 MHz. CCP-protected write. */
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

int main(void)
{
    clock_init();

    PORTA.OUTCLR = (1 << PIN_GREEN);
    PORTA.DIRSET = (1 << PIN_GREEN);

    for (;;) {
        PORTA.OUTSET = (1 << PIN_GREEN);
        _delay_us(500);                  /* 0.5 ms HIGH */
        PORTA.OUTCLR = (1 << PIN_GREEN);
        _delay_us(500);                  /* 0.5 ms LOW  -> 1 kHz, 50% duty */
    }
}
