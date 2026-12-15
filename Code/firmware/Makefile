# Droplet firmware — ATtiny202 NEC IR-controlled RGBW driver
#
# Toolchain: avr-gcc. The ATtiny 0-series (attiny202) needs Microchip's device
# pack ("ATtiny_DFP"); older avr-gcc (e.g. Homebrew avr-gcc@8) does NOT ship the
# attiny202 device files and will fail with: warning "device type not defined"
# followed by 'PORTA/TCA0/CLKCTRL undeclared'.
#
# FIX — point this at an unzipped ATtiny DFP:
#   1. Download "Microchip.ATtiny_DFP" (.atpack) from http://packs.download.atmel.com/
#   2. unzip it:  unzip Microchip.ATtiny_DFP.*.atpack -d ~/avr-packs/attiny
#   3. set DFP below (or pass on the command line:  make DFP=~/avr-packs/attiny)
#
# Leave DFP empty if your avr-gcc already bundles attiny202 support (gcc 14+).
DFP ?=

MCU      = attiny202
F_CPU    = 10000000UL          # CLK_PER after /2 prescaler (see hw.c clock_init)
TARGET   = droplet
SRCDIR   = src
BUILDDIR = build

# Toolchain location.
# Recommended toolchain: avr-gcc@14 from the osx-cross/avr tap (GCC 14.3.0 +
# avr-libc 2.2.1, which includes attiny202 device files — so DFP stays empty).
# That formula is keg-only (not on $PATH), so by default we auto-locate it via
# Homebrew. Resolution order:
#   1. TOOLCHAIN_BIN if you set it explicitly:  make TOOLCHAIN_BIN=/some/bin
#   2. else `brew --prefix avr-gcc@14`/bin if that formula is installed
#   3. else fall back to plain `avr-gcc` on $PATH
# So a bare `make` just works after `brew install avr-gcc@14`.
TOOLCHAIN_BIN ?= $(shell brew --prefix avr-gcc@14 2>/dev/null)/bin

# Use the resolved dir only if it actually contains avr-gcc; otherwise PATH.
ifneq ($(wildcard $(TOOLCHAIN_BIN)/avr-gcc),)
TOOLPREFIX = $(TOOLCHAIN_BIN)/
else
TOOLPREFIX =
endif

# objcopy/size/objdump come from the separate `avr-binutils` keg, NOT from the
# avr-gcc@14 bin dir. Auto-locate it the same way; fall back to $PATH.
BINUTILS_BIN ?= $(shell brew --prefix avr-binutils 2>/dev/null)/bin
ifneq ($(wildcard $(BINUTILS_BIN)/avr-objcopy),)
BINPREFIX = $(BINUTILS_BIN)/
else
BINPREFIX =
endif

CC       = $(TOOLPREFIX)avr-gcc
OBJCOPY  = $(BINPREFIX)avr-objcopy
SIZE     = $(BINPREFIX)avr-size

