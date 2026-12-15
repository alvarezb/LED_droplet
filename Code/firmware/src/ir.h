/*
 * ir.h — NEC IR decoder (TCB0 input-capture, pulse-width measurement).
 *
 * Usage from the main loop:
 *   ir_init();          // once, after EVSYS/TCB configured in hw_init
 *   ...
 *   if (ir_poll(&cmd, &is_repeat)) { handle(cmd, is_repeat); }
 */
#ifndef IR_H
#define IR_H

#include <stdint.h>
#include <stdbool.h>

/* Reset decoder state. (TCB0/EVSYS hardware is set up in hw.c.) */
void ir_init(void);

/* Non-blocking. Returns true if a validated command is available since the
 * last call. *cmd is the 8-bit NEC command; *is_repeat is true if this came
 * from a repeat frame (button held) rather than a fresh press. */
bool ir_poll(uint8_t *cmd, bool *is_repeat);

/* TCB0 capture ISR feeds pulse widths to the decoder. Defined in ir.c. */

#endif /* IR_H */
