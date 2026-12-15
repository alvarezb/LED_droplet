/*
 * effects.c — FLASH, STROBE, FADE, SMOOTH.
 *
 * effects_tick() is called from the main loop at a fixed cadence (TICK_HZ).
 * Each effect keeps its phase in module-static state. SMOOTH interpolates
 * between perceptual waypoints in Flash — no HSV math, no division.
 */
#include <avr/pgmspace.h>
#include <stdint.h>
#include "effects.h"
#include "led.h"

/* Main-loop tick rate. Effect periods below are expressed in ticks. */
#define TICK_HZ          100

#define FLASH_HALF       (TICK_HZ / 20)   /* ~10 Hz toggle  (5 ticks)  */
#define STROBE_HALF      (TICK_HZ / 40)   /* ~20 Hz toggle  (2 ticks, min 1) */
#define FADE_STEP        4                /* default ramp delta per update */

/* FADE and SMOOTH advance every FX_DIV-th tick, not every tick, and share one
 * prescaler and one speed (fx_step) because only one effect is ever active.
 * Without the divider the slow ends are unreachable: FADE's floor would be
 * 255 / 1 / 100 Hz = 5.1 s, and SMOOTH's 1536 / 1 / 100 Hz = 15.4 s.
 *
 *   FADE   round trip = 2 * 255 * FX_DIV / (fx_step * TICK_HZ) = 20.4 / fx_step
 *   SMOOTH full loop  = 1536  * FX_DIV / (fx_step * TICK_HZ)   = 61.4 / fx_step
 *
 * FLASH and STROBE deliberately bypass this — they are defined by their rates,
 * and a /4 would turn 10 Hz and 20 Hz into 2.5 Hz and 5 Hz. */
#define FX_DIV           4

static effect_t  active   = FX_NONE;
static uint16_t  phase    = 0;            /* generic per-effect counter */
static uint8_t   base_r, base_g, base_b, base_w;  /* color snapshot for flash/strobe/fade */
static uint8_t   fade_level;
static int8_t    fade_dir;
/* Shared speed for FADE and SMOOTH, written directly by cmd.c so the remote's
 * brightness buttons control SPEED rather than intensity (see bright_changed()
 * there for why). Larger = faster; see the FX_DIV comment for the formulas.
 *
 * Exposed as a global rather than behind a setter purely for flash, same
 * pattern as `led` itself. Must never be 0 — that freezes both effects — and
 * cmd.c only ever writes 1..11. */
uint8_t fx_step = FADE_STEP;

/* Tick prescaler shared by FADE and SMOOTH. */
static uint8_t fx_pre;

/* SMOOTH waypoints — perceptual hues, 3 bytes each (R,G,B). W held at 0.
 *
 * TWO things are deliberate here and easy to "tidy" back into bugs.
 *
 * 1. The warm hues (scarlet/orange/amber/yellow) are NOT redundant. Every
 *    transition except red->green moves a single channel (green->cyan raises B,
 *    cyan->blue drops G, ...), so red->green is the only one needing both R and
 *    G high at once — that is what yellow is. With a single orange between
 *    them, R collapses 255->0 while G climbs and the segment is already
 *    green-dominant by halfway (R=128, G=192): the cycle looks like it jumps
 *    straight from red to green.
 *
 * 2. Every segment gets the same number of ticks, so the count of waypoints in
 *    each region sets how long the eye spends there — not their hue spacing.
 *    With cool hues outnumbering warm ones the loop measured 42% warm / 58%
 *    cool and read as green/blue-heavy. Weighting warm entries brings it to
 *    ~58%. Removing warm entries will re-break that balance even though
 *    nothing looks wrong in the table.
 *
 *    The same reasoning applies on the other side of red: magenta->red was a
 *    single fast segment, so the purple approach to red barely registered.
 *    Pink splits it, taking that region from ~13% to ~19% of the loop. */
static const uint8_t smooth_pts[][3] PROGMEM = {
    {255,   0,   0},  /* red     */
    {255,  40,   0},  /* scarlet */
    {255,  96,   0},  /* orange  */
    {255, 150,   0},  /* amber   */
    {255, 210,   0},  /* yellow  */
    {  0, 255,   0},  /* green   */
    {  0, 255, 255},  /* cyan    */
    {  0,   0, 255},  /* blue    */
    {255,   0, 128},  /* magenta */
    {255,   0,  56},  /* pink    */
};
#define SMOOTH_N   (sizeof(smooth_pts) / sizeof(smooth_pts[0]))
/* Ticks to traverse one segment. MUST be a power of two: the divide/modulo by
 * this value would otherwise pull in __udivmodhi4 (16-bit divide helper) and
 * inflate the hot path. 256 ticks @ 100 Hz = 2.56 s/segment, so the six-hue
 * loop takes ~15.4 s. 256 is also the practical ceiling: `pos` below is a
 * uint8_t, and going further needs a wider type. */