SRCS = $(wildcard $(SRCDIR)/*.c)
OBJS = $(patsubst $(SRCDIR)/%.c,$(BUILDDIR)/%.o,$(SRCS))

# When DFP is set, supply the device specs dir (-B) and pack headers (-I).
ifneq ($(strip $(DFP)),)
DFP_FLAGS = -B $(DFP)/gcc/dev/$(MCU) -I $(DFP)/include
else
DFP_FLAGS =
endif

CFLAGS = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -Os -std=c11 $(DFP_FLAGS) \
         -Wall -Wextra -Wundef -Werror=implicit-function-declaration \
         -ffunction-sections -fdata-sections -flto -mrelax
# -mrelax: let the linker relax call/jmp to rcall/rjmp where in range (saves flash).
LDFLAGS = -mmcu=$(MCU) $(DFP_FLAGS) -Wl,--gc-sections -flto -mrelax

.PHONY: all clean size flash flash-hv erase ping erase-hv ping-hv tool-reset

all: $(BUILDDIR)/$(TARGET).hex size

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

$(BUILDDIR)/%.o: $(SRCDIR)/%.c | $(BUILDDIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILDDIR)/$(TARGET).elf: $(OBJS)
	$(CC) $(LDFLAGS) $^ -o $@

$(BUILDDIR)/$(TARGET).hex: $(BUILDDIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

size: $(BUILDDIR)/$(TARGET).elf
	$(SIZE) --format=avr --mcu=$(MCU) $<

# ---------------------------------------------------------------------------
# Programming — MPLAB IPE command line (ipecmd) with a Microchip PICkit 5.
#
# macOS ipecmd path lives under the MPLAB X install. Set IPECMD to your version:
#   /Applications/microchip/mplabx/<version>/mplab_platform/mplab_ipe/bin/ipecmd.sh
# (find it with:  ls /Applications/microchip/mplabx/*/mplab_platform/mplab_ipe/bin/ipecmd.sh )
IPECMD ?= $(shell ls -1 /Applications/microchip/mplabx/*/mplab_platform/mplab_ipe/bin/ipecmd.sh 2>/dev/null | sort -V | tail -1)

# ipecmd flags used below (from `ipecmd /?`):
#   -PATtiny202   part select
#   -TPPK5        tool = PICkit 5
#   -ORIUPDI      interface = UPDI  (REQUIRED for tinyAVR 0-series)
#   -ORH          simple HV UPDI activation pulse (virgin chips only)
#   -ORU          power-toggle HV UPDI activation (programmed chips; needs no -W)
#   -W            power target FROM the tool (PICkit supplies VDD)
#   -OH           erase all before programming
#   -M            program (all regions, since no region letter given)
#   -Y            verify after program
#   -F<hex>       hex file (no space after -F)
#
# NOTE on target voltage: -W tells the PICkit to power the board. The voltage
# used is the one configured for the PICkit 5 in MPLAB IPE/X (Settings ->
# Power). Set it to your board's VBAT-equivalent (e.g. 3.3V) once in the GUI;
# ipecmd then uses that. If your MPLAB version supports an inline voltage, it is
# appended to -W (e.g. -W3.3) — check `ipecmd /?` on your install.
#
# HV UPDI ACTIVATION — WHICH MODE, AND WHY IT MATTERS (verified 2026-12-09)
#
# PA0 doubles as UPDI and the Red LED gate, and src/fuses.c sets
# FUSE.SYSCFG0 RSTPINCFG = GPIO so PA0 is a usable port pin. Once that fuse is
# set AND an application is running that drives PA0, UPDI entry needs HV — but
# NOT every HV mode works:
#
# HV UPDI activation has a HARD 8.8 ms DEADLINE after power-on reset (pulse
# width 100 us..1 ms). No PICkit mode syncs its pulse to POR, so neither -ORH
# nor -ORU can recover a chip whose application has already claimed PA0. The
# firmware therefore holds PA0 high-Z for 3 s at boot (PA0_RELEASE_TICKS in
# src/config.h) so plain `make flash` below gets in comfortably.
#
# !!! A CHIP FLASHED WITHOUT THAT HOLD-OFF CANNOT BE RECOVERED BY ANY ipecmd
# !!! MODE. Measured 2026-12-09:
# All measured on a healthy board whose application runs correctly:
#
#   -ORN  no HV activation      Fails.
#   -ORH  simple pulse          Fails. Log runs EnterProgModeHvSp, so HV IS
#                               delivered; chip never answers GetTargetIDInfo.
#                               Adding -ORS0.1 / -ORS0.05 does not help.
#   -ORU  user power toggle     Fails too. Log runs EnterProgModeHvUpt and
#                               returns in 10.2 s of its 15 s window, i.e. the
#                               power cycle WAS detected — the part still does
#                               not come up. Needs the board on battery power;
#                               ipecmd refuses -ORU while the tool supplies VDD,
#                               and prints NO prompt, just a silent 15 s window.
#
# Do not treat -ORH or -ORU as known-good, and do not re-diagnose this as a
# board fault when the application is clearly running. Most promising untried
# route: the MPLAB IPE GUI, which has a real power-toggle prompt and exposes the
# HV and program-speed settings the CLI keeps telling us to change.
#
# Two families of targets:
#   flash / ping / erase          -ORH + tool power (-W). Works on a VIRGIN chip.
#   flash-hv / ping-hv / erase-hv -ORU + battery power. The mode that gets
#                                 furthest on a programmed chip; NOT proven.
# See "Flashing" in README.md.

# Target power. The PICkit supplies VDD to the board (-W). The voltage is
# appended to -W with NO space, e.g. -W3.3 (community-confirmed on PK4/PK5; the
# ipecmd help only documents bare -W, which uses the voltage saved in the MPLAB
# environment — a bare -W can give "0.000 V" if that env was never set).
#   VTARGET=3.3  -> -W3.3   (board powered by tool at 3.3V; default)
#   VTARGET=     -> (no -W) board self-powered on its own battery (VBAT)
# Override per-invocation:  make flash VTARGET=5
VTARGET ?= 3.3
# Recursively expanded (=, not :=) and branch-free so the target-specific
# overrides below (flash-hv et al. clear VTARGET) still take effect — an
# ifeq here would be evaluated once at parse time and ignore them.
POWER_FLAG = $(if $(strip $(VTARGET)),-W$(strip $(VTARGET)),)

# HV activation mode for the tool-powered targets (ping/flash/erase).
# -ORH only gets in on a VIRGIN chip; the *-hv targets below override this to
# -ORU for anything already programmed. `make flash HVFLAG=` disables HV
# entirely and is useful ONLY on a factory-fresh part.
HVFLAG ?= -ORH

# --- MPLAB shared-state cleanup --------------------------------------------
# Stale ~/.mplabcomm state makes the NEXT ipecmd run silently no-op (exit 0, no
# connect). Every tool target depends on tool-reset so each run starts clean.
# Symptoms and why this is safe: see "Stale MPLAB state" in README.md.
MPLABCOMM_STATE = $(HOME)/.mplabcomm/jvm-pulse.dat \
                  $(HOME)/.mplabcomm/live-jvms.dat \
                  $(HOME)/.mplabcomm/tool-reservations.dat

tool-reset:
	@rm -f $(MPLABCOMM_STATE)

IPE_COMMON = -PATtiny202 -TPPK5 -ORIUPDI $(HVFLAG) $(POWER_FLAG)

# ipecmd.sh resolves -F relative to ITS OWN working directory (the wrapper cd's
# internally), not yours — a relative path gives "Hex File could not be read".
# Always pass an ABSOLUTE path.
HEXPATH = $(abspath $(BUILDDIR)/$(TARGET).hex)

flash: tool-reset $(BUILDDIR)/$(TARGET).hex
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	"$(IPECMD)" $(IPE_COMMON) -OH -M -Y -F$(HEXPATH)

# Connectivity check: read the device ID / signature without programming.
ping: tool-reset
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	"$(IPECMD)" $(IPE_COMMON) -OK

# Chip erase (also clears a locked/UPDI-disabled part).
erase: tool-reset
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	"$(IPECMD)" $(IPE_COMMON) -E

# --- battery-powered HV variants (the normal case) --------------------------
# -ORU power-toggle HV + no -W. For a chip that already has firmware, where
# `flash`/`ping`/`erase` above fail with "Failed to get Device ID". Board must be
# on its own battery; cycle power repeatedly during the silent 15 s HV window
# (there is NO prompt). Not yet proven to recover a programmed chip.
#
# flash-hv was previously an alias of `flash`; it now does the HV mode that
# actually works. That is deliberate — see the activation-mode notes above.
flash-hv ping-hv erase-hv: VTARGET :=
flash-hv ping-hv erase-hv: HVFLAG := -ORU

flash-hv: tool-reset $(BUILDDIR)/$(TARGET).hex
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	@echo ">>> Board on BATTERY power. Cycle power repeatedly for ~45s - there is NO prompt."
	"$(IPECMD)" $(IPE_COMMON) -OH -M -Y -F$(HEXPATH)

ping-hv: tool-reset
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	@echo ">>> Board on BATTERY power. Cycle power repeatedly for ~45s - there is NO prompt."
	"$(IPECMD)" $(IPE_COMMON) -OK

erase-hv: tool-reset
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	@echo ">>> Board on BATTERY power. Cycle power repeatedly for ~45s - there is NO prompt."
	"$(IPECMD)" $(IPE_COMMON) -E

clean:
	rm -rf $(BUILDDIR)
	rm -f MPLABXLog.* log.* 2>/dev/null || true
