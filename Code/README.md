# Droplet / Teardrop — documentation index

IR-controlled RGBW LED pendant on an ATtiny202 (tinyAVR 0-series).
**Start here**, then go to the one document that owns what you need.

## Which document owns what

Each fact lives in exactly ONE place. The others link to it. This rule exists
because it was broken: a wrong TCA0 pin map was copied into four documents, got
corrected in three of them, and the surviving copy in `firmware_plan.md` still
read "confirmed" weeks later. If you find a fact restated in two documents,
delete one and link instead.

| Document | Owns | Do NOT put here |
|---|---|---|
| [`Droplet_firmware_hardware_reference.md`](Droplet_firmware_hardware_reference.md) | **Board + chip facts.** Pin map, TCA0 pad map, power tree, IR code table, datasheet notes | procedures, history |
| [`firmware/README.md`](firmware/README.md) | **Toolchain, build, flashing.** make targets, ipecmd flags, the PA0/UPDI hazard | chip facts, design rationale |
| [`firmware/src/updi_window.h`](firmware/src/updi_window.h) | **The UPDI rescue window value** (`PA0_RELEASE_MS`) and why it must stay large | anything else |
| [`firmware_plan.md`](firmware_plan.md) | **Design rationale** — why the clock, timer, decoder and effects are built this way | pin maps, flashing procedure |
| [`Droplet_bringup_plan.md`](Droplet_bringup_plan.md) | **Bring-up procedure and findings log** (history, dated) | current reference facts |
| [`firmware/bringup/README.md`](firmware/bringup/README.md) | **What each numbered bring-up test does** | flashing procedure |

## The two things that will bite you

**1. Red and White cannot be PWM'd.** On the 8-pin ATtiny202, PA0 (Red) and PA6
(White) have no TCA0 waveform output — only PA1 (Green) and PA2 (Blue) do. The
original design assumed otherwise and the assumption reached shipped source.
Red and White are on/off until someone writes software PWM. Authoritative pad
map: the hardware reference.

**2. PA0 is the UPDI pin, and the fuse that frees it is a one-way door.**
`firmware/src/fuses.c` sets `RSTPINCFG = GPIO` so PA0 can drive the Red gate.
After that, UPDI entry needs a 12 V pulse landing within **8.8 ms of power-on
reset**, and no PICkit mode can do that. The only reason these boards stay
reflashable is that firmware leaves PA0 high-Z for `PA0_RELEASE_MS` (10 s) after
reset. One board was lost before that existed. `fuses.c` has a compile-time
`#error` guarding the window — a loud failure, not a guarantee; anyone editing
the source can remove it. Details: `firmware/README.md`.

## Quick start

```sh
cd firmware && make          # build
cd firmware && make flash    # erase, program, verify (battery out, PICkit powers the board)
```

No UPDI header exists on this board — `/PA0` reaches only `U1` pin 6 and the
`R11` pad, so the programmer is clipped to an SOIC pin. **A lost clip looks
exactly like a dead chip** ("Failed to get Device ID", total silence). Reseat it
before diagnosing anything else; that cost an evening once.

## Settled design decisions — do not re-propose these

| Proposal | Decision |
|---|---|
| Gate pull-downs on Q1–Q4 | **No.** Accept the faint Red leakage glow while a gate is undriven (power-on, during the PA0 hold-off, mid-programming). Recorded in `Droplet_bringup_plan.md` Stage 1–2 and reaffirmed 2026-12-10. |
| Pull-down on PA7 (boost EN) | **No.** VREG is indeterminate while no firmware is driving PA7; live with it. |
| UPDI test point / programming pad on PA0 | **No.** The SOIC clip is the programming interface. If it stops working, reseat it. |
| Freeing flash "for headroom" | **No.** Empty flash buys nothing until a feature needs it. Do not shave bytes, pack tables or propose an ATtiny402 swap pre-emptively — deal with it when something actually does not fit. |
| Firmware under-voltage protection / battery monitoring | **No.** The build uses **protected 1S LiPo cells**; the pack handles over-discharge, over-current and over-charge. Do not propose BOD fuses, ADC battery monitoring or sleep modes as safety measures. (Note for context, not action: the MCU draws 3-4 mA continuously since `VBATT` feeds its VDD directly and there is no sleep, so the cell goes flat in days from "off" — flat, not damaged.) |

These are owner decisions, not oversights. They were each raised and declined.
The consequence is that **the `PA0_RELEASE_MS` hold-off in
`firmware/src/updi_window.h` is the only thing protecting reprogrammability** —
there is no hardware fallback. Treat that constant accordingly.
