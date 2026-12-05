"""collapse.py names.txt [history_revs...]: restore `local` lines dropped since the given git
revisions, then collapse rename chains (A->B ... B->C becomes A->C) per function, keeping order."""
import subprocess, sys
path = sys.argv[1]
cur = open(path).read().splitlines()
have = set(cur)
restored = []
for rev in sys.argv[2:]:
    old = subprocess.run(['git', 'show', f'{rev}:projects/fmp/{path}' if '/' not in path else f'{rev}:{path}'],
                         capture_output=True, text=True).stdout.splitlines()
    restored += [l for l in old if l.startswith('local ') and l not in have and l not in restored]
lines = cur[:]
# put restored lines before the first local line of the same function, so chains read in order
for l in restored:
    a = l.split()[1]
    idx = next((i for i, x in enumerate(lines) if x.startswith(f'local {a} ')), len(lines))
    lines.insert(idx, l)
out, pos = [], {}            # pos[(addr, current_name)] = index in out of the line producing it
for l in lines:
    p = l.split()
    if len(p) == 4 and p[0] == 'local':
        a, old, new = p[1], p[2], p[3]
        if (a, old) in pos:  # old is a name an earlier line produced: extend that line
            i = pos.pop((a, old))
            q = out[i].split(); out[i] = f'local {a} {q[2]} {new}'
            pos[(a, new)] = i
            continue
        pos[(a, new)] = len(out)
    out.append(l)
open(path, 'w').write('\n'.join(out) + '\n')
print(len(restored), 'restored;', len(lines) - len(out), 'chain links merged')
