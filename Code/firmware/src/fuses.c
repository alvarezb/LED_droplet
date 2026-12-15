/*
 * fuses.c — fuse (configuration byte) definitions, emitted into the .fuse
 * section and programmed from the hex alongside the application flash.
 *
 * WHY THIS FILE EXISTS — the Red channel depends on it.
 *
 * PA0 is both the Red LED gate and the UPDI pin. Which one the pad actually
 * serves is decided by FUSE.SYSCFG0's RSTPINCFG field, NOT by firmware:
 *
 *     RSTPINCFG   0x0 = GPIO     0x1 = UPDI (factory default)   0x2 = RESET
 *
 * The ATtiny202 ships with SYSCFG0 = 0xF6, i.e. RSTPINCFG = 0x1 = UPDI. In
 * UPDI mode the UPDI peripheral owns the pad: PORTA.DIR/OUT writes to bit 0
 * never reach the pin, so nothing in firmware can switch the Red gate. With
 * no gate pull-down on Q1 (PA0 -> R11 4.7k -> Q1.G is the only path; see
 * Droplet.kicad_sch) the gate then sits high and the Red string is lit
 * permanently — the "Red always on during the colour cycle" symptom.
 *
 * Setting RSTPINCFG = GPIO hands PA0 to PORTA and makes Red controllable.
 *
 * !!! CONSEQUENCE — UPDI NOW REQUIRES THE 12 V HV PULSE !!!
 *   With RSTPINCFG = GPIO, ordinary UPDI entry no longer works; the programmer
 *   must apply a high-voltage activation pulse. The Makefiles already pass
 *   -ORH on every target, so `make flash` / `ping` / `erase` keep working.
 *   HV activation is temporary: the pin reverts to GPIO after the next reset.
 *   There is no permanent lockout. Do NOT remove -ORH after this change.
 *
 * EVERY FIELD IS SPECIFIED DELIBERATELY. A partial initializer leaves the
 * unlisted fuses at 0, and OSCCFG = 0 selects a reserved FREQSEL — that would
 * break the 20 MHz OSC20M the /2 prescaler divides down to CLK_PER = 10 MHz,
 * and with it the PWM rate and every NEC timing window. Values below are the
 * ATtiny202 factory defaults (ATtiny202.atdf) except SYSCFG0.
 */
#include <avr/io.h>
#include <avr/fuse.h>
#include "updi_window.h"

/* ---------------------------------------------------------------------------
 * INTERLOCK — do not remove.
 *
 * Programming RSTPINCFG = GPIO without leaving PA0 free long enough to get
 * back in is how you permanently lose a board. These two things must travel
 * together, so a build that has shortened (or never defined) the rescue window
 * is refused here rather than silently producing a one-shot chip.
 * ------------------------------------------------------------------------- */
#if !defined(PA0_RELEASE_MS)
#  error "PA0_RELEASE_MS undefined: fuses.c sets RSTPINCFG=GPIO, which needs the UPDI rescue window. Include updi_window.h."
#endif
#if PA0_RELEASE_MS < PA0_RELEASE_MS_MIN
#  error "PA0_RELEASE_MS is below PA0_RELEASE_MS_MIN. RSTPINCFG=GPIO plus a short window permanently bricks the chip - see src/updi_window.h."
#endif

FUSES = {
    .WDTCFG  = 0x00,   /* default: WDT off, no window                        */
    .BODCFG  = 0x00,   /* default: BOD disabled                              */
    .OSCCFG  = 0x7E,   /* default: FREQSEL = 0x2 = 20 MHz  <- must not be 0  */
    .TCD0CFG = 0x00,   /* default: no TCD0 output overrides                  */
    .SYSCFG0 = 0xF2,   /* default 0xF6, RSTPINCFG UPDI(0x1) -> GPIO(0x0)     */
    .SYSCFG1 = 0xFF,   /* default: SUT = 0x7 = 64 ms start-up                */
    .APPEND  = 0x00,   /* default: no application data section              */
    .BOOTEND = 0x00,   /* default: no boot section                          */
};
