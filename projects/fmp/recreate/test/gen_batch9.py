"""Case generators for batch 9: screen copies, the cursor's background, the sample player's control words."""
from recreate_kit.batch.cases import case
from world import long, word

SRC, DST = 0x80000, 0x88000            # two 32000-byte screens
SCREEN_BYTES = 32000
SCREEN_FRONT, SCREEN_BACK = 0x2ab48, 0x2ab70
CURSOR = 0x2a268                       # height, drawn x, drawn y, x, y (words), drawn screen (long), visible, -, addr
CURSOR_BACKGROUND = 0x2a27c
SAMPLE_END_PTR, SAMPLE_END, SAMPLE_REPEATS, SAMPLE_PLAYING, MUSIC_ON = 0x255a4, 0x2bb0e, 0x2bb1c, 0x2ab8a, 0x2baba


def _screen(rng):
    return bytes(rng.randrange(256) for _ in range(SCREEN_BYTES))


@case("copy_160_byte_blocks", count=30)
def copy_160_byte_blocks(rng, shift):
    while True:
        yield [SRC, DST, rng.choice((1, 2, rng.randrange(1, 200)))], {SRC: _screen(rng)}


@case("copy_32000_bytes", count=10)
def copy_32000_bytes(rng, shift):
    while True:
        yield [SRC, DST], {SRC: _screen(rng)}


@case("get_pixel", count=300)
def get_pixel(rng, shift):
    while True:
        x = rng.choice((0, 15, 16, 319, rng.randrange(320), rng.randrange(-40, 0), rng.randrange(0x8000, 0x10000)))
        y = rng.choice((0, 199, rng.randrange(200), rng.randrange(-3, 0)))
        yield [x, y], {SCREEN_BACK + shift: long(SRC + 0x4000), SRC: _screen(rng)}


def _cursor(rng, shift):
    height = rng.choice((-1, 0, 15, rng.randrange(-3, 20)))
    state = (word(height) + word(rng.randrange(320)) + word(rng.randrange(200)) + word(rng.randrange(304))
             + word(rng.randrange(180)) + long(rng.choice((SRC, DST))) + bytes((rng.choice((0, 0xff)), 0))
             + long(SRC + rng.randrange(0, 28000, 2)))
    return {CURSOR + shift: state, SCREEN_FRONT + shift: long(rng.choice((SRC, DST))), SRC: _screen(rng),
            CURSOR_BACKGROUND + shift: bytes(rng.randrange(256) for _ in range(16 * 24))}


@case("save_cursor_background", count=200)
def save_cursor_background(rng, shift):
    while True:
        yield [], _cursor(rng, shift)


@case("restore_cursor_background", count=200)
def restore_cursor_background(rng, shift):
    while True:
        yield [], _cursor(rng, shift)


@case("set_mouse_hidden", count=200)
def set_mouse_hidden(rng, shift):
    while True:
        yield [rng.choice((0, 1, 0x100, -1))], _cursor(rng, shift)


def _sample(rng, shift):
    return {SAMPLE_END_PTR + shift: long(rng.randrange(1 << 24)) + long(rng.randrange(1 << 24)),
            SAMPLE_END + shift: long(rng.randrange(1 << 24)) + long(rng.randrange(1 << 24)),
            SAMPLE_REPEATS + shift: word(rng.choice((0, 1, 0xff, 0x1ff, rng.randrange(0x10000)))),
            SAMPLE_PLAYING + shift: word(rng.choice((0, 1, 0x100))), MUSIC_ON + shift: bytes((rng.randrange(256),))}


for _name in ("stop_sample", "rewind_sample", "stop_looping_sample", "stop_music"):
    case(_name, count=60)(lambda rng, shift: iter(lambda: ([], _sample(rng, shift)), None))
