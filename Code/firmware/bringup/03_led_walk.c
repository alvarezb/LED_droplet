/*
 * 03_led_walk.c — Stage 5 bring-up: LED channels, one at a time, via real PWM.
 *
 * What it does:
 *   Brings the boost up (PA7 HIGH, 1 ms settle), configures TCA0 in split mode
 *   exactly like the application (so this exercises the real PWM path), then
 *   walks the channels in a repeating cycle:
 *
 *     Red (PA0/WO0) -> Green (PA1/WO1) -> Blue (PA2/WO2) -> White (PA6/WO3)
 *
 *   Each channel is held ON at ~50% duty (128/255) for ON_MS, then ALL channels
 *   go off for GAP_MS before the next one. The off-gap makes it unambiguous
 *   which color is lit and proves channels don't bleed into each other.
 *
 * Why split-mode PWM (not plain GPIO):
 *   It verifies the same TCA0 register path the application uses:
 *     R=WO0->LCMP0, G=WO1->LCMP1, B=WO2->LCMP2, W=WO3->HCMP0
 *   and confirms ~39 kHz PWM (10 MHz / 256) on each gate when you scope it.
 *
 * What to look for:
 *   - Each LED lights in turn, others fully off during its slot.
 *   - On a scope, the active gate shows a ~39 kHz square wave at ~50% duty.
 *   - Brightness is roughly equal "perceptually" only if Vf/efficiency match;
 *     don't over-read brightness differences, this test is about presence and
 *     independence, not photometric matching.
 *
 * !!! PA0 / RED IS THE UPDI PROGRAMMING PIN !!!
 *   Red is walked LAST in each cycle. During programming PA0 is driven by the
 *   programmer, so a Red glitch while flashing is normal. Judge Red only after
 *   the part has cleanly reset into this firmware. If Red is the ONLY dead
 *   channel while G/B/W work, suspect the PA0 FET or UPDI sharing, not the PWM.
 *
 * NOTE — this test does NOT reproduce the "faint glow with everything off"
 * symptom seen during the boost-toggle test. There, PA0/1/2/6 are left UNDRIVEN
 * (only PA7 is configured), so an undriven gate on an energized rail can leak
 * and glow. Here, all four gates are driven as outputs and TCA0 actively holds
 * them at 0 duty between slots — gates are firmly low, so the glow is masked.
 * To investigate off-state leakage, use 01_boost_toggle (gates undriven), per
 * Stage 2b of Droplet_bringup_plan.md.
 *
 * Pins touched: PA7 (boost), PA0/PA1/PA2/PA6 (LED gates).
 * Target: ATtiny202, CLK_PER = 10 MHz.
 */
#include <avr/io.h>
#include <util/delay.h>
#include "../src/updi_window.h"   /* PA0_RELEASE_MS — see that header */

#define PIN_R          0       /* PA0 — Red   (also UPDI!)  TCA0 WO0 -> LCMP0 */
#define PIN_G          1       /* PA1 — Green               TCA0 WO1 -> LCMP1 */
#define PIN_B          2       /* PA2 — Blue                TCA0 WO2 -> LCMP2 */
#define PIN_W          6       /* PA6 — White               TCA0 WO3 -> HCMP0 */
#define PIN_BOOST_EN   7       /* PA7 — MT3540 EN, active-HIGH */

#define DUTY           128     /* ~50% of 255 */
#define ON_MS          1500    /* each channel lit this long */
#define GAP_MS         400     /* all-off gap between channels */

static void clock_init(void)
{
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

static void tca0_init(void)
{
    /* Split mode: two 8-bit PWMs sharing one prescaler.
     *   Low byte:  WO0->PA0(R), WO1->PA1(G), WO2->PA2(B)
     *   High byte: WO3->PA6(W)  (default PORTMUX routes WO3 to PA6)
     * TOP=255, DIV1 @ 10 MHz -> fPWM = 10 MHz / 256 = ~39 kHz. */
    TCA0.SPLIT.CTRLD = TCA_SPLIT_SPLITM_bm;

    TCA0.SPLIT.LPER = 255;
    TCA0.SPLIT.HPER = 255;

    TCA0.SPLIT.LCMP0 = 0;   /* R */
    TCA0.SPLIT.LCMP1 = 0;   /* G */
    TCA0.SPLIT.LCMP2 = 0;   /* B */
    TCA0.SPLIT.HCMP0 = 0;   /* W */

    TCA0.SPLIT.CTRLB = TCA_SPLIT_LCMP0EN_bm | TCA_SPLIT_LCMP1EN_bm |
                       TCA_SPLIT_LCMP2EN_bm | TCA_SPLIT_HCMP0EN_bm;

    TCA0.SPLIT.CTRLA = TCA_SPLIT_CLKSEL_DIV1_gc | TCA_SPLIT_ENABLE_bm;
}

static void all_off(void)
{
    TCA0.SPLIT.LCMP0 = 0;
    TCA0.SPLIT.LCMP1 = 0;
    TCA0.SPLIT.LCMP2 = 0;
    TCA0.SPLIT.HCMP0 = 0;
}

int main(void)
{
    clock_init();

    /* Boost up first, settle, then start PWM — same order as the application. */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);
    PORTA.OUTSET = (1 << PIN_BOOST_EN);     /* boost ON */
    _delay_ms(1);                            /* settle */

    /* LED gates must be outputs for TCA0 to drive them. */
    /* --- UPDI RESCUE WINDOW ---------------------------------------------
     * PA0 is the UPDI pin. HV UPDI activation must land within 8.8 ms of POR,
     * so claiming PA0 straight away makes this chip practically unreflashable
     * (measured 2026-12-09: no ipecmd HV mode could re-enter). Sit high-Z for
     * 10 s first so a programmer has a usable window on every power-up.
     * Red's gate floats during this time -> expect a faint leakage glow.
     * See "UPDI RESCUE WINDOW" in ../src/config.h.
     * ------------------------------------------------------------------- */
    _delay_ms(PA0_RELEASE_MS);

    PORTA.DIRSET = (1 << PIN_R) | (1 << PIN_G) | (1 << PIN_B) | (1 << PIN_W);

    tca0_init();

    for (;;) {
        /* Green, Blue, White first; Red (UPDI pin) last. */
        all_off(); TCA0.SPLIT.LCMP1 = DUTY; _delay_ms(ON_MS);   /* Green */
        all_off(); _delay_ms(GAP_MS);

        all_off(); TCA0.SPLIT.LCMP2 = DUTY; _delay_ms(ON_MS);   /* Blue */
        all_off(); _delay_ms(GAP_MS);

        all_off(); TCA0.SPLIT.HCMP0 = DUTY; _delay_ms(ON_MS);   /* White */
        all_off(); _delay_ms(GAP_MS);

        all_off(); TCA0.SPLIT.LCMP0 = DUTY; _delay_ms(ON_MS);   /* Red (PA0/UPDI) */
        all_off(); _delay_ms(GAP_MS);
    }
}
