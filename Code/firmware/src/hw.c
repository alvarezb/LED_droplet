/*
 * hw.c — clock, boost, pin, TCA0 (PWM), TCB0 (IR capture), EVSYS setup.
 *
 * Order matters: bring the boost up (with settle delay) BEFORE the PWM outputs
 * are driven, so the LED rail is stable before any channel switches.
 */
#include <avr/io.h>
#include <avr/interrupt.h>   /* sei() */
#include <util/delay.h>
#include "config.h"
#include "hw.h"

void boost_enable(bool on)
{
    if (on) {
        PORTA.OUTSET = (1 << PIN_BOOST_EN);
    } else {
        PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    }
}

static void clock_init(void)
{
    /* Reset default is OSC20M with /6 prescaler (CLK_PER = 3.333 MHz).
     * Set prescaler to /2 -> CLK_PER = 10 MHz. CCP-protected write. */
    _PROTECTED_WRITE(CLKCTRL.MCLKCTRLB,
                     CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
}

static void pins_init(void)
{
    /* Boost enable: output, default LOW (rail off until commanded on). */
    PORTA.OUTCLR = (1 << PIN_BOOST_EN);
    PORTA.DIRSET = (1 << PIN_BOOST_EN);

    /* LED channels: outputs (TCA0 overrides the value, but DIR must be set).
     * PIN_R (PA0) is deliberately LEFT OUT — it is the UPDI pin, and claiming
     * it here would slam the 8.8 ms post-POR HV-activation window shut. It is
     * claimed later by hw_release_pa0(); see "UPDI RESCUE WINDOW" in config.h. */
    PORTA.DIRSET = (1 << PIN_G) | (1 << PIN_B) | (1 << PIN_W);

    /* IR input on PA3: input (clear DIR). Do NOT invert (INVEN=0): the
     * idle-HIGH/active-LOW receiver gives HIGH = NEC space, which is exactly
     * what TCB pulse-width capture measures and what the decoder needs.
     * Leave the digital input buffer enabled (event sensing needs it). */
    PORTA.DIRCLR = (1 << PIN_IR);
}

static void tca0_init(void)
{
    /* Split mode: two independent 8-bit PWMs sharing one prescaler.
     *   Low byte:  WO0->PA0(R), WO1->PA1(G), WO2->PA2(B)
     *   High byte: WO3->PA6(W)  (default PORTMUX routes WO3 to PA6)
     * TOP = 255, CLKSEL = DIV1 @ 10 MHz -> fPWM = 10 MHz / 256 = ~39 kHz. */
    TCA0.SPLIT.CTRLD = TCA_SPLIT_SPLITM_bm;

    /* Only the low byte is used: WO1/WO2 drive G/B, and its underflow clocks
     * the software PWM for R/W. The high byte is left unconfigured. */
    TCA0.SPLIT.LPER = 255;

    /* Start both hardware duties at 0 (off) until led_apply() runs. */
    TCA0.SPLIT.LCMP1 = 0;
    TCA0.SPLIT.LCMP2 = 0;

    /* Only WO1/WO2 are enabled. LCMP0EN/HCMP0EN would route WO0/WO3 at PA3 —
     * the IR input — and reach neither PA0 nor PA6, so they are left off. */
    TCA0.SPLIT.CTRLB = TCA_SPLIT_LCMP1EN_bm | TCA_SPLIT_LCMP2EN_bm;

    /* Low-byte underflow clocks the software PWM for PA0/PA6 (see led.c). */
    TCA0.SPLIT.INTCTRL = TCA_SPLIT_LUNF_bm;

    TCA0.SPLIT.CTRLA = TCA_SPLIT_CLKSEL_DIV1_gc | TCA_SPLIT_ENABLE_bm;
}

static void evsys_tcb0_init(void)
{
    /* Route PA3 -> async channel 0 -> TCB0 capture event user.
     * ASYNCCH0 source = PORTA pin 3 (0x0D).
     * ASYNCUSER0 (the TCB0-capture user) <- async channel 0. */
    EVSYS.ASYNCCH0   = EVSYS_ASYNCCH0_PORTA_PIN3_gc;
    EVSYS.ASYNCUSER0 = EVSYS_ASYNCUSER0_ASYNCCH0_gc;

    /* TCB0: input-capture pulse-width measurement, DIV2 (CLK_PER/2 = 5 MHz).
     * CAPTEI enables capture on the event input; CAPT interrupt on each
     * captured pulse. */
    TCB0.CTRLB  = TCB_CNTMODE_PW_gc;
    TCB0.EVCTRL = TCB_CAPTEI_bm;          /* EDGE=0: not used in PW mode */
    TCB0.INTCTRL = TCB_CAPT_bm;
    TCB0.CTRLA  = TCB_CLKSEL_CLKDIV2_gc | TCB_ENABLE_bm;
}

void hw_release_pa0(void)
{
    /* Hand PA0 over from "high-Z, programmer may have it" to the Red gate.
     * Called once from the main loop after PA0_RELEASE_TICKS. OUT bit 0 is
     * already 0 from reset, so Red switches on only when led_apply() says so. */
    PORTA.DIRSET = (1 << PIN_R);
}

void hw_init(void)
{
    clock_init();
    pins_init();

    /* Boost up first, then settle. MT3540 soft-start <= 0.2 ms; 1 ms = 5x. */
    boost_enable(true);
    _delay_ms(1);

    tca0_init();
    evsys_tcb0_init();

    sei();
}
