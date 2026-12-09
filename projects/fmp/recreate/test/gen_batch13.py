"""Case generators for batch 13: the TOS bindings, on the kit's trap model (harness.stage_files for the files).
The stubs' register save at $2A60C is project.toml's trap_save_bands: the differential leaves it out."""
import emu
import harness
from recreate_kit.batch.cases import case
from world import long

NAMES = 0x60000                         # the file names a case passes, NUL-terminated
BUFFER = 0x61000                        # what Fread fills and Fwrite takes
FILES = ("SAVE.FUL", "TOUTSPR.PAK", "A.EMB")
FS_ENTRY_OPEN = harness.OS_FS_OFF_OPEN
FS_ENTRY_CURSOR = harness.OS_FS_OFF_CURSOR


def _noise(rng, length):
    return bytes(rng.randrange(256) for _ in range(length))


def _staged(rng, opened=True):
    """(pokes, handles, names): FILES staged with random contents and some room to grow, each one open (its
    cursor anywhere in it) when `opened`; names[i] is FILES[i]'s name in the image."""
    files = [(name, _noise(rng, rng.randrange(0, 300)), 400) for name in FILES]
    pokes, handles = harness.stage_files(files)
    names, at = [], NAMES
    for name, data, _ in files:
        pokes[at] = name.encode() + b"\0"
        names.append(at)
        at += 0x20
    if opened:
        for slot, (name, data, _) in enumerate(files):
            entry = emu.OS_FS_TABLE + slot * harness.OS_FS_ENTRY
            row = bytearray(pokes[entry])
            row[FS_ENTRY_OPEN:FS_ENTRY_OPEN + 4] = long(1)
            row[FS_ENTRY_CURSOR:FS_ENTRY_CURSOR + 4] = long(rng.randrange(len(data) + 1))
            pokes[entry] = bytes(row)
    pokes[BUFFER] = _noise(rng, 512)
    return pokes, [handles[name] for name in FILES], names


def _no_args(name, count=5):
    @case(name, count=count)
    def generator(rng, shift):
        while True:
            yield [], {}
    return generator


for _name in ("xbios_physbase", "xbios_logbase", "xbios_getrez", "xbios_vsync", "gemdos_malloc_largest"):
    _no_args(_name)


@case("xbios_random", count=20)
def xbios_random(rng, shift):
    while True:
        yield [], {harness.OS_RANDOM_VALUE: long(rng.randrange(1 << 32))}


@case("xbios_setscreen", count=20)
def xbios_setscreen(rng, shift):
    while True:
        yield [rng.randrange(1 << 32), rng.randrange(1 << 32), rng.choice((-1, 0, 1, rng.randrange(-0x8000, 0x8000)))], {}


@case("xbios_setpalette", count=20)
def xbios_setpalette(rng, shift):
    while True:
        yield [rng.randrange(1 << 32)], {}


@case("xbios_setcolor", count=20)
def xbios_setcolor(rng, shift):
    while True:
        yield [rng.randrange(16), rng.choice((-1, rng.randrange(0x800)))], {}


@case("gemdos_malloc", count=30)
def gemdos_malloc(rng, shift):
    while True:
        yield [rng.choice((0, 1, 2, 31, rng.randrange(0x8000), 0xffffffff))], {}


LONG_ARGS = {"gemdos_mfree": 1, "gemdos_mshrink": 2}       # random longs: logged as OS events (kit, b133 / b125)


def _random_longs(name):
    @case(name, count=20)
    def generator(rng, shift):
        while True:
            yield [rng.randrange(1 << 32) for _ in range(LONG_ARGS[name])], {}
    return generator


for _name in LONG_ARGS:
    _random_longs(_name)


@case("gemdos_super", count=20)
def gemdos_super(rng, shift):
    while True:
        yield [rng.choice((0, 1, harness.OS_SUPER_TOKEN))], {}


def _file_name_case(name, extra):
    """(name, attr/mode) calls on a staged name (the model refuses an unstaged one, on both sides)."""
    @case(name, count=30)
    def generator(rng, shift):
        while True:
            pokes, handles, names = _staged(rng, opened=False)
            yield [rng.choice(names)] + [rng.randrange(-4, 8) for _ in range(extra)], pokes
    return generator


for _name, _extra in (("gemdos_fcreate", 1), ("gemdos_fopen", 1), ("gemdos_fcreate_alt", 1), ("gemdos_fopen_alt", 1)):
    _file_name_case(_name, _extra)


def _fdelete(name):
    @case(name, count=30)
    def generator(rng, shift):
        while True:
            pokes, handles, names = _staged(rng, opened=False)
            pokes[NAMES + 0x100] = b"NONE.FUL\0"                  # not staged: Fdelete answers EFILNF
            yield [rng.choice(names + [NAMES + 0x100])], pokes
    return generator


_fdelete("gemdos_fdelete")
_fdelete("gemdos_fdelete_alt")


def _fclose(name, dos=False):
    @case(name, count=30)
    def generator(rng, shift):
        while True:
            pokes, handles, names = _staged(rng, opened=rng.random() < 0.7)
            handle = rng.choice(handles)
            yield [handle + 1 + (rng.randrange(1 << 16) << 16) if dos else handle], pokes
    return generator


_fclose("gemdos_fclose")
_fclose("gemdos_fclose_alt")
_fclose("dos_close", dos=True)


def _transfer(name, buffer_first=True, dos=False):
    """Fread / Fwrite through a binding: an open staged file, a count within what the model serves."""
    @case(name, count=40)
    def generator(rng, shift):
        while True:
            pokes, handles, names = _staged(rng)
            handle = rng.choice(handles)
            count, buffer = rng.choice((0, 1, rng.randrange(0, 100))), BUFFER + rng.randrange(0, 64)
            if dos:
                handle += 1 + (rng.randrange(1 << 16) << 16)        # its handles are GEMDOS's plus one, in a long
            yield [handle, buffer, count] if buffer_first else [handle, count, buffer], pokes
    return generator


for _name, _first, _dos in (("gemdos_fread", True, False), ("gemdos_fwrite", True, False),
                            ("gemdos_fread_alt", False, False), ("gemdos_fwrite_alt", False, False),
                            ("dos_read", False, True), ("dos_write", False, True)):
    _transfer(_name, _first, _dos)


@case("gemdos_fseek", count=40)
def gemdos_fseek(rng, shift):
    while True:
        pokes, handles, names = _staged(rng)
        mode = rng.randrange(3)
        offset = rng.randrange(0, 100) if mode == 0 else rng.randrange(0, 50)     # the model refuses a position < 0
        yield [offset, rng.choice(handles), mode], pokes
