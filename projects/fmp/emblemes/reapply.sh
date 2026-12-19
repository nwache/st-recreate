#!/bin/bash
# Apply names.txt to EMBLEMES.TOS in the fmp Ghidra project and re-export decomp.c and listing.asm here (fast, no
# re-analysis).
HERE="$(cd "$(dirname "$0")" && pwd)"
PROJECT="$(cd "$HERE/.." && pwd)"          # projects/fmp: Ghidra refuses a path with ".." in it
exec "$PROJECT/../../tools/reapply.sh" "$PROJECT/ghidra_proj" fmp EMBLEMES.TOS "$HERE/names.txt" "$HERE/decomp.c"
