# Droplet Firmware Plan

**Target:** ATtiny202 · bare-metal avr-gcc · NEC IR-controlled RGBW LED driver  
**References:** DS40002318A (ATtiny202 datasheet), IRM-H638T/TR2 datasheet (Everlight DMO-0000008 Rev3), sbprojects.net NEC protocol

---

## 1. Hardware Constraints Summary

| Resource | Detail |
|---|---|
| Flash | 2 KB |
| SRAM | 128 B — extremely tight |
| Timers | TCA0, TCB0 only |
| Pins | PA0 (R), PA1 (G), PA2 (B), PA3 (IR in), PA6 (W), PA7 (boost EN) |
| IR receiver | IRM-H638T, idle-HIGH, active-LOW, demodulated 38 kHz NEC — PA3 inverted on-chip (`INVEN`) so TCB0 captures marks |
| LED drive | Active-HIGH low-side N-FET; PWM-safe |
| Boost | MT3540 EN on PA7, active-HIGH; must be set HIGH before LEDs can light |

---

## 2. Clock Configuration

**Default on reset:** OSC20M selected (CLKSEL=0x0 in MCLKCTRLA), prescaler enabled at /6 (PDIV=0x1, PEN=1 in MCLKCTRLB, reset value = 0x11). This gives **CLK_PER = 3.333 MHz**.

**Decision (revised during implementation): run CLK_PER at 10 MHz** (set prescaler to /2, not off).

> **Why not 20 MHz.** TCB0's only clock options are `CLKDIV1`, `CLKDIV2`, and `CLKTCA` (avr-libc `TCB_CLKSEL_enum` — there is **no DIV8**, contrary to the earlier draft of §3). At 20 MHz even TCB DIV2 (10 MHz) gives a 9 ms leader = 90,000 ticks, which **overflows the 16-bit counter**. Dropping CLK_PER to 10 MHz and clocking TCB at DIV2 = 5 MHz (200 ns/tick) puts the 9 ms leader at 45,000 ticks — under 65,535 — so **no overflow handling is needed anywhere**. PWM stays at ~39 kHz (10 MHz / 256), still far above visible flicker.

```c
// Set main-clock prescaler to /2 -> CLK_PER = 10 MHz (CCP-protected write)
_PROTECTED_WRITE(CLKCTRL.MCLKCTRLB, CLKCTRL_PDIV_2X_gc | CLKCTRL_PEN_bm);
```

At CLK_PER = 10 MHz, TCB DIV2 = 5 MHz, one tick = 200 ns. NEC bit space (562.5 µs) = 2,812 ticks; 9 ms leader = 45,000 ticks — all within 16-bit range.

---

## 3. Timer Allocation

### TCA0 — PWM (Split Mode)

TCA0 in **Split mode** (SPLITM=1) splits the 16-bit timer into two independent 8-bit timers:
- **Low byte:** WO1 → PA1 (G), WO2 → PA2 (B) — the only TCA0-drivable channels.
- **High byte:** nothing usable.

> ⛔ This section once claimed WO0 → PA0 (R) and WO3 → PA6 (W) as "confirmed".
> Both were wrong and the error reached `config.h`, `led.c` and the hardware
> reference before bring-up caught it. **PA0 and PA6 have no TCA0 waveform
> output at all**, so Red and White are on/off only on this package.
>
> The authoritative TCA0 pad map lives in ONE place — the "Pin Mux" section of
> [`Droplet_firmware_hardware_reference.md`](Droplet_firmware_hardware_reference.md).
> Do not restate it here; that duplication is what let the wrong map survive.

**PWM setup:**
- LPER = HPER = 255 (8-bit, TOP=255)
- CLKSEL = DIV1 (fTCA = 20 MHz → fPWM = 20 MHz / 256 = **~78 kHz**) — well above visible flicker
- Enable outputs: LCMP0EN, LCMP1EN, LCMP2EN, HCMP0EN in TCA0.CTRLB
- Duty cycle registers: LCMP0 (R), LCMP1 (G), LCMP2 (B), HCMP0 (W)

### TCB0 — NEC IR Decoder (Input Capture Pulse-Width Measurement Mode)

