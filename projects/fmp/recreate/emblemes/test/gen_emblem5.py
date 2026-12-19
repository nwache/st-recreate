"""Case generators for the editor's fifth batch: the patched plot (set_plot_colour, plot_pixel_patched) and the file
helpers (file_size, load_whole_file, save_whole_file).

plot_pixel_bits ($144E4) are the original's own code bytes, which set_plot_colour rewrites and plot_pixel_patched
runs: a case pokes them (a colour's row of plot_colour_code), so the plot is checked for every colour and the copy
over whatever was there before. The plot's byte offset is a signed word (the original's adda.w), so the screen sits
in the middle of 64 KB of noise. The files are staged in the kit's GEMDOS model (harness.stage_files): present, empty,
missing, or -- for the save -- staged with room to be written (the model refuses a failing Fcreate or Fwrite as
unmodeled, so save_whole_file's -1 paths have no case)."""
import harness
from recreate_kit.batch.cases import case
from world import long

PLOT_PIXEL_BITS, PLOT_COLOUR_CODE, SCREEN_BACK = 0x144e4, 0x144f4, 0x15738
PATCH_BYTES, ROW_BYTES = 14, 16
AREA, SCREEN, AREA_BYTES = 0xa8000, 0xb0000, 0x10000      # scratch: screen_back in the middle of 64 KB of noise
NAME, BUFFER = 0xb9000, 0xba000                           # scratch: a file name, a buffer to save


def _row(colour):
    """colour's patch as plot_colour_code holds it (the original program's bytes, at the Ghidra load)"""
    at = PLOT_COLOUR_CODE + (colour & 15) * ROW_BYTES
    return bytes(harness.BASE_IMAGE[at:at + PATCH_BYTES])


@case("set_plot_colour", count=60)
def set_plot_colour(rng, shift):
    while True:
        before = _row(rng.randrange(16))
        yield [rng.choice((rng.randrange(16), rng.randrange(-0x8000, 0x8000)))], {PLOT_PIXEL_BITS + shift: before}


@case("plot_pixel_patched", count=300)
def plot_pixel_patched(rng, shift):
    while True:
        x = rng.choice((rng.randrange(0, 320), 0, 7, 8, 15, 16, 319, rng.randrange(-0x8000, 0x8000)))
        y = rng.choice((rng.randrange(0, 200), 0, 199, rng.randrange(-0x8000, 0x8000)))
        yield [x, y], {PLOT_PIXEL_BITS + shift: _row(rng.randrange(16)), SCREEN_BACK + shift: long(SCREEN),
                       AREA: rng.randbytes(AREA_BYTES)}


def _name(rng):
    return rng.choice(("EMBLEM1.EMB", "A.EMB", "TOUTSPR.PAK", "X"))


LARGE = 0x10000                                          # a length with its high word set (d_length's two words)


def _file_case(rng, large=False):
    """a name and the files staged: the file present (some length, one byte, now and then empty, or -- `large` -- past
    64 KB) or missing"""
    name = _name(rng)
    kind = rng.choice(("present", "present", "one", "empty", "missing") + (("large",) if large else ()))
    if kind == "missing":
        staged, _ = harness.stage_files([("OTHER.EMB", rng.randbytes(8))])
    else:
        lengths = {"empty": 0, "one": 1, "large": LARGE + rng.randrange(1, 0x800)}
        length = lengths[kind] if kind in lengths else rng.randrange(2, 2000)
        staged, _ = harness.stage_files([(name, rng.randbytes(length))])
    return {**staged, NAME: name.encode() + b"\0"}


@case("file_size", count=40, poison=False)
def file_size(rng, shift):
    while True:
        yield [NAME], _file_case(rng, large=True)


@case("load_whole_file", count=40, poison=False)
def load_whole_file(rng, shift):
    while True:
        yield [NAME], _file_case(rng)


@case("save_whole_file", count=40, poison=False)
def save_whole_file(rng, shift):
    """a buffer saved under a staged name with room for it, the file there before or declared absent (Fcreate creates
    it). The two -1 paths are no case: the kit's model refuses an Fcreate of a name it never staged and an Fwrite past
    a file's capacity as unmodeled (it has no basis for a disk error), so they rest on reading the three lines"""
    while True:
        name, length = _name(rng), rng.choice((0x222, 0, 1, rng.randrange(0, 600)))
        staged, _ = harness.stage_files([(name, rng.randbytes(rng.randrange(0, 40)), 0x400)],
                                        absent=(name,) if rng.random() < 0.3 else ())
        yield [NAME, BUFFER, length], {**staged, NAME: name.encode() + b"\0", BUFFER: rng.randbytes(600)}
