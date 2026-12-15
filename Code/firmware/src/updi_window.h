/*
 * updi_window.h — the single source of truth for the UPDI rescue window.
 *
 * READ THIS BEFORE CHANGING THE NUMBER BELOW.
 *
 * src/fuses.c sets FUSE.SYSCFG0 RSTPINCFG = GPIO so PA0 can drive the Red
 * gate. That is a ONE-WAY DOOR: it disables the only programming interface
 * this board has. The way back in is a high-voltage UPDI pulse, which must
 * land WITHIN 8.8 ms OF POWER-ON RESET — and no PICkit mode syncs its pulse to
 * POR, so that deadline is unreachable in practice.
 *
 * The only thing that keeps these boards reprogrammable is firmware leaving
 * PA0 alone long enough for an ordinary programmer to get in. Shorten this
 * window and you will brick every chip flashed afterwards; there is no
 * recovery short of a dedicated HV unbricker or replacing the part. One board
 * was lost this way on 2026-12-09, before the hold-off existed.
 *
 * fuses.c enforces a floor on this value at compile time — deliberately, so
 * the fuse cannot be programmed by a build that has given up its own way back.
 */
#ifndef UPDI_WINDOW_H
#define UPDI_WINDOW_H

/* How long PA0 stays a high-Z input after reset, in milliseconds.
 * Verified 2026-12-10: at 10000 ms, `make flash` programs and its verify pass
 * reconnects cleanly on a chip with the fuse set and firmware running. */
#define PA0_RELEASE_MS   10000

/* Anything below this is treated as a build error by fuses.c. 5 s is already
 * only ~1.5x what the tool needed; do not lower it to "save" boot latency —
 * the window also closes early on the first IR command (see main.c), so in
 * normal use it costs nothing at all. */
#define PA0_RELEASE_MS_MIN  5000

#endif /* UPDI_WINDOW_H */