#define SMOOTH_SEG_TICKS  256
#define SMOOTH_SEG_SHIFT  8    /* log2(SMOOTH_SEG_TICKS) */
#define SMOOTH_SEG_MASK   (SMOOTH_SEG_TICKS - 1)

static void snapshot_color(void)
{
    base_r = led.r; base_g = led.g; base_b = led.b; base_w = led.w;
}

void effects_set(effect_t fx)
{
    active = fx;
    phase  = 0;
    switch (fx) {
    case FX_FLASH:
    case FX_STROBE:
        snapshot_color();
        break;
    case FX_FADE:
        snapshot_color();
        fade_level = 255;
        fade_dir   = -1;
        break;
    case FX_SMOOTH:
        led.w = 0;
        break;
    case FX_NONE:
    default:
        break;
    }
}

effect_t effects_get(void)
{
    return active;
}


/* out = a + ((b - a) * t) / 256, with t in 0..255. Uses the AVR hardware
 * multiplier; no division (the >>8 is a byte select). */
static uint8_t lerp8(uint8_t a, uint8_t b, uint8_t t)
{
    return (uint8_t)((int16_t)a + (((int16_t)(b - a) * t) >> 8));
}

static int tick_flash(uint8_t half)
{
    phase++;
    if (phase >= (uint16_t)(2 * half)) {
        phase = 0;
    }
    int on = (phase < half);
    if (on) {
        led.r = base_r; led.g = base_g; led.b = base_b; led.w = base_w;
    } else {
        led.r = led.g = led.b = led.w = 0;
    }
    return 1;
}

static int tick_fade(void)
{
    int16_t lv = (int16_t)fade_level + fade_dir * fx_step;
    if (lv <= 0)   { lv = 0;   fade_dir = +1; }
    if (lv >= 255) { lv = 255; fade_dir = -1; }
    fade_level = (uint8_t)lv;

    led.r = lerp8(0, base_r, fade_level);
    led.g = lerp8(0, base_g, fade_level);
    led.b = lerp8(0, base_b, fade_level);
    led.w = lerp8(0, base_w, fade_level);
    return 1;
}

static int tick_smooth(void)
{
    uint8_t seg = (uint8_t)(phase >> SMOOTH_SEG_SHIFT);   /* phase / 64 */
    uint8_t pos = (uint8_t)(phase & SMOOTH_SEG_MASK);     /* phase % 64 */
    /* map pos to t (0..255): pos * 256 / SMOOTH_SEG_TICKS, which at 256 is
     * simply pos. Keep this in step with SMOOTH_SEG_TICKS if you change it. */
    uint8_t t = pos;

    uint8_t a_idx = seg;
    uint8_t b_idx = (uint8_t)(seg + 1);
    if (b_idx >= SMOOTH_N) b_idx = 0;     /* wrap without modulo */

    uint8_t ar = pgm_read_byte(&smooth_pts[a_idx][0]);
    uint8_t ag = pgm_read_byte(&smooth_pts[a_idx][1]);
    uint8_t ab = pgm_read_byte(&smooth_pts[a_idx][2]);
    uint8_t br = pgm_read_byte(&smooth_pts[b_idx][0]);
    uint8_t bg = pgm_read_byte(&smooth_pts[b_idx][1]);
    uint8_t bb = pgm_read_byte(&smooth_pts[b_idx][2]);

    led.r = lerp8(ar, br, t);
    led.g = lerp8(ag, bg, t);
    led.b = lerp8(ab, bb, t);
    led.w = 0;

    /* Subtract rather than zero: with fx_step > 1 phase can overshoot the
     * limit, and zeroing would discard the remainder and jolt the hue. */
    phase += fx_step;
    if (phase >= (uint16_t)(SMOOTH_N * SMOOTH_SEG_TICKS)) {
        phase -= (uint16_t)(SMOOTH_N * SMOOTH_SEG_TICKS);
    }
    return 1;
}

int effects_tick(void)
{
    switch (active) {
    case FX_FLASH:  return tick_flash(FLASH_HALF);
    case FX_STROBE: return tick_flash(STROBE_HALF ? STROBE_HALF : 1);

    case FX_FADE:
    case FX_SMOOTH:
        /* Skip all but every FX_DIV-th tick. Returning 0 also means the caller
         * does not redraw, so skipped ticks cost almost nothing. */
        if (++fx_pre < FX_DIV) {
            return 0;
        }
        fx_pre = 0;
        return (active == FX_FADE) ? tick_fade() : tick_smooth();

    case FX_NONE:
    default:        return 0;
    }
}
