#!/bin/bash
# Re-apply a name map to an existing project and re-export decompiled C and the assembly listing
# (listing.asm beside out_c, ExportListing.java). No re-import / re-analysis: fast iteration.
#
#   reapply.sh <proj_dir> <proj_name> <program_name> <names_file> [out_c]
#
# e.g. program_name = FULL.PRG (the imported program inside the project).
#
# If a modules.txt sits next to the names file, the export is then split into one .c/.h per
# module under decomp/ beside out_c (tools/split_decomp.py).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
source "$HERE/ghidra_env.sh"          # sets $GHIDRA, exports $JAVA_HOME (override via GHIDRA_HOME)

PROJ_DIR="$1"; PROJ_NAME="$2"; PROG="$3"; NAMES="$4"; OUT="${5:-$PROJ_DIR/decomp.c}"

"$GHIDRA/support/analyzeHeadless" "$PROJ_DIR" "$PROJ_NAME" \
  -process "$PROG" -noanalysis \
  -scriptPath "$HERE/ghidra_scripts" \
  -postScript ApplyNames.java "$NAMES" \
  -postScript ExportDecompC.java "$OUT" \
  -postScript ExportListing.java "$(dirname "$OUT")/listing.asm"

MODULES="$(dirname "$NAMES")/modules.txt"
if [ -f "$MODULES" ]; then
  python3 "$HERE/split_decomp.py" "$OUT" "$MODULES" "$(dirname "$OUT")/decomp" "$NAMES"
fi