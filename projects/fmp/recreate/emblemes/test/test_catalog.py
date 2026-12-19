"""The checks that keep the editor's catalog.py in step with emblemes/names.txt and its generators (the kit's
batch/suite.py), as ../../test/test_catalog.py does for FULL.PRG's; run by make splice-emblemes. The STATUS catalog
table is FULL.PRG's alone, so its check is not taken here."""
import harness                                       # noqa: F401  binds the kit to EMBLEMES.TOS
from recreate_kit.batch.suite import (               # noqa: F401  (pytest collects them from here)
    test_catalog_names_are_names_txt_names, test_every_catalog_function_has_cases)