TCB0 in **Input Capture Pulse-Width Measurement mode** (CNTMODE=0x4):
- **Restarts the counter on a positive (rising) edge and captures on the next falling edge → measures the HIGH pulse width** (DS40002318A §21.3.3.1.5, p.228). The timer auto-alternates rising/falling edge detection; minimum edge separation is 2 clock cycles.
- The CAPT interrupt fires on each capture; the CAPT flag is auto-cleared after the **low byte** of CCMP is read, so the ISR must read CCMP (low byte first) every capture.
- Wire PA3 to TCB0 via the Event System (concrete values in §3.1 below).

> **Polarity — corrected twice; final answer: do NOT invert, decode on spaces.**
> This capture mode *always* measures the HIGH-level duration (restart on rising edge, capture on next falling edge). The EDGE bit does **not** reverse this in capture mode — it only sets the trigger edge for *Single-Shot* mode (§21.3.3.1.7). So the question is simply: do we want the HIGH durations to be the NEC marks or the NEC spaces?
>
> **NEC is space-encoded.** Every mark is the same width (9 ms leader, then all bit marks ≈ 562.5 µs); the bit value lives entirely in the *space* that follows (562.5 µs = '0', 1687.5 µs = '1'). Measuring marks therefore yields **no bit information** — a dead end. We must measure the **spaces**.
>
> On the IRM-H638T (idle-HIGH / active-LOW), the spaces are exactly the HIGH intervals. So leaving PA3 **non-inverted (INVEN=0)** makes the captured HIGH duration equal to the space width — precisely the data the decoder needs. **No inversion, no external inverter.** (This reverses the earlier "invert via INVEN" decision, which was based on wanting to capture marks before realizing marks carry no data.)
>
> The 9 ms leader *mark* is LOW and is simply not captured as a HIGH pulse — we don't need it. Frame start is detected by the unique 4.5 ms leader **space** (22,500 ticks), which is unambiguous against the longest data space ('1' = 8,438) and the repeat space (11,250). See `ir.c`.

**Timing at 20 MHz (CLK_PER, TCB prescaler DIV1):**

| NEC Symbol | Duration | Ticks @ 20 MHz |
|---|---|---|
| Leader mark (LOW) | 9 ms | 180,000 — **overflows 16-bit!** |
| Leader space (HIGH) | 4.5 ms | 90,000 — **overflows 16-bit!** |
| Bit mark (LOW) | 562.5 µs | 11,250 |
| '0' space (HIGH) | 562.5 µs | 11,250 |
| '1' space (HIGH) | 1,687.5 µs | 33,750 |
| Repeat space (HIGH) | 2,250 µs | 45,000 |

*(Tick counts above are at DIV1 to show the leader overflow. **Actual decode runs at DIV8** — divide these by 8: e.g. repeat space = 5,625 ticks, leader = 22,500 ticks. See the chosen-approach thresholds below.)*

**Leader overflow solution:** Use TCB0 with DIV2 prescaler (CLK_PER/2 = 10 MHz, 100 ns/tick):
- Leader mark = 90,000 ticks — still overflows. Use **DIV8** (2.5 MHz, 400 ns/tick):
  - Leader = 22,500 ticks ✓, '1' space = 4,219 ticks ✓, '0' space = 1,406 ticks ✓
- Or: use overflow flag to detect leader (any pulse > ~40,000 ticks @ DIV2 = leader), then switch modes.

**Chosen approach:** TCB0 with **DIV8** (2.5 MHz, 400 ns/tick). Leader fits in 16 bits (22,500 ticks), no overflow handling needed. Bit decode thresholds:
- `< 500 ticks` → noise/ignore
- `~1,406 ticks` (±50%, i.e. 703–2,109) → '0' space
- `~4,219 ticks` (±50%, i.e. 2,109–6,328) → '1' space
- `~5,625 ticks` → repeat-frame leader space (2.25 ms) → emit repeat
- `~11,250 ticks` → leader space (4.5 ms) → new 32-bit frame follows
- `~22,500 ticks` → leader mark (9 ms)

DIV8 was the obvious choice: all NEC pulses fit comfortably in 16 bits, thresholds have huge margins (1,400+ ticks on the shortest pulse), and the ISR needs no overflow special-casing.

### 3.1 — Event System wiring (concrete register values)

