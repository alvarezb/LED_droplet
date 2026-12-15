/*
 * cmd.h — IR command handler.
 *
 * Owns brightness scaling (the 8-step LUT) and the color table. led.c stays in
 * raw 0-255; this layer pre-scales colors by the current brightness before
 * writing the led state. Maps NEC command bytes -> color / effect / brightness
 * / power actions.
 */
#ifndef CMD_H
#define CMD_H

#include <stdint.h>
#include <stdbool.h>

/* Apply the boot color (white @ 50%) at the default brightness. */
void cmd_init(void);

/* Handle one decoded NEC command. is_repeat is true for held-button repeats;
 * only Bright +/- act on repeats, everything else ignores them.
 * Returns true if the led state changed (caller then calls led_apply()). */
bool cmd_handle(uint8_t nec_cmd, bool is_repeat);

#endif /* CMD_H */
