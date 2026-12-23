"""Which program the splice is built from and tested against: FULL.PRG (the default) or EMBLEMES.TOS, the editor.

    FMP_SPLICE_TARGET=emblemes python3 atari/splice/splice.py      # build/splice_emblemes/EMBLEMES.TOS

Imported before anything that imports `catalog`: it puts the program's own catalog first on the path. Each profile
holds what differs between the two programs; splice.py and test_splice.py read it instead of FULL.PRG's constants
(recreate/STATUS.md, "The emblem editor in FULL.PRG", step 2).

THE ADDRESS MAP (the editor's profile alone). The C is FULL.PRG's: its pinned definitions (include/fmp_at.h) and the
addresses it still names (FMP_ADDR, FMP_ENTRY: include/addrs.h) are FULL.PRG's. Spliced into EMBLEMES.TOS, each goes
to the address the editor's names.txt gives the same name -- a function or a global the two programs share -- and
FULL.PRG's a4 to the editor's. A pinned definition with no name there may also go by ROUTINE OFFSET: a table inside a
routine both name, the same size in both (fill_rect's masks, after its code), at the same offset in the editor's copy;
the build checks every pinned definition's bytes against the original where it lands (splice.pinned_problems), so
that placement is checked, not trusted. An address the C names gets no such check, so it goes by name alone. An
address the map cannot place is refused by the build, never guessed.
"""
import bisect
import os
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
RECREATE = HERE.parents[1]
PROJECT = RECREATE.parent
VARIABLE = "FMP_SPLICE_TARGET"
NAMED = re.compile(r"^(?:fn|var) 0x([0-9a-f]+) (\S+)")
GHIDRA_TEXT = 0x10000                    # names.txt addresses = image offset + this
PRG_TEXT_LENGTH = struct.Struct(">2xI")  # a GEMDOS header: the magic word, then TEXT's length


class Profile:
    def __init__(self, *, key, original, names, catalog_dir, a4, globals_end, build, program_name, self_modified,
                 whole_program, mapped_from=None, defines=()):
        self.key = key
        self.original = original              # the PRG the splice starts from and the oracle runs
        self.names = names                    # its names.txt
        self.catalog_dir = catalog_dir        # where its catalog.py (and project.toml) live
        self.a4 = a4                          # its small-data base, as its crt0_set_a4 loads it
        self.globals_end = globals_end        # where its undeclared globals end: the C starts here
        self.build = build
        self.program_name = program_name      # the spliced file's name
        self._self_modified = self_modified   # {address: (bytes, why)}: what the original writes into its own code;
        #                                       None: the mapped_from profile's, moved (self_modified, on first use)
        self.whole_program = whole_program    # every reachable function spliced (reach.py's proof applies)
        self.mapped_from = mapped_from        # the profile whose addresses the C names, when it is not this one's
        self.defines = defines                # -D switches its build adds (the editor's: FMP_SPLICE_EDITOR)

    @property
    def self_modified(self):
        """what the original writes into its own code; the editor's is FULL.PRG's moved into its copies of the routines,
        worked out on first use (it reads both programs: importing this module reads no game file)"""
        if self._self_modified is None:
            self._self_modified = _moved(self, self.mapped_from.self_modified)
        return self._self_modified

    @property
    def c_a4(self):
        """the small-data base as the C spells it: FULL.PRG's, which the address map moves to this program's"""
        return (self.mapped_from or self).a4

    def routines(self):
        """[(entry, end, name)] of names.txt's functions, each ending where the next begins (the last at TEXT's end)"""
        entries = sorted(names_by_address(self.names, functions_only=True).items())
        text_end = GHIDRA_TEXT + PRG_TEXT_LENGTH.unpack_from(self.original_bytes())[0]
        ends = [entry for entry, _ in entries[1:]] + [text_end]
        return [(entry, end, name) for (entry, name), end in zip(entries, ends)]

    def original_bytes(self):
        """the original program's file, or a clear refusal when the game's files are not in bin/"""
        if not self.original.exists():
            raise SystemExit(f"missing {self.original}: the reconstruction's checks need the original game's files in"
                             f" {self.original.parent}/ (recreate/README.md); building the game does not")
        return self.original.read_bytes()

    def address_map(self):
        """the C's FULL.PRG addresses -> this program's (AddressMap); None when the C's addresses are this program's"""
        return None if self.mapped_from is None else AddressMap(self.mapped_from, self)


