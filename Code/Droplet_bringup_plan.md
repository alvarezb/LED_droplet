# Droplet — Hardware Bring-Up Plan

Target: ATtiny202 + MT3540 boost + RGBW LEDs + IRM-H638T, controlled by the firmware in `firmware/src/`.

**Guiding principle:** power before signals, signals before features. Each stage gates the next — don't proceed on a stage that's failing. Most early stages run **before** flashing the application firmware so you isolate hardware faults from firmware faults.

A central risk for this board: **PA0 is both the Red LED gate and the UPDI/RESET programming pin** (per `Droplet_firmware_hardware_reference.md`). Use an HV UPDI programmer (no fuse lockout), and expect PA0's state to be disturbed during any programming event.

---

## Stage 0 — Pre-power inspection (no power applied)

Goal: catch shorts and reversed parts before energizing anything.

1. **Visual / DMM continuity** on the bench supply rails. Confirm no short from VBAT→GND, VREG→GND, or VDD→GND (DMM in continuity/resistance, expect non-zero, no beep).
2. **Boost inductor & diode orientation** on the MT3540 — these are the parts most likely to be wrong and most likely to fail loudly.
3. **LED polarity**: common anode goes to VREG; each cathode to its N-FET drain. Confirm the FET source is to GND and gate to the MCU pin.
4. **Programming header** reachable on PA0/UPDI and GND.

Pass criteria: no rail-to-GND shorts; parts oriented per BOM.

---

## Stage 1 — Power tree, boost OFF (current-limited bench supply)

The power tree is: `VBAT → MCU VDD directly` and `VBAT → MT3540, gated by PA7 → VREG → LED anodes`. The MCU survives with the boost off, which is what makes staged bring-up possible. PA7 is **High-Z at reset**, so the MT3540 EN pin floats until firmware drives it — keep this in mind, a floating EN can read either state.

1. Bench supply at nominal VBAT, **current limit set low** (e.g. 50–100 mA) to catch shorts.
2. Measure **VDD at the MCU**. It should equal VBAT (no regulator in that path).
3. With no firmware running and PA7 floating, **VREG is indeterminate** — don't judge the boost here. Just confirm the MCU rail is clean and quiescent current is sane (microamps to low mA, not hundreds of mA).

Pass criteria: VDD ≈ VBAT, current draw low and stable. If current slams into the limit, stop — likely a boost or LED-rail short.

> Tip: at this point you can tack a wire to **force MT3540 EN HIGH** (to VBAT) to bring the boost up *without firmware*. That's the cleanest way to characterize the boost in isolation (Stage 2). Remove it before flashing.

---

## Stage 2 — Boost converter (MT3540) verification

The output voltage is **fixed in hardware** by the FB divider; firmware only switches it on/off. So you are verifying the *hardware* set-point, not anything programmable.

**Method A — forced EN, no firmware (recommended first):**

