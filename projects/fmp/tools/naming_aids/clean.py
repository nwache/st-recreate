# clean.py <reapply_log> : drop `local` lines ApplyNames reported missing or clashing; print affected functions
import re, sys
log = open(sys.argv[1]).read()
names = open('names.txt').read().splitlines()
fn_addr = {}
for l in names:
    p = l.split()
    if len(p) >= 3 and p[0] == 'fn':
        fn_addr[p[2]] = int(p[1], 16)
bad = set()
for f, v in re.findall(r'local: (\w+) has no variable (\w+)', log):
    if f in fn_addr: bad.add((fn_addr[f], 'old', v))
for f, v in re.findall(r'local: (\w+): cannot rename (\w+)', log):
    if f in fn_addr: bad.add((fn_addr[f], 'old', v))
for f, n in re.findall(r'local: (\w+): (\w+) clashes', log):
    if f in fn_addr: bad.add((fn_addr[f], 'new', n))
out, dropped, affected = [], 0, set()
for l in names:
    p = l.split()
    if len(p) == 4 and p[0] == 'local':
        a = int(p[1], 16)
        if (a, 'old', p[2]) in bad or (a, 'new', p[3]) in bad:
            dropped += 1; affected.add(a); continue
    out.append(l)
open('names.txt', 'w').write('\n'.join(out) + '\n')
print(dropped, 'dropped;', ' '.join(f'{a:x}' for a in sorted(affected)))