class AddressMap:
    """FULL.PRG's addresses -> the editor's (the module docstring): `named(address)` by a name both names.txt give
    it (a4 too), `placed(address)` that or else by routine offset; each None when the map has no answer"""

    def __init__(self, theirs, ours):
        their_names, our_names = names_by_address(theirs.names), names_by_address(ours.names)
        by_name = {name: address for address, name in our_names.items()}
        self.by_name = {address: by_name[name] for address, name in their_names.items() if name in by_name}
        self.by_name[theirs.a4] = ours.a4
        self.their_routines = theirs.routines()
        self.their_entries = [entry for entry, _, _ in self.their_routines]
        self.our_routines = {name: (entry, end) for entry, end, name in ours.routines()}

    def named(self, address):
        return self.by_name.get(address)

    def routine_offset(self, address):
        """the same offset in the editor's routine for an address inside a FULL.PRG routine the editor also names,
        when the two are the same size (a routine of the same name laid out otherwise -- main, draw_message_bar --
        gives no answer)"""
        at = bisect.bisect_right(self.their_entries, address) - 1
        if at < 0:
            return None
        entry, end, name = self.their_routines[at]
        if not entry <= address < end or name not in self.our_routines:
            return None
        our_entry, our_end = self.our_routines[name]
        return our_entry + address - entry if our_end - our_entry == end - entry else None

    def shared_routines(self):
        """[(FULL.PRG entry, its end, the editor's entry)] for every routine both name at the same size: where a FULL.PRG
        wait site the library C rings moves to (sched_target.c's editor_site, from the table splice.py writes)"""
        return [(entry, end, self.our_routines[name][0]) for entry, end, name in self.their_routines
                if name in self.our_routines and self.our_routines[name][1] - self.our_routines[name][0] == end - entry]

    def placed(self, address):
        named = self.named(address)
        return named if named is not None else self.routine_offset(address)


def names_by_address(path, functions_only=False):
    """{address: name} of a names.txt's fn and var lines"""
    found = {}
    for line in open(path):
        named = NAMED.match(line)
        if named and (not functions_only or line.startswith("fn ")):
            found[int(named.group(1), 16)] = named.group(2)
    return found


FULL = Profile(
    key="full", original=PROJECT / "bin" / "FULL.PRG", names=PROJECT / "names.txt", catalog_dir=RECREATE,
    a4=0x30e6e,                            # crt0_set_a4: DATA + 0x7ffe
    globals_end=0x2bb50,                   # screen_back_alloc's long at $2BB4C, the highest (splice.py's docstring)
    build=RECREATE / "build" / "splice", program_name="FULL.PRG",
    self_modified={0x27cc8: (14, "draw_line's up-steep plotting loop: the colour's four instructions copied over it"),
                   0x27d04: (14, "...down-steep"),
                   0x27d46: (14, "...up-flat"),
                   0x27d80: (14, "...down-flat"),
                   0x27f6d: (1, "draw_hline's bra.s displacement, the span's branch patched in"),
                   0x287bd: (1, "fill_rect's bra.s displacement, likewise")},
    whole_program=True)

EMBLEMES = Profile(
    key="emblemes", original=PROJECT / "bin" / "EMBLEMES.TOS", names=PROJECT / "emblemes" / "names.txt",
    catalog_dir=RECREATE / "emblemes",
    a4=0x1cca2,                            # crt0_set_a4: DATA + 0x7ffe
    globals_end=0x15760,                   # file_dta's long at $1575C, the highest (emblemes/names.txt)
    build=RECREATE / "build" / "splice_emblemes", program_name="EMBLEMES.TOS",
    # FULL.PRG's, moved (Profile.self_modified); plot_pixel_patched's four bit instructions ($144E4) are no sink: the C
    # writes and reads them as the original does
    self_modified=None,
    whole_program=False, mapped_from=FULL, defines=("FMP_SPLICE_EDITOR",))


def _moved(profile, addresses):
    """FULL.PRG's self-modified addresses in the editor's copies of the routines (draw_line, draw_hline, fill_rect)"""
    address_map, moved = profile.address_map(), {}
    for address, value in addresses.items():
        ours = address_map.routine_offset(address)
        if ours is None:
            raise SystemExit(f"{address:#x}: in no routine EMBLEMES.TOS shares at the same size")
        moved[ours] = value
    return moved


PROFILES = {profile.key: profile for profile in (FULL, EMBLEMES)}


def current():
    key = os.environ.get(VARIABLE, FULL.key)
    if key not in PROFILES:
        raise SystemExit(f"{VARIABLE}={key}: one of {', '.join(PROFILES)}")
    return PROFILES[key]


PROFILE = current()
if str(PROFILE.catalog_dir) not in sys.path[:1]:
    sys.path.insert(0, str(PROFILE.catalog_dir))     # `import catalog` finds this program's
