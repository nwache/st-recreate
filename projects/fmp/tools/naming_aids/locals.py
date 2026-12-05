import sys,re
sys.path.insert(0,str(__import__('pathlib').Path(__file__).resolve().parents[4] / 'tools'))
import split_decomp as sd
want=set(sys.argv[2:])
decl=re.compile(r'^\s+[\w ]+?\s\**(\w+)( \[\d+\])?;$')
for a,n,t in sd.parse_functions(sys.argv[1]):
    if n in want:
        sig=sd.signature(t)
        ls=[decl.match(l).group(1) for l in t.splitlines() if decl.match(l)]
        print(f"{n} @{a:x}: {sig} | locals: {' '.join(ls)}")
