# Full Metal Planète reconstruction. The shared candidate/oracle/differential rules live in the kit
# (tools/recreate_kit/kit.mk); this file names the game and adds the target-only code's host tests.
#
#   make venv     once: the project venv with pytest (requirements.txt)
#   make test     the differential suite (test/test_*.py, original vs reconstruction under Musashi)
#                 plus the host tests below
KIT  := ../../../tools/recreate_kit
GAME := fmp
include $(KIT)/kit.mk

# ---- target-only code, tested on the host ------------------------------------------------------
# atari/ is the ST build's and never part of the candidate .so (kit.mk compiles src/). What of it is
# testable without ST hardware is built here, once per build-time switch setting
# (include/fmp_config.h) so neither build can rot unnoticed.
HOST_CC     ?= cc
HOST_CFLAGS := -std=c99 -O2 -Wall -Wextra -Werror -Iinclude -Iatari -I$(KIT)/include
SWITCH_SRC  := atari/protection_target.c test/test_protection_switch.c
SWITCH_DEPS := $(SWITCH_SRC) atari/protection_target.h include/protection.h include/fmp_config.h

.PHONY: host-test
host-test: build/test_protection_switch_original build/test_protection_switch_skip
	./build/test_protection_switch_original
	./build/test_protection_switch_skip

build/test_protection_switch_original: $(SWITCH_DEPS)
	@mkdir -p build
	$(HOST_CC) $(HOST_CFLAGS) -DFMP_SKIP_COPY_PROTECTION=0 $(SWITCH_SRC) -o $@

build/test_protection_switch_skip: $(SWITCH_DEPS)
	@mkdir -p build
	$(HOST_CC) $(HOST_CFLAGS) -DFMP_SKIP_COPY_PROTECTION=1 $(SWITCH_SRC) -o $@

test: host-test

# ---- the spliced ST program (atari/splice/README.md) -------------------------------------------
# build/splice/FULL.PRG: the original with its verified functions replaced by the C, cross-compiled
# with m68k-linux-gnu-gcc; then the spliced program and the original run side by side on Musashi.
# Not part of `make test`: it needs the cross toolchain.
.PHONY: splice
splice: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(PY) -m pytest -q -n auto atari/splice/test_splice.py

# ---- the standalone ST program (atari/standalone/README.md) -------------------------------------
# build/standalone/FULL.PRG: the C and the committed data alone, no byte of the original's code (building it
# needs only the cross toolchain). The splice is built first to compare against, then the standalone program
# runs against the original on Musashi, as the splice does.
.PHONY: standalone
standalone: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(PY) atari/standalone/standalone.py
	$(PY) -m pytest -q atari/standalone/test_standalone.py
	FMP_SPLICE_PROGRAM=standalone $(PY) -m pytest -q -n auto atari/splice/test_splice.py
