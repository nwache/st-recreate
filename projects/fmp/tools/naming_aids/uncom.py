"""uncom.py decomp.c modules.txt names.txt MODULE [N]: functions of MODULE without a `cmt`, first N body lines."""
import re, sys
sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[4] / 'tools'))
import split_decomp as sd
from bisect import bisect_right
dec, modt, names, mod = sys.argv[1:5]
N = int(sys.argv[5]) if len(sys.argv) > 5 else 14
mods = sd.parse_modules(modt); starts = [m[0] for m in mods]
cmts = {int(l.split()[1], 16) for l in open(names) if l.startswith('cmt ')}
decl = re.compile(r'^\s+[\w ]+?\s\**\w+( \[\d+\])?;$')
n = 0
for a, name, t in sd.parse_functions(dec):
    k = bisect_right(starts, a) - 1
    if (mods[k][1] if k >= 0 else '') != mod or a in cmts:
        continue
    n += 1
    ls = [l for l in t.splitlines()[1:] if l.strip() and not decl.match(l) and 'WARNING' not in l and l.strip() not in '{}']
    print(f'== {name} @{a:x}')
    print('\n'.join(l[:120] for l in ls[:N]) + (f'\n   ...(+{len(ls)-N})' if len(ls) > N else ''))
print(f'# {n} uncommented', file=sys.stderr)