1. Drive EN HIGH (jumper to VBAT). 
2. Measure **VREG** with a DMM. It should sit at the FB-programmed target. Compute the expected value from your FB resistor divider and the MT3540 reference (the datasheet FB reference is the number to check against — confirm it from the MT3540 datasheet you're using, not from memory). Common designs target a few volts above the highest LED Vf.
3. **Load test**: VREG feeds LED anodes through the channel FETs. With no LEDs on, it's unloaded. Apply a representative resistive load (or turn on one LED channel manually by pulling its gate high through a resistor) and confirm VREG holds within tolerance and doesn't collapse.
4. **Scope VREG** for switching ripple and clean soft-start. `hw.c` allows 1 ms settle after enable (`_delay_ms(1)`, soft-start ≤ 0.2 ms per the comment) — confirm the rail is actually stable within that window. If it isn't, the firmware settle delay is too short and the first LED frame will be driven into an unsettled rail.

**Method B — firmware-driven (after Stage 4 flash):** `boost_enable(true)` runs in `hw_init()` before PWM starts, and `CMD_ON`/`CMD_OFF` (0x45/0x46) toggle it at runtime. Verify PA7 goes HIGH within a couple ms of power-on, and that VREG drops to ~0 on OFF (clean rail kill = the intended sleep behavior).

Pass criteria: VREG at the FB target ±tolerance, holds under load, ripple acceptable, soft-start within the firmware settle window, and PA7-controlled on/off works.

### Stage 2b — Off-state rail & gate-leakage check (do this *here*, with the gate undriven)

This belongs in Stage 1–2, not later, because it can only be observed cleanly while the channel gates are **undriven** — which is exactly the state during the `01_boost_toggle` test (it configures only PA7; PA0/1/2/6 are left in their reset state). Once any LED-driving firmware runs, the gates are actively held low and this symptom is masked.

Two findings to check, both observed during bring-up:

1. **Does VREG actually collapse when PA7 is LOW?** The MT3540 is a boost: its inductor + catch diode form a DC path from input to output, so with the converter disabled VREG does **not** go to 0 — it idles at roughly (VIN − Vdiode). If you measure ~VIN on VREG with PA7 LOW, that's pass-through, not a fault in itself, but it means the LED anodes stay energized even in "off." Note this: the firmware's `CMD_OFF` "clean rail kill" assumption (Stage 7) is only as clean as this rail allows.

2. **Faint LED glow with all channels "off."** With the anodes held at the pass-through (or boosted) rail and a channel's gate **not firmly pulled low**, a few µA can leak through the string — visible as a faint glow, below what a handheld DMM can resolve as current. Watch especially for **Red (PA0)**: PA0 doubles as UPDI/RESET and after a programming session sits in a weakly-defined state, so it's the most likely channel to glow when undriven.

Diagnostic steps:
- Note whether the glow tracks PA7: glow only when PA7 HIGH (boosted rail leakage) vs. glow even when PA7 LOW (pass-through rail keeps anodes hot).
- Tie the suspect gate (e.g. PA0) to GND through ~10 kΩ. If the glow dies, it's gate-drive / missing pull-down, not a leaky FET or shorted LED.
- **Check the schematic for a gate pull-down on each channel FET.** A pull-down (typ. 100 kΩ) holds the FET off whenever the MCU pin is high-Z (at reset, mid-programming, before `pins_init()`). If PA0 is the only channel glowing, suspect a missing/incorrect pull-down on that gate, or the UPDI pin's reset state, specifically.

Pass criteria for 2b: with all channels commanded/left off, no channel conducts; if the rail is pass-through by topology, confirm a gate pull-down strategy exists so undriven pins can't light the LEDs. (Firmware sleep-current consequences are revisited in Stage 7 — don't chase them here.)

**Reaffirmed 2026-12-10:** no gate pull-downs, no PA7 pull-down, and no UPDI
test point will be added. The SOIC clip stays the programming interface and gets
reseated when it misbehaves. See "Settled design decisions" in `README.md`.

**Bring-up finding (this board, confirmed):** VREG set-point and LED Vf measured close to expected — both pass. The channel FETs have **no gate pull-down resistors**, so an undriven gate on the pass-through rail leaks a few µA → faint Red glow (worst on PA0, which is also UPDI and floats after programming). Decision for this build: **do not add hardware pull-downs and do not change firmware to mitigate** — accept the residual glow during the firmware-absent windows (power-on reset before `pins_init()`, and during/after a UPDI flash). Noted for the record; not a bring-up blocker. The application's normal OFF path already writes 0-duty to all gates, so steady-state OFF holds them low regardless.

---

## Stage 3 — MCU alive & programmable

1. **Connect the HV UPDI programmer** (jtag2updi / pymcuprog / the tool you use) and read the device signature. Reading the ATtiny202 SIG row confirms power, clock, and the UPDI link in one shot.
2. **Flash a minimal blink first**, not the full app — toggle one safe GPIO (e.g. PA1/Green gate, *not* PA0/UPDI) and scope it. This isolates "MCU runs my code" from "the app logic is correct."
3. Confirm the clock: firmware sets `CLKCTRL.MCLKCTRLB = PDIV_2X | PEN` → **CLK_PER = 10 MHz** (from reset default 3.333 MHz). If you scope a GPIO toggle, the timing should reflect 10 MHz, not 3.33 MHz — a quick sanity check that the CCP-protected clock write took.

Pass criteria: signature reads, minimal firmware runs, clock is 10 MHz.

> Note on PA0: because it's the UPDI pin, the Red channel will glitch during programming. Don't interpret Red behavior during/after a flash as a fault until the device has cleanly reset into application code.

---

## Stage 4 — Flash application firmware, verify boot state

Flash `build/droplet.hex`. The intended **boot state is white @ ~50%** (`cmd_init()`: white color, `bright_idx = 4` → LUT value 128; `led_init()` boots with `BOOT_ON`).

On power-up you should see, in order (from `hw_init()` → `main()`):

1. PA7 goes HIGH (boost on), ~1 ms settle.
2. TCA0 split-mode PWM starts, all duties 0.
3. `led_apply()` writes the boot state → **White LED at ~50% duty**, others off.

