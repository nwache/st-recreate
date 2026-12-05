"""Case generators for batch 101: the TOS trap stubs (gemdos_trap, bios_trap, xbios_trap), each entered as the bindings
call it -- the function number, then the call's own words, on the stack above the return address.

Every call the project's tos_* helpers carry, cycled: each case takes the arguments and the state of that binding's own
generator (batches 13, 85, 88: staged files and open handles, the DTA mid-search, the vector page) and packs them into the trap frame in the order the call takes them -- the order tos.h's on-target
TOS_CALL lines push. The stubs' register save at $2A60C is project.toml's trap_save_bands. Host only: every caller of
the stubs is spliced C, which traps through tos_trap.S.
"""
import itertools

import gen_batch13  # noqa: F401  (each registers its bindings' generators, read back from GENERATORS)
import gen_batch85  # noqa: F401
import gen_batch88  # noqa: F401
from recreate_kit.batch.cases import GENERATORS, case

GEMDOS_CCONWS, GEMDOS_SUPER, GEMDOS_FGETDTA, GEMDOS_FSFIRST, GEMDOS_FSNEXT = 0x09, 0x20, 0x2f, 0x4e, 0x4f
GEMDOS_FCREATE, GEMDOS_FOPEN, GEMDOS_FCLOSE, GEMDOS_FREAD, GEMDOS_FWRITE = 0x3c, 0x3d, 0x3e, 0x3f, 0x40
GEMDOS_FDELETE, GEMDOS_FSEEK, GEMDOS_MALLOC, GEMDOS_MFREE, GEMDOS_MSHRINK = 0x41, 0x42, 0x48, 0x49, 0x4a
BIOS_SETEXC = 5
XBIOS_PHYSBASE, XBIOS_LOGBASE, XBIOS_GETREZ, XBIOS_SETSCREEN, XBIOS_SETPALETTE = 2, 3, 4, 5, 6
XBIOS_SETCOLOR, XBIOS_KEYTBL, XBIOS_RANDOM, XBIOS_VSYNC = 7, 0x10, 0x11, 0x25
KEYTBL_KEEP = 0xffffffff
TEXT = 0x62000                                   # Cconws' string
KEYTABLES = 0x63000                              # Keytbl's new tables, a distinct pointer each (or KEEP), so an argument
                                                 # read from the wrong word lands in the wrong KEYTAB slot


def _gen(name):
    """a binding's own case generator, as its batch registered it"""
    return lambda rng, shift: GENERATORS[name].make(rng, shift)


def L(value):
    return [(value >> 16) & 0xffff, value & 0xffff]


def W(value):
    return [value & 0xffff]


def _from(generator, frame):
    """(function words) for each case of a binding's generator: its args through `frame`, its pokes as they are"""
    def cases(rng, shift):
        for args, pokes in generator(rng, shift):
            yield frame(*args), pokes
    return cases


def _plain(frame, pokes=lambda rng: {}):
    def cases(rng, shift):
        while True:
            yield frame(rng), pokes(rng)
    return cases


def _cconws(rng, shift):
    while True:
        text = bytes(rng.randrange(0x20, 0x7f) for _ in range(rng.randrange(0, 12))) + b"\0"
        yield L(TEXT), {TEXT: text}


GEMDOS = {
    GEMDOS_CCONWS: _cconws,
    GEMDOS_SUPER: _from(_gen("gemdos_super"), lambda stack: L(stack)),
    GEMDOS_FGETDTA: _from(_gen("gemdos_fgetdta"), lambda: []),
    GEMDOS_FSFIRST: _from(_gen("gemdos_fsfirst"), lambda pattern, attr: L(pattern) + W(attr)),
    GEMDOS_FSNEXT: _from(_gen("gemdos_fsnext"), lambda: []),
    GEMDOS_FCREATE: _from(_gen("gemdos_fcreate"), lambda name, attr: L(name) + W(attr)),
    GEMDOS_FOPEN: _from(_gen("gemdos_fopen"), lambda name, mode: L(name) + W(mode)),
    GEMDOS_FCLOSE: _from(_gen("gemdos_fclose"), lambda handle: W(handle)),
    GEMDOS_FREAD: _from(_gen("gemdos_fread"), lambda handle, buffer, count: W(handle) + L(count) + L(buffer)),
    GEMDOS_FWRITE: _from(_gen("gemdos_fwrite"), lambda handle, buffer, count: W(handle) + L(count) + L(buffer)),
    GEMDOS_FDELETE: _from(_gen("gemdos_fdelete"), lambda name: L(name)),
    GEMDOS_FSEEK: _from(_gen("gemdos_fseek"), lambda offset, handle, mode: L(offset) + W(handle) + W(mode)),
    GEMDOS_MALLOC: _from(_gen("gemdos_malloc"), lambda size: L(size)),
    GEMDOS_MFREE: _plain(lambda rng: L(rng.randrange(1 << 32))),
    GEMDOS_MSHRINK: _plain(lambda rng: W(0) + L(rng.randrange(1 << 32)) + L(rng.randrange(1 << 32))),
}
BIOS = {BIOS_SETEXC: _from(_gen("bios_setexc"), lambda number, vector: W(number) + L(vector))}
XBIOS = {
    XBIOS_PHYSBASE: _plain(lambda rng: []), XBIOS_LOGBASE: _plain(lambda rng: []), XBIOS_GETREZ: _plain(lambda rng: []),
    XBIOS_VSYNC: _plain(lambda rng: []),
    XBIOS_RANDOM: _from(_gen("xbios_random"), lambda: []),
    XBIOS_SETSCREEN: _from(_gen("xbios_setscreen"), lambda log, phys, rez: L(log) + L(phys) + W(rez)),
    XBIOS_SETPALETTE: _from(_gen("xbios_setpalette"), lambda table: L(table)),
    XBIOS_SETCOLOR: _from(_gen("xbios_setcolor"), lambda index, colour: W(index) + W(colour)),
    XBIOS_KEYTBL: _plain(lambda rng: sum((L(rng.choice((KEYTBL_KEEP, KEYTABLES + 0x80 * n))) for n in range(3)), [])),
}
# Supexec is left out: its d0 is the supervisor routine's leftover, which the C routines do not model and no caller
# reads (xbios_supexec's own row compares no D0, batch 56); the stubs' rows compare D0 on every case


def _stub(name, calls, count):
    @case(name, count=count)
    def generator(rng, shift):
        """the calls in turn, each from its own stream of cases"""
        streams = {function: make(rng, shift) for function, make in calls.items()}
        for function in itertools.cycle(sorted(calls)):
            words, pokes = next(streams[function])
            yield [function, words], pokes
    return generator


_stub("gemdos_trap", GEMDOS, 60)
_stub("bios_trap", BIOS, 10)
_stub("xbios_trap", XBIOS, 40)