PA3 must reach TCB0 as an event. On the ATtiny202 (tinyAVR 0-series) the Event System uses the `ASYNCCHn` / `ASYNCUSERn` register scheme (DS40002318A §14, p.116–124).

| Register | Value | Meaning |
|---|---|---|
| `PORTA.PIN3CTRL` | INVEN **not** set (0) | PA3 *not* inverted — HIGH = NEC space = the data we capture (see §3) |
| `EVSYS.ASYNCCH0` | `0x0D` (`EVSYS_ASYNCCH0_PORTA_PIN3_gc`) | Async channel 0 source = PORTA pin 3 (§14.5 channel-input table: PORTA3 = 0x0D) |
| `EVSYS.ASYNCUSER0` | `0x03` (`EVSYS_ASYNCUSER0_ASYNCCH0_gc`) | ASYNCUSER0 *is* the TCB0-capture event user (reg offset 0x12); select async channel 0 as its input. **Value is 0x03, not 0x01** — verified against avr-libc `EVSYS_ASYNCUSER0_enum` (ASYNCCH0 = 0x03). |

```c
// PA3 left non-inverted on purpose (HIGH = space). No PIN3CTRL write needed for polarity.
EVSYS.ASYNCCH0   = EVSYS_ASYNCCH0_PORTA_PIN3_gc;   // 0x0D: channel 0 source = PA3
EVSYS.ASYNCUSER0 = EVSYS_ASYNCUSER0_ASYNCCH0_gc;   // 0x03: TCB0 capture user <- async channel 0
```

> The `*_gc` tokens above were verified against the official avr-libc `iotn202.h` (`EVSYS_ASYNCCH0_enum`, `EVSYS_ASYNCUSER0_enum`). Note `ASYNCUSER0_ASYNCCH0_gc = 0x03` (the enum reserves 0x01 for SYNCCH0).

---

## 4. Module Breakdown

```
main.c
├── hw_init()          — clock, boost enable, pin directions, TCA0, TCB0, EVSYS
├── ir.[ch]            — NEC state machine, ISR, decoded command output
├── led.[ch]           — RGBW state: color, brightness, effects tick
├── effects.[ch]       — flash, strobe, fade, smooth (timer-driven, called from main loop)
└── adc.[ch]           — VCC measurement (battery monitor, optional/stretch goal)
```

### 4.1 `hw_init()`

1. Disable prescaler → 20 MHz
2. Set PA7 HIGH (boost enable), then `_delay_ms(1)` — MT3540 soft-start takes ≤0.2 ms; 1 ms gives 5× margin before any LED PWM is asserted
3. Set PA0/1/2/6 as outputs (TCA0 will override, but DIR must be set)
4. Set PA3 as input; leave `INVEN=0` (non-inverted — HIGH = NEC space, see §3/§3.1). Do **not** disable the digital input buffer on PA3, since async event sensing on this pin needs the input path.
5. Configure EVSYS (see §3.1): `EVSYS.ASYNCCH0 = 0x0D` (PA3) → `EVSYS.ASYNCUSER0 = 0x03` (async channel 0, TCB0 capture user)
6. Configure TCB0: Input Capture Pulse-Width (CNTMODE=0x4), **DIV2** prescaler (CLK_PER/2 = 5 MHz @ CLK_PER 10 MHz — TCB has no DIV8; see §2/§3), CAPTEI=1, CAPT interrupt enabled
7. Configure TCA0: Split mode, DIV1, LPER=HPER=255, all compare outputs enabled
8. sei()

### 4.2 `ir.c` — NEC Decoder State Machine

With PA3 inverted (§3.1), TCB0 captures the **HIGH** duration of each pulse. After a leader mark we therefore alternately receive mark and space durations; the decoder keys bit values off the space widths (NEC is space-encoded), exactly matching the §3 threshold table.

States:
```
IDLE
 └─ leader mark (~9 ms, ~22,500 ticks)  ─►  LEADER
       ├─ leader space ~4.5 ms (~11,250 ticks)  ─►  DATA (collect 32 bits)  ─►  DONE
       └─ leader space ~2.25 ms (~5,625 ticks)  ─►  REPEAT  ─►  emit "repeat of last cmd"
DATA  ─ on each bit: space ~1,406 ticks = '0', ~4,219 ticks = '1'; 32 bits ─► DONE
any state ─ timeout / out-of-range pulse ─► IDLE
```