Pass criteria: white channel lights at roughly half brightness immediately on power-up, no flicker, no other color bleeding on. If white is full-bright or off, suspect the W→PA6→HCMP0 path or the boost rail.

---

## Stage 5 — LED channels (one at a time)

Each channel is a low-side N-FET, **active-HIGH gate**, PWM'd by TCA0 split mode. The mapping the firmware *assumes* is:

| Color | Pin | TCA0 output (firmware *assumes*) | Reality on 8-pin SOIC (DS p.17) |
|---|---|---|---|
| Red   | PA0 | WO0 / `LCMP0` | ❌ **PA0 has NO TCA0 output** (RESET/UPDI only) |
| Green | PA1 | WO1 / `LCMP1` | ✅ PA1 = WO1 |
| Blue  | PA2 | WO2 / `LCMP2` | ✅ PA2 = WO2 |
| White | PA6 | WO3 / `HCMP0` | ❌ PA6 = **WO0**, not WO3 (WO3 is on PA3) |

> ⛔ **BRING-UP FINDING — the firmware's Red AND White pin assignments are WRONG for the 8-pin ATtiny202 (DS40002318A).**
> Symptoms observed: Green & Blue work with clean PWM; **White never activates, PA6 flat on scope**; **Red shows only a constant faint glow with no brightness change in its own slot** (PA0 PWM never reaches the gate).
>
> Authoritative pad map: the "Pin Mux" section of
> `Droplet_firmware_hardware_reference.md` — not restated here. (The table that
> used to sit in this spot said "PA6 = WO0", which is also wrong: per
> `ATtiny202.atdf` PA6 has no TCA0 output at all.)
>
> - **Red (PA0):** PA0 has **no TCA0 waveform output at all** — `LCMP0`/WO0 cannot reach it. Red is physically un-PWM-able by TCA0 on this pin. The glow is rail leakage on the (pull-down-less) gate, not the timer.
> - **White (PA6):** PA6 has **no TCA0 output**; its only timer signal is TCB0
>   WO. `HCMP0` drives WO3, whose pin is PA3 (the IR input). No PORTMUX value
>   puts a TCA0 waveform on PA6. The original map looks copied from a
>   larger-pin tinyAVR.
>
> **Consequence:** Red and White need a different drive strategy (re-assign to PWM-capable pins, software PWM, or TCB) — a firmware/hardware-allocation fix, **out of scope for bring-up; not fixing firmware now.**
>
> **PA0/Red FET, PA6/White FET, and both LED strings are UNTESTED, not cleared** — neither gate ever received a real drive signal, so their health is unknown. Re-test once each pin actually carries a waveform.

**Verification, easiest → most rigorous:**

1. **By eye, via the remote:** send each color code and confirm the right LED(s) light. Pure colors map to single channels — Red `0x16`, Green `0x19`, Blue `0x0D`, White `0x09` — so they're the cleanest single-channel tests. Mixed colors (Orange, Cyan, etc.) confirm simultaneous channels.
2. **Scope each gate pin** for a ~39 kHz PWM square wave (10 MHz / 256). Duty should track brightness. Send **Bright+ `0x07` / Bright− `0x15`** and watch duty step through the 8-level LUT `{16,32,64,96,128,176,216,255}`.
3. **Confirm active-HIGH polarity:** gate HIGH = LED on. At 0 duty the gate should rest LOW and the LED off (`led_apply()` writes 0 to all compares when `led.on` is false).
4. **PA0/Red special case:** since PA0 is UPDI, verify Red works *after* a clean reset into app code. If Red is dead but Green/Blue/White are fine, suspect the UPDI/RESET sharing or the PA0 FET, not the firmware.

> **BRING-UP OBSERVATION (resolved):** during `03_led_walk`, Red showed a constant faint glow with **no brightness change in its own slot**. Resolved: PA0 has no TCA0 output (see finding above), so the PWM never reaches the red gate — the glow is rail leakage, not drive. Red is not testable as a PWM channel on PA0; the red FET/LED remain untested.

Pass criteria: all four channels switch independently, PWM at ~39 kHz, duty tracks the brightness LUT, polarity correct.

---

## Stage 6 — IR receiver (IRM-H638T) & NEC decode

The receiver is **idle-HIGH / active-LOW** on PA3, 38 kHz demodulated. The firmware deliberately does **not** invert PA3 (INVEN=0): TCB0 pulse-width capture measures the HIGH durations, which are the NEC *spaces* — exactly the bits NEC encodes. PA3 → EVSYS async ch0 → TCB0 capture.

