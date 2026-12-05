# Naming aids (session helpers, 2026-11-16)

Throwaway scripts used to name locals and write comments module by module. Run them from a
project directory (`projects/fmp` or `projects/fmp-emblemes`); they read `decomp.c`,
`modules.txt` and `names.txt` there.

| Script | Use |
|---|---|
| `propose.py decomp.c modules.txt names.txt MODULE [--review]` | `local` lines from recurring patterns; `--review` lists the still-generic locals with a use each. `MODULE` = `*` for all, `ONLY="addr ..."` env to filter functions |
| `merge.sh <project_dir> <module> <manual_file>` | appends hand-written `local` lines + the proposals not overridden |
| `uncom.py decomp.c modules.txt names.txt MODULE [N]` | functions of a module with no `cmt` yet, first N body lines |
| `clean.py <reapply_log>` | drops `local` lines ApplyNames reported missing / clashing / unrenameable |
| `collapse.py names.txt [git revs]` | restores dropped `local` lines from history and collapses rename chains (A->B, B->C => A->C) |
| `fr.py`, `brief.py`, `locals.py` | print functions by address range, briefly, or with their locals |

`merge.sh` calls the others through `$(dirname $0)`. Caveat: `clean.py` can drop a chain link a
fresh import still needs -- run `collapse.py` after it (see `docs/ghidra-pipeline.md`, `local`).

Since 2026-11-17 the `local` lines are only the working step: `tools/dump_locals.sh` turns the
database's named variables into the `sig`/`arg`/`lvar` block at the end of `names.txt`, which is what
rebuilds them on a fresh import, and the `local` lines are then deleted. `clean.py`/`collapse.py`
matter only while `local` lines are in flight.
