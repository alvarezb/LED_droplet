/*
 * cmd.c — NEC command -> action mapping, brightness scaling, color table.
 *
 * NEC command bytes are from Droplet_firmware_hardware_reference.md.
 * Brightness scaling lives here (not in led.c): we keep the *selected* color
 * at full scale in `sel_*`, multiply by the brightness LUT value, and write the
 * scaled result into the led state.
 */
#include <avr/pgmspace.h>
#include <stdint.h>
#include <stdbool.h>
#include "cmd.h"
#include "led.h"
#include "effects.h"
#include "hw.h"

/* ---- NEC command codes (hex) ---- */
#define CMD_ON       0x45
#define CMD_OFF      0x46
#define CMD_FLASH    0x47
#define CMD_STROBE   0x44
#define CMD_FADE     0x40
#define CMD_SMOOTH   0x43
#define CMD_BRIGHT_U 0x07
#define CMD_BRIGHT_D 0x15
#define CMD_WHITE    0x09
#define CMD_RED      0x16
#define CMD_ORANGE   0x0C
#define CMD_CREAM    0x08
#define CMD_YELLOW   0x42
#define CMD_GREEN    0x19
#define CMD_GRASS    0x18
#define CMD_SKY      0x1C
#define CMD_CYAN     0x52
#define CMD_BLUE     0x0D
#define CMD_AQUA     0x5E
#define CMD_PURPLE   0x5A
#define CMD_PINK     0x4A

/* Color table: index -> {R,G,B,W} at full scale. White uses the W channel. */
typedef struct { uint8_t r, g, b, w; } rgbw_t;   /* live selection, needs W */
typedef struct { uint8_t r, g, b;    } rgb_t;    /* stored palette, see below */

enum {
    COL_WHITE = 0, COL_RED, COL_ORANGE, COL_CREAM, COL_YELLOW,
    COL_GREEN, COL_GRASS, COL_SKY, COL_CYAN, COL_BLUE,
    COL_AQUA, COL_PURPLE, COL_PINK, COL_COUNT
};

/* Stored as RGB only. Every entry had w = 0 except COL_WHITE, so a fourth
 * byte per row was 13 bytes of padding on a 2 KB part; load_color() fills W
 * in for white instead. */
static const rgb_t color_table[COL_COUNT] PROGMEM = {
    [COL_WHITE]  = {  0,   0,   0},
    [COL_RED]    = {255,   0,   0},
    [COL_ORANGE] = {255,  96,   0},
    [COL_CREAM]  = {255, 160,  80},
    [COL_YELLOW] = {255, 200,   0},
    [COL_GREEN]  = {  0, 255,   0},
    [COL_GRASS]  = {128, 255,   0},
    [COL_SKY]    = {  0, 200, 255},
    [COL_CYAN]   = {  0, 255, 255},
    [COL_BLUE]   = {  0,   0, 255},
    [COL_AQUA]   = {  0, 255, 128},
    [COL_PURPLE] = {128,   0, 255},
    [COL_PINK]   = {255,   0, 128},
};

/* 8-step brightness LUT (0..255 scale factors). Index 0 = dimmest usable. */
#define BRIGHT_STEPS  8
#define BRIGHT_MAX    (BRIGHT_STEPS - 1)
static const uint8_t bright_lut[BRIGHT_STEPS] PROGMEM = {
    16, 32, 64, 96, 128, 176, 216, 255,
};

/* Selected color at full scale, plus current brightness index. */
static rgbw_t  sel;
static uint8_t bright_idx = 7;   /* default full */

/* Scale a 0-255 channel by a 0-255 factor. Using (f+1) so that f=255 maps to
 * unity (255*256>>8 = 255) and f=0 maps to 0 — exact endpoints, no division.
 * (A plain (ch*f)>>8 can never reach full-on: 255*255>>8 = 254.) */
static uint8_t scale8(uint8_t ch, uint8_t f)
{
    return (uint8_t)(((uint16_t)ch * (f + 1)) >> 8);
}

/* Re-apply sel * brightness into the led state (only when no dynamic effect
 * owns the channels). */
static void apply_selected(void)
{
    uint8_t f = pgm_read_byte(&bright_lut[bright_idx]);
    led.r = scale8(sel.r, f);
    led.g = scale8(sel.g, f);
    led.b = scale8(sel.b, f);
    led.w = scale8(sel.w, f);
}

