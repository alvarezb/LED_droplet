/*
 * led.c — RGBW state and output to TCA0 split-mode compare registers.
 *
 * Channel -> drive mapping. Only PA1/PA2 have TCA0 waveform outputs on this
 * 8-pin package (ATtiny202.atdf: WO0 -> PA3/PA7, WO1 -> PA1, WO2 -> PA2,
 * WO3 -> PA3), so PA0 and PA6 are driven by a software PWM ISR instead:
 *
 *   G = PA1 = WO1 -> TCA0.SPLIT.LCMP1   hardware PWM
 *   B = PA2 = WO2 -> TCA0.SPLIT.LCMP2   hardware PWM
 *   R = PA0            -> soft_r, see TCA0_LUNF_vect below
 *   W = PA6            -> soft_w, see TCA0_LUNF_vect below
 *
 * Do not "restore" LCMP0/HCMP0 writes for R/W — those compare registers reach
 * no pin here. See the Stage 5 finding in ../Droplet_bringup_plan.md.
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include "config.h"
#include "led.h"

/* Statically initialised to the BOOT_* defaults rather than assigned at
 * runtime — saves the led_init() call and body, which matters at 2 KB. */
led_state_t led = { BOOT_R, BOOT_G, BOOT_B, BOOT_W, BOOT_ON };

/* Duties for the two software-PWM channels. uint8_t writes are atomic on AVR,
 * so led_apply() can update these without disabling interrupts. */
static volatile uint8_t soft_r, soft_w;

/* Software PWM for Red (PA0) and White (PA6).
 *
 * Clocked by the TCA0 low-byte underflow: LPER = 255 at CLK_PER/1 = 10 MHz
 * gives ~39.1 kHz, so a full 256-step cycle refreshes at ~153 Hz — above the
 * flicker threshold, with the same 8-bit depth the hardware channels get.
 *
 * Safe from the very first tick even during the UPDI rescue window: while PA0
 * is still a high-Z input, writing its OUT bit does not drive the pad, so this
 * ISR cannot slam the window shut. hw_release_pa0() sets DIR later and Red
 * simply starts obeying soft_r from then on. */
ISR(TCA0_LUNF_vect)
{
    static uint8_t phase;
    uint8_t p = ++phase;

    uint8_t on = 0;
    if (p < soft_r) on |= (1 << PIN_R);
    if (p < soft_w) on |= (1 << PIN_W);

    /* Two port writes instead of four branches — OUTSET/OUTCLR avoid a
     * read-modify-write on OUT, which the main loop also touches (PA7). */
    PORTA.OUTSET = on;
    PORTA.OUTCLR = on ^ ((1 << PIN_R) | (1 << PIN_W));

    TCA0.SPLIT.INTFLAGS = TCA_SPLIT_LUNF_bm;
}

void led_apply(void)
{
    /* Mask instead of a branch: 0xFF passes the duty through, 0x00 forces off.
     * The LED rail itself is gated separately by the boost enable (PA7). */
    uint8_t m = led.on ? 0xFF : 0x00;

    TCA0.SPLIT.LCMP1 = led.g & m;
    TCA0.SPLIT.LCMP2 = led.b & m;
    soft_r           = led.r & m;
    soft_w           = led.w & m;
}
