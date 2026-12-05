#!/bin/bash
# merge.sh <project_dir> <module> <manual_file> : append manual + non-overridden auto `local` lines to names.txt
S=$(dirname "$(readlink -f "$0")"); P=$1; M=$2; MAN=$3
cd "$P"
python3 $S/propose.py decomp.c modules.txt names.txt $M 2>/dev/null > $S/auto_$M.txt
{
  echo; echo "# locals: module $M"
  grep '^local ' "$MAN"
  awk 'NR==FNR{k[$2" "$3]=1; next} !(($2" "$3) in k)' "$MAN" $S/auto_$M.txt
} >> names.txt
echo "$(grep -c '^local ' "$MAN") manual + $(awk 'NR==FNR{k[$2" "$3]=1; next} !(($2" "$3) in k)' "$MAN" $S/auto_$M.txt | wc -l) auto"
