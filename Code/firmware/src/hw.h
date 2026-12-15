/*
 * hw.h — low-level hardware init and boost control.
 */
#ifndef HW_H
#define HW_H

#include <stdbool.h>

/* Full bring-up: clock to 10 MHz, boost on, pin dirs, TCA0 PWM, TCB0 capture,
 * EVSYS routing. Leaves global interrupts ENABLED (calls sei()). */
void hw_init(void);

/* Gate the MT3540 boost (PA7, active-HIGH). true = LED rail on. */
void boost_enable(bool on);

/* Claim PA0 (Red gate) as an output. hw_init() leaves it high-Z on purpose so
 * a programmer can still get in via HV UPDI; the main loop calls this once,
 * PA0_RELEASE_TICKS after boot. See "UPDI RESCUE WINDOW" in config.h. */
void hw_release_pa0(void);

#endif /* HW_H */
