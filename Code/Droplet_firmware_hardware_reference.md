# Droplet — firmware hardware spec

MCU: ATtiny202, bare-metal avr-gcc. 2 KB Flash / 128 B SRAM (small — NEC-only decoder). Timers: TCA0 + TCB0 only (not 1-series; no TCD/AC/2nd TCB).

Pins (PORTA):
- PA0 = red gate (also UPDI/RESET). **Not a GPIO out of the box:** `FUSE.SYSCFG0`
  `RSTPINCFG` ships as `UPDI` (0x1), and in UPDI mode the pad ignores `PORTA`
  entirely — the red gate cannot be switched and, with no pull-down on Q1, sits
  high (red permanently lit). `firmware/src/fuses.c` sets `RSTPINCFG = GPIO`
  (`SYSCFG0 = 0xF2`) to fix this. From then on the chip is only reflashable
  because firmware holds PA0 high-Z for `PA0_RELEASE_MS` at boot — **`-ORH` HV
  does NOT get you back in**, see "Flashing" in `firmware/README.md` (the single
  source of truth for programming).
- PA1 = green gate
- PA2 = blue gate
- PA3 = IR input
- PA6 = white gate
- PA7 = boost enable (MT3540 EN, **active-HIGH**: HIGH = on, LOW = off). High-Z at reset → firmware must set PA7 output-HIGH before any LED can light. The boost output (`VREG`) feeds the LED common anode; PA0/1/2/6 switch each color low-side. Output voltage is fixed in hardware (FB divider); firmware controls boost on/off only, brightness via PWM on the channel pins.

Power tree: VBAT → ATtiny VDD directly (MCU survives boost-off). VBAT → MT3540, gated by PA7 → VREG → LED anodes. So **PA7 LOW = clean OFF/sleep** (kills LED rail, MCU stays alive).
Battery voltage: read internally via ADC against VDD (VCC measurement) — no external pin/divider.

LED channels: low-side N-MOSFET, **active-HIGH** (gate HIGH = on); pins drive gates, PWM-safe.
IR (IRM-H638T): **idle-HIGH, active-LOW** on PA3; 38 kHz demodulated; NEC.

IR codes — NEC, addr 0x00, 8-bit command. Repeat frames sent on hold (brightness ±).
Captured from the physical remote (originally `Code/IR codes.md`, removed in
favour of this table after both were confirmed identical for all 21 buttons).
All command values below are **hex (0x)**, not decimal.

| Button | Cmd |
|---|---|
| ON | 0x45 |
| OFF | 0x46 |
| FLASH | 0x47 |
| STROBE | 0x44 |
| FADE | 0x40 |
| SMOOTH | 0x43 |
| Bright + | 0x07 |
| Bright − | 0x15 |
| White | 0x09 |
| Red | 0x16 |
| Orange | 0x0C |
| Cream | 0x08 |
| Yellow | 0x42 |
| Green | 0x19 |
| Grass | 0x18 |
| Sky | 0x1C |
| Cyan | 0x52 |
| Blue | 0x0D |
| Aqua | 0x5E |
| Purple | 0x5A |
| Pink | 0x4A |

### What Bright +/- does, per effect

The brightness buttons are context-sensitive (`bright_changed()` in `cmd.c`):

| Active effect | Bright +/- adjusts | Range |
|---|---|---|
| none (static colour) | intensity, via the 8-step `bright_lut` | 16..255 scale |
| FADE | **ramp speed** | 20.4 s .. 1.9 s round trip |
| SMOOTH | **hue-loop speed** | 102 s .. 9.3 s per loop (10 waypoints) |
| FLASH / STROBE | nothing | fixed ~10 Hz / ~20 Hz |

SMOOTH's loop length scales with the waypoint count (each gets equal dwell), so
adding hues lengthens it: 6 waypoints was 61 s at the slow end, 10 is 102 s.

FADE and SMOOTH share one speed variable (`fx_step`) and one tick prescaler
(`FX_DIV`), since only one effect runs at a time — which is why adding SMOOTH
speed control cost zero flash. FADE's peak intensity is whatever brightness was
set when it was entered; SMOOTH always runs its hues at full scale.

---

## Datasheet Notes (DS40002318A, added from firmware planning)

### Clock (§10, p.75)
- Reset default: OSC20M selected, prescaler enabled at /6 → **CLK_PER = 3.333 MHz**
- MCLKCTRLB reset value = 0x11 (PEN=1, PDIV=0x1 = DIV6)
- To run at full 20 MHz: `_PROTECTED_WRITE(CLKCTRL.MCLKCTRLB, 0x00)` (CCP-protected)

### TCA0 Split Mode (§20.6–20.7, p.207)
- Split mode: two independent 8-bit PWM counters sharing one prescaler
- Low-byte outputs: WO0, WO1, WO2 (enabled via LCMP0EN/1EN/2EN in CTRLB)
- High-byte outputs: WO3, WO4, WO5 (enabled via HCMP0EN/1EN/2EN in CTRLB)
- Duty registers: LCMP0/1/2 (low), HCMP0/1/2 (high); period: LPER/HPER

### Pin Mux — 8-pin SOIC (§5.1, p.17, Table 5-2)

⛔ **Corrected.** The list previously here (PA0 = WO0, PA6 = WO3) was wrong — it
was copied from a larger-pin tinyAVR. The actual TCA0 waveform outputs on this
package, per `ATtiny202.atdf`, are:

| TCA0 output | Pad(s) |
|---|---|
| WO0 | PA3 (default) or PA7 (alt, `PORTMUX.CTRLC.TCA00`) |
| WO1 | PA1 |
| WO2 | PA2 |
| WO3 | PA3 |

- PA1 → **WO1** (low-byte compare 1) = Green ✓ real PWM
- PA2 → **WO2** (low-byte compare 2) = Blue ✓ real PWM
- PA0 (Red) → **no TCA0 output at all.** PA0's only functions are AIN0,
  CCL LUT0_IN0, IOPORT, RESET, SPI0 SS, UPDI and USART0 XDIR.
- PA6 (White) → **no TCA0 output.** Its only timer signal is TCB0 WO.
- Consequence: **Red and White are un-PWM-able by TCA0 on this part.** They are
  on/off GPIO until a software-PWM (or TCB0/CCL) drive is added. No PORTMUX
  write can change this. See the Stage 5 finding in `Droplet_bringup_plan.md`.

### TCB0 Input Capture (§21.3.3, p.228)
- Mode 0x4 = Input Capture Pulse-Width Measurement: restarts on rising edge, captures on falling edge
- Requires event system input (CAPTEI=1 in EVCTRL); CAPT flag auto-cleared on CCMP low-byte read
- 16-bit capture register; CAPT interrupt available

### ADC VCC Measurement (§29, p.376)
- MUXPOS = 0x1D → measures internal INTREF (from VREF peripheral)
- Set VREF to 1.1V; set ADC REFSEL = VDD
- Formula: VDD = (1023 × 1.1V) / ADC_result
- Start conversion: write STCONV=1 in ADCn.COMMAND; poll RESRDY in INTFLAGS
