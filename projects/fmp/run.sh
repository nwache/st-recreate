#!/bin/bash
# Bootstrap this project (full import + analysis). Re-run wipes names; use reapply.sh after.
#
# Small-model C: every global is n(a4). The crt0 (0x28cb8) moves nothing (BSS is 4 bytes), so
# the file layout is the run-time layout and no prg_relayout pass is needed; it only parks a4 at
# DATA + 0x7ffe with `lea $30e6e,a4` (0x28cf8). Pinning a4 before analysis turns n(a4) into
# DAT_<address> that names.txt can label with `var` (docs/ghidra-pipeline.md, "Small-model C").
HERE="$(cd "$(dirname "$0")" && pwd)"
A4=0x30e6e
exec "$HERE/../../tools/headless.sh" "$HERE/ghidra_proj" fmp "$HERE/bin/FULL.PRG" 0x10000 "$HERE/decomp.c" "68000:BE:32:default" \
  "SetRegisterValue.java a4 $A4"