**Verification, layered:**

1. **Receiver alive (scope PA3, no MCU dependency):** scope PA3 while pressing remote buttons. Idle should be HIGH (~VDD). On a button press you should see the NEC frame: a 9 ms LOW leader mark, 4.5 ms HIGH leader space, then 32 bit-spaces. If PA3 doesn't wiggle, the receiver/power/decoupling is the problem, not firmware. (IRM-H638T wants a decoupling RC on its supply — confirm it's populated.)
2. **38 kHz carrier match:** the IRM-H638T demodulates 38 kHz. Confirm your remote actually transmits NEC at 38 kHz (most do). A carrier mismatch gives intermittent/no decode even with a healthy receiver.
3. **Decode reaching firmware:** the simplest end-to-end test is functional — press a **color button** and watch the LED change. That exercises capture → EVSYS → TCB0 ISR → `ir_poll()` → `nec_validate()` → `cmd_handle()` in one go.
4. **Timing-window sanity:** the decoder validates `addr == 0x00` and `cmd == ~cmd_inv`. If buttons do nothing but PA3 shows clean frames, the likely culprits are: wrong remote address (must be 0x00), or NEC timing landing outside the `config.h` windows. Those windows assume **TCB at 5 MHz (200 ns/tick)** — if the clock didn't come up at 10 MHz (Stage 3), every IR window is wrong and nothing decodes. This is why Stage 3's clock check matters.
5. **Repeat handling:** hold **Bright+ / Bright−** — only these honor NEC repeat frames (`cmd_handle` ignores repeats for all other codes). Brightness should ramp while held; colors should *not* re-trigger on hold.

Pass criteria: PA3 shows clean idle-HIGH + NEC frames on the scope; color buttons change LEDs; brightness ramps on hold; unknown/!=0x00-address codes are ignored.

---

## Stage 7 — Integration & robustness

1. **ON/OFF rail behavior:** OFF (`0x46`) drives PA7 LOW, killing VREG — confirm the LED rail actually collapses (clean off / sleep). ON (`0x45`) brings it back. This is the intended low-power path.
2. **Effects:** FLASH `0x47`, STROBE `0x44`, FADE `0x40`, SMOOTH `0x43` — confirm each animates; the main loop ticks effects at ~100 Hz (`LOOP_MS = 10`).
3. **Battery / VCC ADC:** firmware reads VDD via internal reference (MUXPOS 0x1D, INTREF 1.1 V, REFSEL=VDD; `VDD = 1023 × 1.1 / ADC_result`). If you expose this (debug pin / future telemetry), sweep VBAT on the bench and confirm the computed VDD tracks the supply. Verify the boost staying alive doesn't corrupt the reading.
4. **Brownout / boost interaction:** at low VBAT, confirm the boost current draw doesn't pull VDD low enough to reset the MCU mid-frame. Watch for reset loops as the battery sags.
5. **Thermal / sustained load:** run all channels at full for a few minutes; check MT3540 and FET temperatures and that VREG holds.

---

## Quick reference — what each subsystem needs to pass

| Subsystem | Fastest verification | Instrument | Independent of firmware? |
|---|---|---|---|
| Power tree | VDD ≈ VBAT, low Iq | DMM | Yes |
| Boost (MT3540) | VREG at FB target, holds under load, clean soft-start | DMM + scope | Yes (force EN HIGH) |
| MCU/clock | Read signature; GPIO toggle at 10 MHz | UPDI prog + scope | Partly (needs minimal flash) |
| LED channels | Color buttons light right LEDs; ~39 kHz PWM, duty tracks LUT | Eye + scope | No |
| IR receiver | PA3 idle-HIGH + NEC frame on press | Scope | Yes (receiver), No (decode) |
| IR decode | Color button changes LED; bright ramps on hold | Eye | No |
| ON/OFF rail | VREG collapses on OFF, returns on ON | DMM/scope | No |

---

## Open items to confirm against *your* hardware (don't take from memory)

- **MT3540 FB reference voltage and your divider values** → the exact expected VREG. Pull these from the MT3540 datasheet and your schematic; the firmware doesn't set the voltage, so it can't tell you.
- **IRM-H638T supply decoupling** (recommended RC filter) populated.
- **HV UPDI programmer** confirmed working on PA0 before you rely on it (PA0 = Red gate = UPDI).
- **Remote's actual NEC address (must be 0x00) and carrier (38 kHz)** — verify with a scope or known-good decoder before blaming firmware.
