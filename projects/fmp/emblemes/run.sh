#!/bin/bash
# Bootstrap the emblem editor (EMBLEMES.TOS) as a second program of the fmp Ghidra project (full import + analysis).
# Re-run wipes this program's names; use reapply.sh after. FULL.PRG, the project's other program, is left alone.
#
# The same toolchain as FULL.PRG (../run.sh): small-model C, globals n(a4), BSS 4 bytes, no relayout. Its crt0
# (0x14bd0, the entry's jmp) parks a4 at DATA + 0x7ffe with `lea $1cca2,a4` (0x14c10, a routine crt0 calls); pinned
# before analysis, as FULL.PRG's.
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/.." && pwd)"          # projects/fmp: Ghidra refuses a path with ".." in it
A4=0x1cca2
exec "$PROJECT/../../tools/headless.sh" "$PROJECT/ghidra_proj" fmp "$PROJECT/bin/EMBLEMES.TOS" 0x10000 "$HERE/decomp.c" \
  "68000:BE:32:default" "SetRegisterValue.java a4 $A4"
