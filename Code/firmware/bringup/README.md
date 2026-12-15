# Droplet bring-up firmware

Single-file diagnostic programs for hardware bring-up, one per early stage of
`Droplet_bringup_plan.md`. Each is standalone (no shared sources), touches the
minimum pins for its job, and sets the same 10 MHz clock as the application.

Flash them **before** the full application to separate hardware faults from
firmware-logic faults.

| File | Stage | Pins | What it proves |
|---|---|---|---|
| `01_boost_toggle.c` | 1–2 | PA7 | MT3540 boost: VREG rises/collapses as PA7 toggles ~1 Hz |
| `02_clock_blink.c`  | 3   | PA1 | MCU runs your code; CLK_PER is really 10 MHz (1 kHz on scope) |
| `03_led_walk.c`     | 5   | PA7, PA0/1/2/6 | Each LED channel lights independently via real TCA0 PWM (~39 kHz) |
| `04_ir_monitor.c`   | 6   | PA7, PA3, PA1, PA6 | IRM-H638T receiver alive: White LED blinks per remote press |
| `05_red_white_toggle.c` | 3b | PA7, PA0, PA6 | Red+White FET/LED hardware as plain GPIO (~1 Hz on/off, no PWM) |
| `06_color_cycle.c`  | 5b  | PA7, PA0/1/2/6 | All four strings in turn, 1 s each, plain GPIO (the channels 03 can't reach) |

## Build & flash

Toolchain, flags and flashing behaviour mirror `../Makefile`. Build one test at
a time with `TEST=`:

```sh
make TEST=01_boost_toggle          # -> build/01_boost_toggle.hex
make TEST=01_boost_toggle flash    # build + flash
make all                           # build every test
make clean
```

Everything about toolchain setup, wiring and power, HV UPDI activation, the
`DFP=` override, `tool-reset` and flashing troubleshooting lives in
[`../README.md`](../README.md) — this file covers only what each test does.
`TEST=` is the one addition: it selects which program to build and flash.

## Notes per test

**01_boost_toggle** — `DWELL_MS` (default 1000) sets the half-period; raise it
for longer DMM settle time. Scope VREG's rising edge to confirm soft-start
settles within the 1 ms the application allows before driving PWM.

**02_clock_blink** — measure PA1: **1 kHz = clock OK (10 MHz)**; **~333 Hz =
prescaler write failed (still 3.333 MHz)**; no edges = MCU not running. The
Green LED only lights if the boost rail happens to be up — this test doesn't
enable PA7, so **scope the PA1 pin**, don't rely on the LED. To prove the
diagnostic is sensitive, comment out `clock_init()` and you should read ~333 Hz.

**03_led_walk** — walks Green → Blue → White → **Red last**. Red is PA0 = the
UPDI pin, so it glitches during flashing; judge Red only after a clean reset.
Red dead while G/B/W work points at the PA0 FET or UPDI sharing, not the PWM.

**05_red_white_toggle** — exists because on the 8-pin ATtiny202, PA0 (Red) has
no TCA0 output and PA6 (White) is WO0 not WO3, so neither can be PWM'd by the
app's split-mode timer (see Stage 5 finding in the bring-up plan). This drives
PA0 and PA6 as plain GPIO, ~1 Hz full on/off, with the boost on, to test the
Red and White FET + LED hardware directly. Both should blink once per second; a
dark channel now points at that FET/LED/solder, since the gate is finally
getting a clean drive. Note this drives PA0, so Red glitches during flashing.

**06_color_cycle** — Red → Green → Blue → White, 1 s each, one at a time, full
brightness, no off-gap. Plain GPIO, because PA0 and PA6 cannot be driven by TCA0
on this package (same finding as 05), so this is the only test that exercises
**all four** strings — `03_led_walk` silently covers Green and Blue only. Proves
each FET/LED/resistor path and that channels don't bleed; says nothing about PWM
or brightness. Drives PA0, so it relies on the `PA0_RELEASE_MS` hold-off to stay
reflashable — HV activation does **not** rescue a chip built without it (see
"PA0 is shared" in `../README.md`).

**04_ir_monitor** — point a known-good NEC remote and press buttons: **White
blinks once per press** (the reliable no-scope check). The Green "mirror" is a
coarse 1 ms poll and aliases the sub-ms NEC marks — for a true frame capture,
scope **PA3 directly**. Idle PA3 should sit at ~VDD (HIGH); no idle-HIGH means a
receiver power/decoupling fault, idle-HIGH with no LOW pulses on a press means
wrong carrier (must be 38 kHz) or a dead remote. This test proves the receiver
front-end only; NEC *decoding* is confirmed later by the full app (a color
button changes the LED).
