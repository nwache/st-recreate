"""Case generators for batch 88: the kit's new directory search (GEMDOS Fgetdta / Fsfirst / Fsnext over the staged
table) and keyboard table (XBIOS Keytbl), and what the program builds on them: list_save_files and
detect_keyboard_layout.

A case stages a few files, some named like saved games (in upper or lower case, an extension or none), and searches
with one of the patterns a disk dialog uses (a drive and path prefix, '*', '?', or none matching). The DTA starts as
noise, or -- for Fsnext -- as a search under way. detect_keyboard_layout's case declares the unshifted table's byte
at scancode $10 ('a' on an AZERTY keyboard, 'q' on a QWERTY one), the table pointers unset or already set elsewhere.
"""
import harness
from recreate_kit import os_map
from recreate_kit.batch.cases import case
from gen_batch12 import _noise
from gen_batch23 import _scene
from world import long

PATTERN, NAMES = 0xa0000, 0xa1000                 # in-image scratch: the pattern string, list_save_files' slots
NAMES_BYTES = 3000 + 13
STAGED = ("GAME1.SAV", "game2.sav", "PARTIE.SAV", "fmp.sav", "TOUTSPR.PAK", "README", "A.SA", "LONGNAME.SAVE")
# the search patterns: a few match most staged sets
PATTERNS = (b"*.SAV", b"A:\\FMP\\*.SAV", b"GAME?.SAV", b"*.*", b"*", b"*.XYZ", b"?????.SAV")
KEYTBL_ELSEWHERE = 0xa2000                        # a table a case's KEYTAB already points at
AZERTY_PROBE = 0x10


def _staged(rng):
    names = rng.sample(STAGED, rng.randint(0, 5))
    pokes, _ = harness.stage_files([(name, _noise(rng, rng.randrange(1, 64))) for name in names])
    return pokes


def _search(rng, shift):
    _, pokes = _scene(rng, shift)
    pokes.update(_staged(rng))
    pokes.update({PATTERN: rng.choice(PATTERNS) + b"\0", os_map.OS_DTA: _noise(rng, os_map.OS_DTA_BYTES)})
    return pokes


@case("gemdos_fgetdta", count=5)
def gemdos_fgetdta(rng, shift):
    while True:
        yield [], _search(rng, shift)


@case("gemdos_fsfirst", count=40)
def gemdos_fsfirst(rng, shift):
    while True:
        yield [PATTERN, rng.choice((0, 0x10, rng.randrange(1 << 16)))], _search(rng, shift)


@case("gemdos_fsnext", count=40)
def gemdos_fsnext(rng, shift):
    """a search under way: the DTA's reserved bytes hold the next slot (0..the table's end) and the pattern"""
    while True:
        pokes = _search(rng, shift)
        dta = bytearray(pokes[os_map.OS_DTA])
        dta[0:8] = long(rng.choice((0, 0, 1, 1, 2, rng.randrange(0, 9)))) + long(PATTERN)
        pokes[os_map.OS_DTA] = bytes(dta)
        yield [], pokes


@case("list_save_files", count=40)
def list_save_files(rng, shift):
    while True:
        pokes = _search(rng, shift)
        pokes[NAMES] = _noise(rng, NAMES_BYTES)
        yield [rng.choice((0, 0x10)), PATTERN, NAMES], pokes


# poison=False: the attribution pass would invert the KEYTAB pointer the model defaulted, and the inverted pointer is
# a wild address the host C cannot read (KEYBOARD_REMAP is seeded random instead, so its store still shows)
@case("detect_keyboard_layout", count=20, poison=False)
def detect_keyboard_layout(rng, shift):
    while True:
        _, pokes = _scene(rng, shift)
        table = bytearray(_noise(rng, os_map.OS_KEYTBL_TABLE_BYTES))
        table[AZERTY_PROBE] = ord(rng.choice("aaq"))
        keytab = bytes(12)
        if rng.random() < 0.3:                    # the unshifted table already set elsewhere (the others unset)
            keytab = long(KEYTBL_ELSEWHERE) + bytes(8)
            pokes[KEYTBL_ELSEWHERE] = bytes(table)
            pokes[os_map.OS_KEYTBL_TABLES] = _noise(rng, os_map.OS_KEYTBL_TABLE_BYTES)
        else:
            pokes[os_map.OS_KEYTBL_TABLES] = bytes(table)
        pokes[os_map.OS_KEYTAB] = keytab
        pokes[0x2a18e + shift] = bytes([rng.randrange(256)])   # KEYBOARD_REMAP, set or cleared by the run
        yield [], pokes
