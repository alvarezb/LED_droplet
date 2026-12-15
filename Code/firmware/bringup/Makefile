# Droplet bring-up firmware — standalone single-file diagnostics.
#
# Each NN_name.c is an independent program. Build one at a time and flash it:
#
#   make TEST=01_boost_toggle        # build build/01_boost_toggle.hex
#   make TEST=01_boost_toggle flash  # build + flash via PICkit (ipecmd, HV UPDI)
#   make all                         # build every test
#   make clean
#
# Toolchain/flags mirror the application Makefile (../Makefile) so behaviour
# matches: ATtiny202, F_CPU=10 MHz, same avr-gcc@14 auto-location and DFP hook.

DFP ?=

MCU      = attiny202
F_CPU    = 10000000UL
SRCDIR   = .
BUILDDIR = build

# --- toolchain auto-location (same logic as ../Makefile) ---
TOOLCHAIN_BIN ?= $(shell brew --prefix avr-gcc@14 2>/dev/null)/bin
ifneq ($(wildcard $(TOOLCHAIN_BIN)/avr-gcc),)
TOOLPREFIX = $(TOOLCHAIN_BIN)/
else
TOOLPREFIX =
endif

BINUTILS_BIN ?= $(shell brew --prefix avr-binutils 2>/dev/null)/bin
ifneq ($(wildcard $(BINUTILS_BIN)/avr-objcopy),)
BINPREFIX = $(BINUTILS_BIN)/
else
BINPREFIX =
endif

CC      = $(TOOLPREFIX)avr-gcc
OBJCOPY = $(BINPREFIX)avr-objcopy
SIZE    = $(BINPREFIX)avr-size

ifneq ($(strip $(DFP)),)
DFP_FLAGS = -B $(DFP)/gcc/dev/$(MCU) -I $(DFP)/include
else
DFP_FLAGS =
endif

CFLAGS = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -Os -std=c11 $(DFP_FLAGS) \
         -Wall -Wextra -Wundef -Werror=implicit-function-declaration \
         -ffunction-sections -fdata-sections -flto -mrelax
LDFLAGS = -mmcu=$(MCU) $(DFP_FLAGS) -Wl,--gc-sections -flto -mrelax

# All test sources, e.g. 01_boost_toggle.c -> target name 01_boost_toggle.
TESTS = $(patsubst %.c,%,$(wildcard [0-9]*_*.c))

.PHONY: all clean flash flash-hv tool-reset

# Default single-test target. Override on the command line: make TEST=02_clock_blink
TEST ?= 01_boost_toggle

all: $(addprefix $(BUILDDIR)/,$(addsuffix .hex,$(TESTS)))

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

# ../src/fuses.c is linked into EVERY bring-up test. It carries no code — only
# the .fuse section — but it is what sets FUSE.SYSCFG0 RSTPINCFG = GPIO, which
# PA0 (Red gate) needs before PORTA can drive it at all. Without it a test that
# drives Red (03_led_walk, 05_red_white_toggle, 06_color_cycle) leaves PA0 in
# UPDI mode and Red stays lit continuously. See ../src/fuses.c for the detail.
FUSESRC = ../src/fuses.c

$(BUILDDIR)/%.elf: %.c $(FUSESRC) | $(BUILDDIR)
	$(CC) $(CFLAGS) $(LDFLAGS) $< $(FUSESRC) -o $@

$(BUILDDIR)/%.hex: $(BUILDDIR)/%.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@
	$(SIZE) --format=avr --mcu=$(MCU) $<

# --- flashing (PICkit 5 via ipecmd, same as ../Makefile) ---
IPECMD ?= $(shell ls -1 /Applications/microchip/mplabx/*/mplab_platform/mplab_ipe/bin/ipecmd.sh 2>/dev/null | sort -V | tail -1)

# Target power. The PICkit supplies VDD to the board (-W). The voltage is
# appended to -W with NO space, e.g. -W3.3 (community-confirmed on PK4/PK5; the
# ipecmd help only documents bare -W, which uses the voltage saved in the MPLAB
# environment — that's why a bare -W gave "0.000 V" here).
#   VTARGET=3.3  -> -W3.3   (board powered by tool at 3.3V; default)
#   VTARGET=     -> (no -W) board self-powered on its own battery (VBAT)
# Override per-invocation:  make TEST=01_boost_toggle flash VTARGET=5
VTARGET ?= 3.3
# Recursively expanded (=, not :=) and branch-free so the target-specific
# overrides below (flash-hv clears VTARGET) still take effect — an ifeq here
# would be evaluated once at parse time and ignore them.
POWER_FLAG = $(if $(strip $(VTARGET)),-W$(strip $(VTARGET)),)

# HV UPDI activation mode. -ORH (simple pulse) only works on a VIRGIN chip;
# once a chip carries firmware that drives PA0 it fails with "Failed to get
# Device ID" even though HV is delivered. Use the `flash-hv` target (-ORU
# power toggle, battery power) for anything already programmed. Full
# measurements in ../Makefile; see also "Flashing" in ../README.md.
HVFLAG ?= -ORH

# --- MPLAB shared-state cleanup --------------------------------------------
# Stale ~/.mplabcomm state makes the next ipecmd run silently no-op.
# See "Stale MPLAB state" in ../README.md.
MPLABCOMM_STATE = $(HOME)/.mplabcomm/jvm-pulse.dat \
                  $(HOME)/.mplabcomm/live-jvms.dat \
                  $(HOME)/.mplabcomm/tool-reservations.dat

tool-reset:
	@rm -f $(MPLABCOMM_STATE)

IPE_COMMON = -PATtiny202 -TPPK5 -ORIUPDI $(HVFLAG) $(POWER_FLAG)

# ipecmd.sh resolves -F relative to ITS OWN working directory (the wrapper cd's
# internally), not yours — a relative path gives "Hex File could not be read".
# Always pass an ABSOLUTE path.
HEXPATH = $(abspath $(BUILDDIR)/$(TEST).hex)

flash: tool-reset $(BUILDDIR)/$(TEST).hex
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	"$(IPECMD)" $(IPE_COMMON) -OH -M -Y -F$(HEXPATH)

# --- battery-powered HV variant (the normal case) ---------------------------
# -ORU power-toggle HV + no -W. For a chip that already has firmware, where
# plain `flash` above fails with "Failed to get Device ID". Board must be on its
# own battery; cycle power repeatedly during the silent 15 s HV window (there is
# NO prompt). Not yet proven to recover a programmed chip.
#
# flash-hv was previously an alias of `flash`; it now does the HV mode that
# actually works. Deliberate — see the activation-mode notes in ../Makefile.
flash-hv: VTARGET :=
flash-hv: HVFLAG := -ORU

flash-hv: tool-reset $(BUILDDIR)/$(TEST).hex
	@test -n "$(IPECMD)" || { echo "ipecmd.sh not found — set IPECMD=/path/to/ipecmd.sh"; exit 1; }
	@echo ">>> Board on BATTERY power. Cycle power repeatedly for ~45s - there is NO prompt."
	"$(IPECMD)" $(IPE_COMMON) -OH -M -Y -F$(HEXPATH)

clean:
	rm -rf $(BUILDDIR)
	rm -f MPLABXLog.* log.* 2>/dev/null || true
