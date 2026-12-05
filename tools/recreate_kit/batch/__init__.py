"""The batch loop's generic half: a project's catalog of reconstructed functions, its case generators, the
catalog test suite, the mutation tester, the STATUS.md table and the one-command batch check.

A project supplies, under its recreate/ directory: `catalog.py` (FUNCTIONS, a tuple of schema.Function),
`test/gen_*.py` (generators registered with cases.case), `STATUS.md` with the catalog markers, and a
`[batch]` table in project.toml (see project.py, `_batch`). README.md, "The batch loop", walks through it.
"""