The **leader space width is what disambiguates a fresh frame from a repeat**: 4.5 ms → new 32-bit frame follows; 2.25 ms → repeat frame (no data bits, just the stop burst). This is why a dedicated `REPEAT` branch is required — Bright +/- rely on it while the button is held.

ISR (`TCB0_CAPT_vect`):
- Read CCMP low byte then high byte (low-byte read auto-clears the CAPT flag)
- Feed pulse width to the state machine
- On DONE (full frame): validate `addr==0x00`, validate `cmd == (uint8_t)~cmd_inv`, post command + a "fresh" flag to volatile `ir_cmd`
- On REPEAT: re-post the **last validated** command with a "repeat" flag set (main loop decides whether the command is repeat-eligible — only Bright ± act on repeats; color/effect/ON/OFF ignore them)

> Add a coarse inter-frame timeout (e.g. main-loop watchdog on a free-running counter, or treat any captured pulse longer than the 9 ms leader as a resync) so a glitch mid-frame returns the state machine to IDLE rather than wedging it.

### 4.3 `led.c` — RGBW State

```c
// Default power-on state — easy to update in one place
#define BOOT_R    0
#define BOOT_G    0
#define BOOT_B    0
#define BOOT_W    128   // 50% white
#define BOOT_ON   true

typedef struct {
    uint8_t r, g, b, w;   // Raw PWM duty, full 0–255 range — NOT pre-scaled
    bool    on;
} led_state_t;
```

`led_apply()` writes `r/g/b/w` directly to TCA0.LCMP0/1/2 and TCA0.HCMP0. **No brightness scaling happens here** — `led.c` has no knowledge of brightness steps. Full 8-bit PWM granularity is always available for effects or future smooth animation.

Brightness scaling lives exclusively in the IR command handler (`main.c` or `ir_cmd.c`): when the IR layer adjusts brightness it pre-scales the color values before calling `led_apply()`. The 8-step brightness LUT (8 bytes in Flash) is owned by that layer, not by `led.c`.

Color table: 14 colors × 4 bytes (R,G,B,W) = 56 bytes in Flash as `const uint8_t color_table[][4] PROGMEM`. The IR command handler reads from this table and writes scaled values into `led_state_t`.

**Power-on:** boot with `BOOT_*` defaults (white @ 50%). No EEPROM read on startup — no previous state saved.

### 4.4 `effects.c` — Dynamic Effects

All effects driven by a software tick counter incremented in the main loop (not timer ISR, to save stack). Effects modify `led_state_t` each tick.

| Command | Behavior |
|---|---|
| FLASH | Rapid toggle on/off (~10 Hz) |
| STROBE | Fast flash (~20 Hz) |
| FADE | Fade brightness 0→max→0 cyclically |
| SMOOTH | Cycle through hue, HSV→RGB conversion |

SMOOTH uses a hardcoded waypoint table + linear interpolation — no HSV math needed:

```c
// 6 perceptual waypoints in Flash (~18 bytes)
static const uint8_t smooth_pts[][3] PROGMEM = {
    {255,   0,   0},  // red
    {255, 128,   0},  // orange
    {  0, 255,   0},  // green
    {  0, 255, 255},  // cyan
    {  0,   0, 255},  // blue
    {255,   0, 128},  // magenta
};

// Per tick: out = a + (((int16_t)(b - a) * t) >> 8),  t = 0..255 within segment
// 3 multiplies/tick, uses AVR hardware multiplier, no division or trig
```

Waypoints are easy to tune. Interpolation code is ~30–40 bytes Flash. W channel is held at 0 during SMOOTH.

### 4.5 `adc.c` — VCC / Battery Monitor (stretch goal)

The ATtiny202 ADC can measure the internal voltage reference (INTREF) against VDD as the ADC reference:
- Set ADC REFSEL = VDD (CTRLC bit), MUXPOS = 0x1D (INTREF)
- VREF peripheral set to 1.1V reference
- Result = 1023 × 1.1V / VDD → VDD = 1023 × 1.1 / result

Use to detect low battery and reduce brightness or blink warning. **Defer to v2** unless SRAM/Flash budget allows.

---

## 5. Memory Budget — Measured

