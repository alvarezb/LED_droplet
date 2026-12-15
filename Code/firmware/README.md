# Droplet Firmware

NEC IR-controlled RGBW LED pendant firmware for the **Microchip ATtiny202**
(tinyAVR 0-series), bare-metal avr-gcc.

A 38 kHz IR receiver (IRM-H638T) decodes a standard NEC remote to drive four
PWM LED channels (R/G/B/W) through a boost-gated rail, with color presets,
brightness steps, and dynamic effects (flash, strobe, fade, smooth).

See [`../firmware_plan.md`](../firmware_plan.md) for the full hardware/firmware
design rationale.

---

## What you need to install

These are **not** bundled with this repo and must be installed manually. macOS
instructions (Apple Silicon / Homebrew); adjust paths for Intel Macs or Linux.

### 1. Homebrew

If you don't already have it: <https://brew.sh>

### 2. AVR compiler toolchain — `avr-gcc@14` + `avr-binutils`

The ATtiny 0-series needs a **recent** avr-gcc. Older versions (e.g.
`avr-gcc@8`) lack the `attiny202` device files and fail with
`warning "device type not defined"`. GCC 14 bundles avr-libc 2.2.1, which
includes the device headers — no separate device pack required.

```sh
brew tap osx-cross/avr
brew install avr-gcc@14      # GCC 14.3.0 + avr-libc 2.2.1
brew install avr-binutils    # provides avr-objcopy / avr-size
```

`avr-gcc@14` is **keg-only** (deliberately not added to `$PATH`). The Makefile
locates it automatically via `brew --prefix avr-gcc@14`, so you don't need to
touch your `$PATH`.

#### Backup compiler: Arduino's avr-gcc + the MPLAB device pack

If `avr-gcc@14` isn't installed (or got uninstalled) you don't necessarily need
to install anything. Two pieces already present on a machine with the Arduino
IDE and MPLAB IPE can be combined via the Makefile's existing `TOOLCHAIN_BIN`,
`BINUTILS_BIN` and `DFP` hooks:

- **Compiler + binutils** — Arduino bundles avr-gcc 7.3.0 at
  `~/Library/Arduino15/packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin`
  (it ships `avr-objcopy` / `avr-size` too, so one path covers both vars).
- **Device files** — avr-gcc 7.3.0 is far too old to know `attiny202` on its
  own, but MPLAB IPE installs `ATtiny_DFP`, which supplies them:
  `/Applications/microchip/mplabx/v6.30/packs/Microchip/ATtiny_DFP/3.3.272`
  (check your own version with
  `ls /Applications/microchip/mplabx/*/packs/Microchip/ATtiny_DFP/`).

```sh
AVRBIN="$HOME/Library/Arduino15/packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin"
DFP="/Applications/microchip/mplabx/v6.30/packs/Microchip/ATtiny_DFP/3.3.272"
make TOOLCHAIN_BIN="$AVRBIN" BINUTILS_BIN="$AVRBIN" DFP="$DFP"
```

Verified working on 2026-12-09 (built `bringup/06_color_cycle`, 236 B, no
warnings). Caveats, so prefer `avr-gcc@14` when you can:

- `avr-size` reports `Device: Unknown`, so you lose the percentage-of-flash
  figure and the "expected size" check below won't render.
- GCC 7.3 is 7 major versions behind what the app is normally built with. It
  compiled the single-file bring-up tests fine; the multi-file app build with
  `-flto` is less certain.
- Run `make clean` when switching compilers — `-flto` objects embed
  compiler-version bytecode and won't cross-link.

### 3. Flashing tool — MPLAB IPE (for `ipecmd`)

Required only to program a chip (not to build). The PICkit 5 command-line
programmer `ipecmd.sh` ships **only inside the MPLAB X installer**.

- Download MPLAB X for macOS:
  <https://www.microchip.com/en-us/tools-resources/develop/mplab-x-ide>
- Run the installer. At the **component selection** step you may **deselect the
  IDE** and any compilers — but **keep "MPLAB IPE"**. (IPE runs independently of
  the IDE.)
- On first launch, allow it to install the ATtiny device pack.

**PICkit 5 drivers:** none needed on macOS. It's a USB CMSIS-DAP/HID device and
enumerates with the built-in OS USB stack.

> If you only want to **build** (not flash), you can skip MPLAB IPE entirely.

---

## Building

From this `firmware/` directory:

```sh
make            # compile + link + generate droplet.hex + print size
make clean      # remove the build/ directory
```

Output lands in `build/`:
- `build/droplet.elf` — linked ELF
- `build/droplet.hex` — Intel HEX, the file you flash

