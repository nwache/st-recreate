import sys,re
sys.path.insert(0,str(__import__('pathlib').Path(__file__).resolve().parents[4] / 'tools'))
import split_decomp as sd
f=sys.argv[1]; lo=int(sys.argv[2],16); hi=int(sys.argv[3],16)
only_unnamed = len(sys.argv)>4
for a,n,t in sd.parse_functions(f):
    if lo<=a<hi and (not only_unnamed or n.startswith('FUN_')):
        # drop blank lines to save space
        print("\n".join(l for l in t.splitlines() if l.strip()))
