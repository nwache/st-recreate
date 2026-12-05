# print each function in range truncated to N body lines, dropping declarations
import sys,re
sys.path.insert(0,str(__import__('pathlib').Path(__file__).resolve().parents[4] / 'tools'))
import split_decomp as sd
f,lo,hi=sys.argv[1],int(sys.argv[2],16),int(sys.argv[3],16)
N=int(sys.argv[4]) if len(sys.argv)>4 else 25
decl=re.compile(r'^\s+(undefined\d?|u?short|u?int|u?char|byte|bool|code|ushort|uint|int3)\s*\**\s*\w+( \[\d+\])?;$')
for a,n,t in sd.parse_functions(f):
    if lo<=a<hi and n.startswith('FUN_'):
        ls=[l for l in t.splitlines() if l.strip() and not decl.match(l) and 'WARNING: Globals' not in l]
        print("\n".join(l[:150] for l in ls[:N]) + ("\n  ...(%d more)"%(len(ls)-N) if len(ls)>N else ""))