/* Brightness level -> effect speed, shared by FADE and SMOOTH (see FX_DIV in
 * effects.c). Steps are 1, 2, 4, 5, 7, 8, 10, 11, giving:
 *   FADE   round trip  20.4 s (level 0) .. 1.9 s (level 7)
 *   SMOOTH full loop   61.4 s (level 0) .. 5.6 s (level 7)
 *
 * A shift-add rather than a LUT or a branch, purely for flash — idx+1 alone
 * tops out at 8 (2.55 s) and misses the 2 s end, while a lookup table or a
 * special case for the top level cost ~20 bytes of 2 KB. */
#define FX_SPEED(idx)   ((uint8_t)((idx) + 1u + ((idx) >> 1)))

/* What the Bright +/- buttons mean depends on the active effect.
 *
 * In FADE the effect is already animating intensity from 0 to full and back,
 * so scaling intensity on top of it is meaningless — and today it does nothing
 * whatsoever, because apply_selected() is skipped while any effect runs, so the
 * buttons silently moved bright_idx and only showed up after leaving FADE.
 * Instead they retune the ramp speed: brighter = faster.
 *
 * FLASH and STROBE snapshot their colour at effects_set() time and are likewise
 * unaffected; they are left alone deliberately, since their rates are what
 * makes them distinct from each other. */
static void bright_changed(void)
{
    effect_t fx = effects_get();

    if (fx == FX_FADE || fx == FX_SMOOTH) {
        fx_step = FX_SPEED(bright_idx);
    } else if (fx == FX_NONE) {
        apply_selected();
    }
}

static void load_color(uint8_t idx)
{
    sel.r = pgm_read_byte(&color_table[idx].r);
    sel.g = pgm_read_byte(&color_table[idx].g);
    sel.b = pgm_read_byte(&color_table[idx].b);
    sel.w = (idx == COL_WHITE) ? 255 : 0;
    effects_set(FX_NONE);
    apply_selected();
}

void cmd_init(void)
{
    /* Boot: white @ 50%. White color, brightness step nearest 50%. */
    sel.r = 0; sel.g = 0; sel.b = 0; sel.w = 255;
    bright_idx = 4;            /* bright_lut[4] = 128 ~= 50% */
    effects_set(FX_NONE);
    apply_selected();
}

bool cmd_handle(uint8_t c, bool is_repeat)
{
    /* Only brightness commands honor repeats; ignore all other repeats. */
    if (is_repeat && c != CMD_BRIGHT_U && c != CMD_BRIGHT_D) {
        return false;
    }

    switch (c) {
    case CMD_ON:
        led.on = true;
        boost_enable(true);
        return true;

    case CMD_OFF:
        led.on = false;
        boost_enable(false);     /* PA7 LOW: kill LED rail (clean off) */
        return true;

    case CMD_BRIGHT_U:
        if (bright_idx < BRIGHT_MAX) bright_idx++;
        bright_changed();
        return true;

    case CMD_BRIGHT_D:
        if (bright_idx > 0) bright_idx--;
        bright_changed();
        return true;

    case CMD_FLASH:  effects_set(FX_FLASH);  return true;
    case CMD_STROBE: effects_set(FX_STROBE); return true;
    case CMD_FADE:
        effects_set(FX_FADE);
        /* Start at the speed the current brightness level implies, so entering
         * FADE does not reset what the user last chose. */
        fx_step = FX_SPEED(bright_idx);
        return true;

    case CMD_SMOOTH:
        effects_set(FX_SMOOTH);
        fx_step = FX_SPEED(bright_idx);
        return true;

    case CMD_WHITE:  load_color(COL_WHITE);  return true;
    case CMD_RED:    load_color(COL_RED);    return true;
    case CMD_ORANGE: load_color(COL_ORANGE); return true;
    case CMD_CREAM:  load_color(COL_CREAM);  return true;
    case CMD_YELLOW: load_color(COL_YELLOW); return true;
    case CMD_GREEN:  load_color(COL_GREEN);  return true;
    case CMD_GRASS:  load_color(COL_GRASS);  return true;
    case CMD_SKY:    load_color(COL_SKY);    return true;
    case CMD_CYAN:   load_color(COL_CYAN);   return true;
    case CMD_BLUE:   load_color(COL_BLUE);   return true;
    case CMD_AQUA:   load_color(COL_AQUA);   return true;
    case CMD_PURPLE: load_color(COL_PURPLE); return true;
    case CMD_PINK:   load_color(COL_PINK);   return true;

    default:
        return false;            /* unknown code: ignore */
    }
}