Actual `avr-size` result for the built firmware (avr-gcc 14.3.0, `-Os -flto -mrelax`):

| | Flash (Program) | SRAM (Data) |
|---|---|---|
| **Used** | **1898 B** | **33 B** |
| Available | 2048 B (2 KB) | 128 B |
| Free | 150 B (7.3%) | 95 B |

The early ~874 B estimate was low — real codegen for the full feature set (21 commands, 4 effects, brightness scaling, color table) plus avr-libc/runtime overhead lands near the flash ceiling. SRAM is comfortable.

**Optimizations applied to fit:**
- Minimal TCB0 ISR: the capture handler only classifies the pulse and accumulates raw bits **byte-wise** (no 32-bit math); NEC validation moved to `ir_poll()` in main context. Cut the ISR from 556 B → 272 B.
- `scale8()` uses `(ch * (f+1)) >> 8` so full brightness reaches 255 with no divide.
- SMOOTH segment length set to **64** (power of two) so segment indexing is shift/mask, eliminating the `__udivmodhi4` 16-bit divide helper.
- Link with `-mrelax` (call/jmp → rcall/rjmp where in range).

> **150 B free is enough to ship and tune colors, but not generous.** Adding EEPROM state-save, the §4.5 battery monitor, or more effects will overflow 2 KB. The clean escape is the **ATtiny402** — pin-compatible, same peripherals, 4 KB Flash / 256 B SRAM. Price it against the ATtiny202 in the JLCPCB/LCSC library before any BOM change.

---

## 6. PA6/WO3 Pin Mux — RESOLVED 2026-12-09: the answer was "neither"

The premise was false. PA6 carries no TCA0 output and neither does PA0, so
`TCA0.SPLIT.LCMP0` (Red) and `HCMP0` (White) reach no pin. The scope agreed
during bring-up: PA6 read flat, Red showed only rail leakage.

Authoritative pad map: see
[`Droplet_firmware_hardware_reference.md`](Droplet_firmware_hardware_reference.md).
Bring-up evidence: Stage 5 in
[`Droplet_bringup_plan.md`](Droplet_bringup_plan.md).

---

Build and flash procedure, make targets and ipecmd flags are documented in ONE
place: [`firmware/README.md`](firmware/README.md). They are deliberately not
restated here.

**PA0 = UPDI + Red gate — ⛔ THIS WAS WRONG AND IT COST A BOARD.**

This section used to say recovery was "always possible" with HV-UPDI and that
there was "no permanent lockout". That was an untested assumption, and acting on
it on 2026-12-09 made one board unreflashable.

What is actually true. `src/fuses.c` sets `RSTPINCFG = GPIO` so PA0 can drive
the Red gate; from then on UPDI entry needs a 12 V pulse that must land **within
8.8 ms of power-on reset** (100 us..1 ms wide). No PICkit mode syncs its pulse
to POR: `-ORH` pulses an already-running device, and `-ORU` reacts to a VDD edge
over USB, which is orders of magnitude too slow. Measured — `-ORH`, `-ORH` with
`-ORS0.1`, and `-ORU` with the power cycle *detected* all fail. The MPLAB GUI
offers the same two modes, so it is not a way around this either.

So there is **no recovery path on a chip whose application has taken PA0**,
short of a dedicated HV unbricker that owns target power, or replacing the part.

The mitigation is to stop the deadline mattering: firmware leaves PA0 high-Z for
`PA0_RELEASE_MS` (10 s) after reset — `src/updi_window.h`, released by
`hw_release_pa0()` from the main loop, and closed early by the first IR command
so it costs nothing in normal use. Verified 2026-12-10: with the hold-off,
`make flash` programs *and* its verify pass reconnects on a chip with the fuse
set and firmware running.

`src/fuses.c` carries a compile-time `#error` if `PA0_RELEASE_MS` is missing or
below `PA0_RELEASE_MS_MIN`, so a build cannot quietly program the fuse while
giving up its own way back. That is a loud failure, not a guarantee — anyone
editing the source can remove it.

---

## 8. Bring-Up Checklist

Firmware is written and builds (§5). All modules are host-tested for logic
(NEC decode of all 21 codes, repeat frames, checksum/address rejection, effects
math). What remains is on-hardware verification — work it in this order:

