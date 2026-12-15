/*
 * ir.c — NEC decoder using TCB0 input-capture (Pulse-Width Measurement mode).
 *
 * KEY INSIGHT (corrects an earlier plan assumption):
 *   TCB Pulse-Width Measurement mode captures the HIGH-level duration
 *   (restart on rising edge, capture on next falling edge; DS40002318A
 *   §21.3.3.1.5). The IRM-H638T is idle-HIGH / active-LOW, so the modulated
 *   *marks* are LOW and the *spaces* (gaps) are HIGH. Therefore each capture
 *   gives us a SPACE duration directly.
 *
 *   NEC is space-encoded: the bit value is in the space width, not the mark
 *   (all marks are ~562 us). So capturing spaces is exactly what we want, and
 *   we do NOT invert PA3. (Inverting would capture marks, which carry no bit
 *   data — a dead end.)
 *
 * Frame structure as seen by our HIGH-duration captures:
 *   [9ms mark LOW, not captured][4.5ms leader space HIGH]  <- frame start
 *   then 32x: [562us mark LOW][space HIGH]  where space = 562us('0') / 1687us('1')
 * Repeat frame:
 *   [9ms mark LOW][2.25ms space HIGH][562us mark]  <- 2.25ms space => repeat
 *
 * Bit order: NEC sends LSB first within each byte. We shift right and OR the
 * new bit into bit 31, so after 32 bits the first-received bit is in bit 0.
 * Layout: [addr:8][~addr:8][cmd:8][~cmd:8] from LSB to MSB of the 32-bit word.
 */
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>
#include <stdbool.h>
#include "config.h"
#include "ir.h"

/* Decoder states */
typedef enum {
    ST_IDLE,        /* waiting for a leader space */
    ST_DATA,        /* collecting 32 data-bit spaces */
} ir_state_t;

static volatile ir_state_t  state      = ST_IDLE;

/* Frame bytes collected as they arrive — byte-wise, NO 32-bit math in the ISR.
 * NEC sends LSB first within each byte and the bytes in order:
 *   frame[0]=addr, frame[1]=~addr, frame[2]=cmd, frame[3]=~cmd.
 * Each byte is filled bit-by-bit; bit_in_byte 0..7, byte_idx 0..3. */
static volatile uint8_t     frame[4];
static volatile uint8_t     byte_idx;
static volatile uint8_t     bit_in_byte;

/* Event flags set by the ISR; consumed/decoded by ir_poll() in main context. */
static volatile bool        frame_ready  = false;  /* 32 raw bits collected */
static volatile bool        repeat_ready = false;  /* repeat space seen */

/* Last validated command, re-emitted on repeat frames. Owned by main context. */
static uint8_t              last_cmd  = 0;
static bool                 have_last = false;

void ir_init(void)
{
    state        = ST_IDLE;
    byte_idx     = 0;
    bit_in_byte  = 0;
    frame_ready  = false;
    repeat_ready = false;
    have_last    = false;
}

/*
 * TCB0 capture interrupt — MINIMAL. One HIGH-pulse (space) width per fire.
 * Does only: classify the pulse, accumulate raw bits byte-wise, set a flag.
 * NO validation, NO 32-bit arithmetic — that work is done in ir_poll().
 * Reading CCMP (16-bit; low byte first) clears the CAPT flag.
 */
ISR(TCB0_INT_vect)
{
    uint16_t width = TCB0.CCMP;

    if (width < NEC_NOISE_MAX) {
        return;                                  /* glitch */
    }

    /* Leader space -> begin collecting a fresh frame. */
    if (width >= NEC_LEADSPACE_MIN && width <= NEC_LEADSPACE_MAX) {
        state       = ST_DATA;
        byte_idx    = 0;
        bit_in_byte = 0;
        frame[0] = frame[1] = frame[2] = frame[3] = 0;
        return;
    }

    /* Repeat space -> flag a repeat (main loop decides what to do with it). */
    if (width >= NEC_REPEAT_MIN && width <= NEC_REPEAT_MAX) {
        state        = ST_IDLE;
        repeat_ready = true;
        return;
    }

    if (state != ST_DATA) {
        return;
    }

    /* Classify the data-bit space. */
    uint8_t bit;
    if (width >= NEC_ZERO_MIN && width <= NEC_ZERO_MAX) {
        bit = 0;
    } else if (width >= NEC_ONE_MIN && width <= NEC_ONE_MAX) {
        bit = 1;
    } else {
        state = ST_IDLE;                         /* out of range: abort frame */
        return;
    }

    /* Accumulate LSB-first into the current byte (8-bit shift only). */
    frame[byte_idx] = (uint8_t)((frame[byte_idx] >> 1) | (bit << 7));
    if (++bit_in_byte >= 8) {
        bit_in_byte = 0;
        if (++byte_idx >= 4) {
            frame_ready = true;                  /* all 32 bits in */
            state = ST_IDLE;
        }
    }
}

/*
 * Validate a completed frame (main context, NOT the ISR).
 * frame[0]=addr, frame[2]=cmd, frame[3]=~cmd. Standard NEC: addr must match and
 * cmd == (uint8_t)~cmd_inv. The ~addr byte is not checked (tolerate remotes
 * that don't complement the address; the addr value itself is still checked).
 */
static bool nec_validate(uint8_t *cmd_out)
{
    uint8_t addr    = frame[0];
    uint8_t cmd     = frame[2];
    uint8_t cmd_inv = frame[3];

    if (addr != NEC_ADDR_EXPECTED)  return false;
    if (cmd != (uint8_t)(~cmd_inv)) return false;

    *cmd_out = cmd;
    return true;
}

bool ir_poll(uint8_t *cmd, bool *is_repeat)
{
    /* Snapshot + clear the ISR flags atomically. */
    cli();
    bool fr = frame_ready;
    bool rr = repeat_ready;
    frame_ready  = false;
    repeat_ready = false;
    sei();

    /* A complete fresh frame takes priority over a repeat. */
    if (fr) {
        uint8_t c;
        if (nec_validate(&c)) {
            last_cmd   = c;
            have_last  = true;
            *cmd       = c;
            *is_repeat = false;
            return true;
        }
        /* invalid frame: fall through (maybe a repeat is also pending) */
    }

    if (rr && have_last) {
        *cmd       = last_cmd;
        *is_repeat = true;
        return true;
    }

    return false;
}

