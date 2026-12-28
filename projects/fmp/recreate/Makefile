# Full Metal Planète reconstruction. The shared candidate/oracle/differential rules live in the kit
# (tools/recreate_kit/kit.mk); this file names the game and adds the ST builds.
#
#   make venv     once: the project venv with pytest (requirements.txt)
#   make test     the verification: the spliced program against the original, both on Musashi (= make splice)
#   (the host differential, the C as a host library against the original, retired at batch 128: the native C reads
#    pinned globals a host library cannot share with the original's image; STATUS.md, "native rewrite, step 4")
KIT  := ../../../tools/recreate_kit
GAME := fmp
TARGET_TEST := splice
include $(KIT)/kit.mk
# The host library the kit's harness loads holds the kit's own sources alone: the reconstruction is target-only C
# (pinned globals, real pointers), compiled by atari/splice/splice.py, and no test calls it through the host library.
override SRC := $(wildcard $(KIT)/src/*.c)
$(CAND): $(SRC)

# ---- the spliced ST program (atari/splice/README.md) -------------------------------------------
# build/splice/FULL.PRG: the original with its verified functions replaced by the C, cross-compiled
# with m68k-linux-gnu-gcc; then the spliced program and the original run side by side on Musashi: every catalog
# function's cases (the unspliced ones through their stubs), the bare-address lint, and the pinned-definition check.
# This is `make test` (TARGET_TEST above), with test_build_tools.py (the stubs' register paths, splice.py's variant
# build, oracle_call's shifted loads) and test/'s checks (catalog, names.txt, STATUS table; the oracle's patch).
# $(CAND): the kit's harness loads a host library (the kit's sources alone, above).
# `make progress` in another terminal shows the run (the kit's batch/progress.py): each item's cases done, an estimate.
# Work stealing: a worker that runs out takes queued items from the others, so uneven items still fill every core
# (--dist load, measured 2026-12-07: 21 min against 10, the items queued behind a long case left waiting);
# atari/splice/conftest.py orders the collection so each worker starts on one of the heaviest items.
# A fresh checkout runs `make calibrate` first: three cases per function measure what each costs, and the full run then
# packs every function's cases into items of about 90 s (the kit's progress.plan_items).
# $(call splice_suite,ENVIRONMENT,TEST FILES): the run's progress cleared, then the suite over every core
splice_suite = rm -rf $(PROGRESS_DIR)/items && $(1) $(PROGRESS_ENV) $(PY) -m pytest -q -n auto --dist worksteal $(2)
.PHONY: splice calibrate
# FMP_SPLICE_TARGET named on each line: make batch-emblemes runs make test with the editor's in its environment
splice: $(CAND) $(ORACLE)
	FMP_SPLICE_TARGET=full $(PY) atari/splice/splice.py
	$(call splice_suite,FMP_SPLICE_TARGET=full,atari/splice/test_splice.py atari/splice/test_pinned.py atari/splice/test_build_tools.py \
	                    atari/release/test_release.py atari/release/test_map_buffer_host.py atari/release/test_sample_time_host.py atari/release/test_fixes_host.py atari/release/test_ai_plans.py \
	                    test/test_catalog.py test/test_oracle_patches.py)
	$(MAKE) --no-print-directory splice-emblemes

# The emblem editor's C, spliced into EMBLEMES.TOS and run beside it (atari/splice/target.py's EMBLEMES profile,
# emblemes/: its project.toml, catalog and generators). Apart from FULL.PRG's suite: the kit binds one program a process.
.PHONY: splice-emblemes
splice-emblemes: $(CAND) $(ORACLE)
	FMP_SPLICE_TARGET=emblemes $(PY) atari/splice/splice.py
	FMP_SPLICE_TARGET=emblemes $(PY) -m pytest -q -n auto atari/splice/test_splice.py
	cd emblemes && $(CURDIR)/$(PY) -m pytest -q test/test_catalog.py

# The kit's batch loop for the editor's C: make test, then each group's mutants spliced into EMBLEMES.TOS and judged
# there, e.g. make batch-emblemes ARGS="src/emblem.c:save_undo,restore_undo"
.PHONY: batch-emblemes
batch-emblemes: $(ORACLE)
	FMP_SPLICE_TARGET=emblemes $(PY) $(KIT)/batch/batch_check.py --project emblemes $(ARGS)

calibrate: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(call splice_suite,RECREATE_MAX_CASES=3,atari/splice/test_splice.py)

# the cycle profile (atari/splice/cycle_profile.py): every passing case's 68000 cycles, original against the C, ranked
# in build/profile/report.txt (green is not fast: docs/gotchas.md "Speed"). As long as make test; a failing case only
# leaves its function's cycles out (the leading `-`: the report is still written).
.PHONY: profile
profile: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	rm -rf build/profile
	-$(call splice_suite,FMP_CYCLE_PROFILE=$(CURDIR)/build/profile,atari/splice/test_splice.py)
	$(PY) atari/splice/cycle_profile.py build/profile

# ---- the standalone ST program (atari/standalone/README.md) -------------------------------------
# build/standalone/FULL.PRG: the C and the committed data alone, no byte of the original's code (building it
# needs only the cross toolchain). The splice is built first to compare against, then the standalone program
# runs against the original on Musashi, as the splice does.
.PHONY: standalone
standalone: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(PY) atari/standalone/standalone.py
	$(PY) -m pytest -q atari/standalone/test_standalone.py
	$(call splice_suite,FMP_SPLICE_PROGRAM=standalone,atari/splice/test_splice.py)

# ---- the release ST program (atari/release/release.py) ------------------------------------------
# build/release/FULL.PRG: the same C linked as an ordinary program, no address of the original in it, so it loads and
# runs anywhere. It needs the cross compiler and python3 alone: no game file (the font is include/text_font.h), no venv
# (release.py is the standard library's; the venv's python when there is one). Checked by
# the Hatari smoke run: python3 atari/splice/smoke.py --side release
# and its fixes of the original (README "Fixes of the original"): python3 atari/release/emblem_cancel.py
# and its saves, on a hard disk and on floppies (the same section): python3 atari/release/disk_check.py
# and its start from the desktop and its exit (README "Quit"): python3 atari/release/desktop_check.py
# and its STE extras (README "On an STE"): python3 atari/release/ste_check.py
# and its terrain buffer (README, STATUS.md "The terrain buffer"): python3 atari/release/scroll_check.py
# and the memory it holds (STATUS.md "Memory on a 512 KB machine"): python3 atari/release/memory_check.py
# and any of these in a 520 ST's memory (STATUS.md "Room on a 520 ST"): python3 atari/release/tight.py [ROOM] CHECK ...
# and how fast the board feels, in VBLs (STATUS.md "The STE's hardware scroll"): python3 atari/release/frame_bench.py
# and the tide's dissolve against its sound, in VBLs (the same section, step 2c): python3 atari/release/tide_bench.py
.PHONY: release
release:
	$(if $(wildcard $(PY)),$(PY),python3) atari/release/release.py