0. **Tool check:** `make ping` (battery out, PICkit powering at ~3.3 V) → must read the ATtiny202 signature before anything else.
1. **Clock + boost:** flash, confirm CLK_PER ≈ 10 MHz (scope a PWM edge), PA7 HIGH, LED rail up. Temporarily hold a single channel on to confirm one color lights.
2. **TCA0 PWM:** verify all 4 channels (R/G/B on PA0/1/2, W on PA6) respond to duty changes; **confirm the W waveform on PA6** (the WO3 mux assumption, §6) before trusting it.
3. **TCB0 + EVSYS:** point the remote at the receiver; confirm captured pulse widths match the §3 table (logic analyzer, or temporary debug output on a spare pin). Confirms the no-INVEN / decode-on-spaces design.
4. **NEC decode:** verify all 21 codes map to the right actions.
5. **Colors:** check each color command; **tune `color_table` RGB mixes against the real LEDs** (current values are reasonable defaults, not measured).
6. **Effects:** FLASH, STROBE, FADE, SMOOTH visually correct.
7. **Brightness ±:** verify repeat-frame handling (hold button → steps through 8 levels).
8. **ON/OFF:** OFF drives PA7 LOW (LED rail off, MCU alive); ON restores.

---

## 9. Open Questions

- [!] **"PA6=WO3 default PORTMUX routing confirmed" — WAS WRONG.** PA6 has no
  TCA0 output; WO0 is on PA3/PA7 and WO3 on PA3 (`ATtiny202.atdf`). The original
  entry was marked confirmed with a datasheet citation and was never verified
  against the device pack or a scope. Red and White are not TCA0-drivable on this
  package. See §6.

- [x] **TCB0 prescaler: DIV8** — See §3 above.

- [x] **TCB0 capture polarity / IR inversion** — Pulse-Width Measurement mode times **HIGH** pulses only; the EDGE bit does *not* reverse this (it applies to Single-Shot mode). IRM-H638T marks are LOW, so PA3 is inverted on-chip via `PORTA.PIN3CTRL` `INVEN=1`, which events/interrupts also see. No external inverter. (Sources: DS40002318A §21.3.3.1.5 p.228, §16.3.2.2 p.133.) Decision per project owner: invert via the chip rather than add parts.

- [x] **EVSYS register scheme** — ATtiny202 is tinyAVR 0-series and uses `ASYNCCHn`/`ASYNCUSERn` (not the 1-series `CHANNELn`/`USERn`). `ASYNCCH0=0x0D` selects PA3; `ASYNCUSER0` is the TCB0-capture user. Plan's original naming was correct. (Source: DS40002318A §14, p.116–124.)

- [x] **NEC frame format** — Standard NEC assumed (addr 0x00, 8-bit cmd, addr+~addr+cmd+~cmd); confirmed via Flipper Zero showing standard NEC. Full validation (`addr==0x00` and `cmd==~cmd_inv`). If a future remote uses extended NEC, loosen to `cmd==~cmd_inv` only — low-effort change.

- [x] **Repeat frames** — Decoder has an explicit `REPEAT` state keyed off the 2.25 ms leader space (vs 4.5 ms for a data frame). Only Bright ± act on repeats. See §4.2.

- [!] **"HV-capable programmer, so no reprogramming lockout" — WAS WRONG, and
  cost a board.** HV activation must land within 8.8 ms of POR and no PICkit mode
  can do that, so a chip whose application drives PA0 is unrecoverable in
  practice. Mitigated by the 10 s PA0 hold-off (`src/updi_window.h`), not by the
  programmer. An owner-supplied assurance is not verification.

- [x] Brightness steps: 8 levels, owned by IR command layer only — `led.c` always works in raw 0–255
- [x] Power-on behavior: white @ 50% (`BOOT_W = 128`), defined as named constants in `led.h`
- [x] EEPROM save: not needed for v1 (fixed boot state)
- [x] MT3540 boost settling time: ≤0.2 ms per datasheet. Use `_delay_ms(1)` after PA7 HIGH in `hw_init()` before enabling TCA0 PWM outputs.

---

*Sources: ATtiny202 DS40002318A (Microchip, 2021); IRM-H638T/TR2 DMO-0000008 Rev3 (Everlight, Jan 2025); NEC protocol timing via sbprojects.net*
