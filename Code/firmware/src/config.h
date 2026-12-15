/*
 * config.h — Droplet hardware & timing configuration
 *
 * Target: ATtiny202 (tinyAVR 0-series), bare-metal avr-gcc.
 * All pin assignments and timing constants live here so they can be tuned in
 * one place. See firmware_plan.md for the full rationale.
 */
#ifndef CONFIG_H
#define CONFIG_H

/* ----------------------------------------------------------------------------
 * Clock
 * Reset default: OSC20M with /6 prescaler -> CLK_PER = 3.333 MHz.
 * We set the prescaler to /2 -> CLK_PER = 10 MHz (F_CPU in the Makefile).
 *
 * Why 10 MHz and not 20 MHz: TCB0 has only DIV1/DIV2 prescaler options
 * (avr-libc TCB_CLKSEL_enum: CLKDIV1, CLKDIV2, CLKTCA). At 20 MHz even with
 * TCB DIV2 the 9 ms NEC leader = 90,000 ticks, which overflows the 16-bit
 * counter. At CLK_PER = 10 MHz, TCB DIV2 = 5 MHz (200 ns/tick): the 9 ms
 * leader = 45,000 ticks, comfortably under 65,535 — no overflow handling
 * needed. PWM stays at ~39 kHz, far above any visible flicker.
 * -------------------------------------------------------------------------- */
#define CLK_PER_HZ      10000000UL    /* after /2 prescaler */
#define TCB_CLK_HZ      (CLK_PER_HZ / 2)   /* TCB DIV2 = 5 MHz */

/* ----------------------------------------------------------------------------
 * Pin map (all on PORTA) — see Droplet_firmware_hardware_reference.md
 *
 * TCA0 WAVEFORM OUTPUTS ON THE 8-PIN SOIC — only PA1 and PA2 are usable.
 * The full set of TCA0 WO pads on this package (ATtiny202.atdf):
 *
 *     WO0 -> PA3 (default) or PA7 (alt, PORTMUX.CTRLC.TCA00)
 *     WO1 -> PA1
 *     WO2 -> PA2
 *     WO3 -> PA3
 *
 * PA0 and PA6 have NO TCA0 waveform output at all, so Red and White cannot be
 * PWM'd by TCA0 on this part — they are on/off only until a software-PWM (or
 * TCB0/CCL) drive is added. Do not "restore" a WO0/WO3 annotation here: the
 * original map was copied from a larger-pin tinyAVR. See the Stage 5 finding
 * in ../Droplet_bringup_plan.md.
 *
 * PA0 additionally needs FUSE.SYSCFG0 RSTPINCFG = GPIO to be a port pin at
 * all; see src/fuses.c.
 * -------------------------------------------------------------------------- */
#define PIN_R           0   /* PA0 — Red gate   (also UPDI; needs RSTPINCFG=GPIO) no WO */
#define PIN_G           1   /* PA1 — Green gate                               TCA0 WO1 */
#define PIN_B           2   /* PA2 — Blue gate                                TCA0 WO2 */
#define PIN_IR          3   /* PA3 — IR input (inverted via INVEN)            EVSYS src */
#define PIN_W           6   /* PA6 — White gate                               no WO     */
#define PIN_BOOST_EN    7   /* PA7 — MT3540 boost enable (active-HIGH)                  */

/* LED channels are active-HIGH low-side N-FET drives; PWM duty = brightness
 * on Green/Blue only (see the WO note above). */

/* ----------------------------------------------------------------------------
 * UPDI RESCUE WINDOW — do not shorten without reading this.
 *
 * PA0 is the UPDI pin, and src/fuses.c sets RSTPINCFG = GPIO so it can drive
 * the Red gate. High-voltage UPDI activation is then the only way back in, and
 * it has a hard deadline: the 100 us..1 ms, 12 V pulse must land WITHIN 8.8 ms
 * OF POWER-ON RESET. Miss it and the pin function fights the pulse, which is
 * exactly what happens once this firmware drives PA0 — measured 2026-12-09, no
 * ipecmd mode (-ORH simple pulse, -ORU power toggle) could re-enter UPDI on a
 * chip running the old build that claimed PA0 ~65 ms after POR.
 *
 * No PICkit mode syncs its pulse to POR, so the only practical fix is to leave
 * PA0 alone for long enough that the deadline stops mattering. We hold it as a
 * high-Z input for PA0_RELEASE_TICKS before claiming it, which gives any
 * programmer seconds instead of milliseconds.
 *
 * Sized for safety, not elegance: getting this too short locks the chip out
 * permanently, and we do not know how long the PICkit takes between energising
 * VDD and firing its pulse. 10 s is a wide margin at zero flash cost (it is a
 * compile-time constant).
 *
 * It costs nothing in normal use either, because the window also closes as
 * soon as any IR command arrives (see main.c): a remote press means somebody
 * is using the lamp, not programming it. Red therefore responds immediately to
 * the first command, and the full 10 s only elapses on a board left idle at
 * power-up — which is exactly when a programmer might want in.
 *
 * Cost while the window is open: Red cannot light, and its gate floats (no
 * pull-down on Q1), so expect the faint Red leakage glow the bring-up plan
 * already documents. Green/Blue/White and IR are live from the first tick.
 * -------------------------------------------------------------------------- */
#include "updi_window.h"
/* Main loop ticks every LOOP_MS = 10 ms (main.c), i.e. 100 Hz. */
#define PA0_RELEASE_TICKS   (PA0_RELEASE_MS / 10)

/* ----------------------------------------------------------------------------
 * NEC timing thresholds, in TCB ticks @ 5 MHz (200 ns/tick).
 * The decoder keys bit values off the *space* widths (NEC is space-encoded).
 * Generous windows; see firmware_plan.md §3 table.
 * -------------------------------------------------------------------------- */
#define NEC_TICKS_US(us)        ((uint16_t)((uint32_t)(us) * (TCB_CLK_HZ / 1000000UL)))

#define NEC_NOISE_MAX           NEC_TICKS_US(280)    /* < this = glitch, ignore  (1400) */
#define NEC_ZERO_MIN            NEC_TICKS_US(280)    /* '0' space window                 */
#define NEC_ZERO_MAX            NEC_TICKS_US(1120)   /* center 562.5us = 2812 ticks      */
#define NEC_ONE_MIN             NEC_TICKS_US(1120)   /* '1' space window                 */
#define NEC_ONE_MAX             NEC_TICKS_US(1960)   /* center 1687.5us = 8438 ticks     */
#define NEC_REPEAT_MIN          NEC_TICKS_US(1960)   /* repeat space window              */
#define NEC_REPEAT_MAX          NEC_TICKS_US(3200)   /* center 2250us = 11250 ticks      */
#define NEC_LEADSPACE_MIN       NEC_TICKS_US(3200)   /* leader space window              */
#define NEC_LEADSPACE_MAX       NEC_TICKS_US(6000)   /* center 4500us = 22500 ticks      */
#define NEC_LEADMARK_MIN        NEC_TICKS_US(6000)   /* leader mark window               */
#define NEC_LEADMARK_MAX        NEC_TICKS_US(12000)  /* center 9000us = 45000 ticks      */

/* ----------------------------------------------------------------------------
 * NEC frame format — standard NEC, 8-bit address 0x00, 8-bit command.
 * Frame bit order (LSB first per byte): addr, ~addr, cmd, ~cmd. 32 bits total.
 * -------------------------------------------------------------------------- */
#define NEC_ADDR_EXPECTED       0x00
#define NEC_FRAME_BITS          32

#endif /* CONFIG_H */