Expected size (avr-gcc 14.4.0): **2042 B Flash / 38 B SRAM** of the part's
2048 B / 128 B — i.e. **6 bytes of Flash free**. The Arduino 7.3 fallback
cannot build this at all any more; gcc 14 is now required, not preferred.

> ⚠️ **This firmware is at the 2 KB ceiling.** Any new feature needs space
> found first. Verified alternative: the identical source builds for the
> **ATtiny402** — same SOIC-8 pinout pin-for-pin, same device pack, supported by
> gcc 14 — using 2042 of 4096 bytes, i.e. **2054 free**. That needs `MCU` in
> this Makefile and `-PATtiny402` in the ipecmd flags, and no board change. A successful build ends with an `avr-size` summary.

> If you ever switch avr-gcc versions, run `make clean` first — `-flto` object
> files embed compiler-version bytecode and won't cross-link (you'd see
> `bytecode stream ... generated with GCC compiler older than 10.0`).

---

## Flashing (Microchip PICkit 5)

### Which set of targets do I use?

**This depends on whether the chip has been programmed before**, because PA0 is
shared with UPDI (see [PA0 is shared](#pa0-is-shared-updi--red-led-gate)).

**Use `make flash`.** That is the answer in almost every case:

| Chip state | Command | Works? |
|---|---|---|
| Virgin / never programmed | `make flash` | yes |
| Built with the PA0 hold-off (anything after 2026-12-10) | `make flash` | yes — verified |
| Built WITHOUT the hold-off | — | **nothing works**, see below |

The `*-hv` targets (`ping-hv` / `flash-hv` / `erase-hv`, `-ORU` on battery
power) are kept only to document what was tried. **They are not a recovery
path** — they were measured failing. Do not reach for them expecting a rescue.

### Wiring & power

**There is no UPDI header on this board.** `/PA0` reaches only `U1` pin 6 and
the `R11` pad, so the programmer is clipped directly to an SOIC-8 pin. That clip
is the single most fragile part of the setup, and when it loses contact the
symptom is indistinguishable from a dead chip: `Failed to get Device ID`, total
silence, no matter what flags you pass. **Reseat it before diagnosing anything
else.** It has cost an evening once already.

Connections, per Microchip's UPDI pinout:

| PICkit pin | Signal | Goes to |
|---|---|---|
| 1 | MCLR / RESET | **nothing** |
| 2 | VTG | VBATT — `TP1` or `TP3` |
| 3 | GND | `TP2` |
| 4 | UPDI_DATA | **`U1` pin 6** (PA0) |

`make flash` passes `-W3.3`, so the **PICkit powers the board**. Set the PICkit 5
supply voltage once in the MPLAB IPE GUI (Settings → Power) to ~3.3 V; `-W` then
uses that value. **Disconnect any other supply first** — battery or bench PSU.
The board feeds VBAT → ATtiny VDD *and* VBAT → boost, so the PICkit would be
fighting a second source.

A second supply also breaks programming in a less obvious way: it keeps the
board powered across the `ipecmd` run, so there is no power-on reset and the
`PA0_RELEASE_MS` UPDI window never reopens. Any remote button press closes that
window immediately (see `bright_changed()` / `hw_release_pa0()`), so after
testing with the remote the board **must** lose power before it can be
reflashed. Letting the PICkit own the supply makes that automatic.

### After flashing: power-cycle before judging Red

**Red is meaningless until the board has had a clean power-on reset.** PA0 is
the UPDI pin, so a just-programmed chip can still be carrying UPDI state on it:
the peripheral holds the pad, and the Red gate with it. Red then sits at **full
brightness, ignores brightness steps and ignores OFF**, while Green, Blue and
White behave perfectly — because their pins were never part of the programming
session.

It looks exactly like a shorted `Q1` or a bridge on `/red`. It is not. Pull
power, reapply, and re-check before suspecting hardware. This has now wasted
time twice.

### Commands

```sh
make ping     # read device ID / signature only — do this FIRST
make flash    # erase, program, verify
make erase    # chip erase
```

That is the whole normal workflow, for a virgin chip and for any chip built with
the PA0 hold-off alike. Battery out, PICkit supplying power.

```sh
make tool-reset  # clear stale MPLAB shared state (runs automatically, see below)
```

In `bringup/`, pick the test with `TEST=`: `make TEST=06_color_cycle flash`.

<details>
<summary>The <code>*-hv</code> targets (kept only as a record of what was tried)</summary>

`ping-hv` / `flash-hv` / `erase-hv` drop `-W` and pass `-ORU` power-toggle HV, so
the board must be on its own battery and you must cycle power during a silent
15 s window (ipecmd does not prompt). `-ORU` is refused outright while the tool
supplies VDD: *"User power toggle High-voltage UPDI activation cannot be
performed when the tool is set to supply power to the target."*

**These were measured failing** and are not a recovery path. They exist so
nobody re-runs the same experiment expecting a different answer. See
[PA0 is shared](#pa0-is-shared-updi--red-led-gate).

</details>

### Stale MPLAB state (`tool-reset`)

`ipecmd` leaves stale entries in `~/.mplabcomm` (Chronicle Map shared state used
by the MPLAB JVM watcher). When they go stale the **next** `ipecmd` run silently
no-ops: it initializes libusb, loads the DFP, prints `Operation Succeeded`,
exits **0**, and never connects to the tool or touches the target. On MPLAB
v6.30 + PICkit 5 this hit roughly every other invocation.

Symptom to recognize: output stops after `DFP Version Used : ...` with no
`Connecting to MPLAB PICkit 5` line. **Unplugging the programmer does not fix
it** — only clearing the state does.

`flash`, `ping` and `erase` therefore all depend on `tool-reset`, which removes
`jvm-pulse.dat`, `live-jvms.dat` and `tool-reservations.dat`. MPLAB deletes
these same files itself as housekeeping and recreates them on demand, so this is
safe. You should not need to run it by hand.

**Recommended first contact:** with the PICkit connected, run `make ping-hv`
with the battery in (or `make ping` on a virgin chip with the PICkit powering
it). If it returns the ATtiny202 signature, your wiring, tool and UPDI are good
— then the matching `flash-hv` / `flash`.

### PA0 is shared (UPDI + Red LED gate)

PA0 is both the UPDI pin and the Red LED gate. Which one owns the pad is set by
`FUSE.SYSCFG0`'s `RSTPINCFG` field, **not** by firmware:

| `RSTPINCFG` | PA0 function |
|---|---|
| `0x0` | GPIO |
| `0x1` | UPDI — **factory default** (`SYSCFG0 = 0xF6`) |
| `0x2` | RESET |

At the factory default the UPDI peripheral owns the pad and `PORTA` writes to
bit 0 never reach the pin, so **the Red channel cannot be switched at all** —
and because Q1 has no gate pull-down, the gate sits high and Red stays lit.
`src/fuses.c` therefore programs `SYSCFG0 = 0xF2` (`RSTPINCFG = GPIO`).

**Once the fuse is set, no PICkit HV mode can get back in.**
With `RSTPINCFG = GPIO` ordinary UPDI entry stops working, and the programmer
must apply a 12 V activation pulse. The mode matters, measured on hardware
2026-12-09:

**The constraint is a hard 8.8 ms deadline, not a missing flag.** Per the
k-takata UPDI-unbricker design notes for these parts: *"Apply a 12 V pulse to
the UPDI pin within 8.8 ms after power-on reset (POR), with a width of 100 us
to 1 ms,"* and *"if the pulse is not applied within the required time after POR,
the pin function may interfere with the intended operation."* The datasheet
agrees that the pulse follows POR release and overrides `RSTPINCFG`.

Neither PICkit mode can meet that deadline on a chip whose application has
taken PA0:

| Mode | What it does | Why it fails |
|---|---|---|
| `-ORH` simple pulse | pulses an already-running device | pulse lands far outside the 8.8 ms window; the driven pad wins the conflict |
| `-ORU` power toggle | waits for a VDD edge, then pulses | USB -> PICkit -> script-engine latency is orders of magnitude over 8.8 ms |

Measured 2026-12-09 on a healthy board running the old build (which claimed PA0
~65 ms after POR): `-ORH` fails, `-ORH` + `-ORS0.1` fails, `-ORU` fails with the
power cycle *detected* (`EnterProgModeHvUpt` returned in 10.2 s of its 15 s
window). The MPLAB GUI exposes these same two modes, so it is not a way around
this. Dedicated unbrickers succeed only because they own target power and fire
the pulse within 8.8 ms of the POR they themselves caused.

### The fix: don't let the deadline matter  — VERIFIED 2026-12-10

`src/config.h` defines `PA0_RELEASE_TICKS` (3 s). `hw_init()` deliberately does
**not** claim PA0; the main loop calls `hw_release_pa0()` once, 3 s after boot.
That turns an 8.8 ms window into a 3 second one, so ordinary `make flash`
(`-ORH`, tool-powered) gets in comfortably. The other three channels and the IR
receiver are live from the first tick, so the only cost is that Red cannot light
for the first 3 s — and its gate floats meanwhile (no pull-down on Q1), giving
the faint leakage glow the bring-up plan already documents.

The same 10 s hold-off is in `bringup/03_led_walk.c`, `05_red_white_toggle.c`
and `06_color_cycle.c`.

**Confirmed on hardware 2026-12-10.** On a fresh board, `make flash` programmed
flash + configuration memory and then its `-Y` verify pass **reconnected
successfully** ("Target device ATtiny202 found ... Verification successful"),
where the same command on a pre-hold-off chip died with `IPE:Verify Failed` /
`Error 7`. An independent `make ping` afterwards also answered, with the fuse
set and firmware running. The chip stays reprogrammable indefinitely.

> **A chip flashed with a build that lacks the hold-off cannot be recovered by
> any PICkit mode.** It still runs fine; it is just effectively one-shot. To
> reflash one you need a dedicated HV-UPDI unbricker that controls target power
> (k-takata's open design, or an off-the-shelf ATtiny UPDI fuse-repair
> programmer). Otherwise, replace the chip.

### If UPDI cannot be recovered

The fuse is what makes the Red channel work, so it is not simply a mistake to
undo — but it does cost easy reprogrammability on this board revision, because
PA0 has no UPDI header of its own (`/PA0` reaches only `U1` pin 6 and `R11`).
If reflashing matters more than Red on a given unit, the alternative is a board
change: keep `RSTPINCFG = UPDI` and move the Red gate to a free pin.

> **Expect `make flash` to exit non-zero on the flash that first writes the
> fuse.** Programming and the fuse write succeed, then the `-Y` verify pass
> cannot reconnect, giving `IPE:Verify Failed` and `Error 7`. That is the fuse
> taking effect, not a failed flash — look for `configuration memory` in the
> programmed-areas list and `Program Succeeded` above the error.

> Microchip advises disconnecting components from the UPDI pin during the 12 V
> pulse. On this board PA0 drives Q1's gate through R11 (4.7k); that has been
> tolerated in practice, but it is the reason R11 must not be a low value.

If even HV activation can't get a device ID, suspect the **board**, not the
tool — check that R11 really is 4.7k (PA0 -> R11 -> Q1 gate; a low value there
loads the UPDI line), continuity from the programming header to ATtiny **pin 6**
(`RESET/PA0`), and 3.3 V on **pin 1** against **pin 8** (GND).

### Overriding the ipecmd path

The Makefile auto-detects `ipecmd.sh` under
`/Applications/microchip/mplabx/<version>/mplab_platform/mplab_ipe/bin/`.
If yours is elsewhere:

```sh
make flash IPECMD=/path/to/ipecmd.sh
```

---

## Project layout

```
firmware/
├── Makefile          build + flash targets
├── README.md         this file
├── src/
│   ├── config.h      pin map, clock, NEC timing thresholds
│   ├── main.c        main loop
│   ├── hw.[ch]       clock / boost / TCA0 PWM / TCB0 capture / EVSYS init
│   ├── ir.[ch]       NEC decoder (minimal TCB0 ISR; validation in ir_poll)
│   ├── led.[ch]      RGBW state -> TCA0 compare registers (raw 0–255)
│   ├── cmd.[ch]      NEC command handler, brightness scaling, color table
│   └── effects.[ch]  FLASH / STROBE / FADE / SMOOTH
└── build/            generated (created by make)
```

---

## Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `warning "device type not defined"` then `PORTA/TCA0 undeclared` | avr-gcc too old. Install `avr-gcc@14` (see above). |
| `bytecode stream ... older than 10.0` at link | Stale `-flto` objects from a different gcc. `make clean && make`. |
| `make: avr-objcopy: No such file or directory` | `avr-binutils` not installed: `brew install avr-binutils`. |
| `ipecmd.sh not found` | MPLAB IPE not installed, or non-standard path — pass `IPECMD=...`. |
| `Programmer not found` (exit 9) | No PICkit detected. Plug it in; this is the expected message when it's absent. |
| Flash connects but can't enter UPDI | HV activation is already default. Try `make erase`; if that fails too, suspect the board — meter R11 (4.7k) and header continuity to pin 6. |
| `Operation Succeeded`, exit 0, but no `Connecting to MPLAB PICkit 5` | Stale MPLAB shared state. `make tool-reset` (already a dependency of every tool target). Re-plugging the programmer does *not* help. |

---

## Status

Firmware is complete and builds clean. All decode/effects logic is host-tested.
Remaining work is on-hardware bring-up — see the bring-up checklist (§8) in
[`../firmware_plan.md`](../firmware_plan.md). Two items need eyes on real
hardware: confirming the W channel on PA6 (the WO3 pin-mux assumption) and
tuning the `color_table` RGB mixes against the actual LEDs.
