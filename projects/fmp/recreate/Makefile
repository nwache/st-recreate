# Full Metal Planète reconstruction. The shared candidate/oracle/differential rules live in the kit
# (tools/recreate_kit/kit.mk); this file names the game and adds the ST builds.
#
#   make venv     once: the project venv with pytest (requirements.txt)
#   make test     the verification: the spliced program against the original, both on Musashi (= make splice)
#   make host     the host differential (test/test_*.py: the C as a host library against the original), kept until
#                 the native rewrite's first module leaves it behind (STATUS.md, "make test on the target")
KIT  := ../../../tools/recreate_kit
GAME := fmp
TARGET_TEST := splice
include $(KIT)/kit.mk

# ---- the spliced ST program (atari/splice/README.md) -------------------------------------------
# build/splice/FULL.PRG: the original with its verified functions replaced by the C, cross-compiled
# with m68k-linux-gnu-gcc; then the spliced program and the original run side by side on Musashi: every catalog
# function's cases (the unspliced ones through their stubs), the bare-address lint, and the pinned-definition check.
# This is `make test` (TARGET_TEST above), with test_build_tools.py (the stubs' register paths, splice.py's variant
# build, oracle_call's shifted loads). $(CAND) only because the kit's harness still loads the host library.
# `make progress` in another terminal shows the run (the kit's batch/progress.py): each item's cases done, an estimate.
# Work stealing: a worker that runs out takes queued items from the others, so uneven items still fill every core
# (--dist load, measured 2026-12-07: 21 min against 10, the items queued behind a long case left waiting);
# atari/splice/conftest.py orders the collection so each worker starts on one of the heaviest items.
# A fresh checkout runs `make calibrate` first: three cases per function measure what each costs, and the full run then
# packs every function's cases into items of about 90 s (the kit's progress.plan_items).
# $(call splice_suite,ENVIRONMENT,TEST FILES): the run's progress cleared, then the suite over every core
splice_suite = rm -rf $(PROGRESS_DIR)/items && $(1) $(PROGRESS_ENV) $(PY) -m pytest -q -n auto --dist worksteal $(2)
.PHONY: splice calibrate
splice: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(call splice_suite,,atari/splice/test_splice.py atari/splice/test_pinned.py atari/splice/test_build_tools.py)

calibrate: $(CAND) $(ORACLE)
	$(PY) atari/splice/splice.py
	$(call splice_suite,RECREATE_MAX_CASES=3,atari/splice/test_splice.py)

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
