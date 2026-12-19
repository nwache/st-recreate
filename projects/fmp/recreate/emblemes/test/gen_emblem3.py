"""Case generators for the editor's third batch: the fill tool (flood_fill, flood_fill_emblem).

flood_fill's seed stack is two 50-word arrays in its frame, never bound-checked (include/emblem.h): seed 50's column
lands on the seed count, and the fill carries on from it. Each case is run first through a model of the fill (its
seeds and the frame words they land on), kept when it stays inside the frame -- with flood_fill's own bounds as
arguments a column can exceed 50 and the count climb on, where the original writes past its frame and the C stops --
and a share of them (DEEP_SHARE, combs: the pictures that push most seeds) is drawn until it reaches seed 50."""
import struct

from recreate_kit.batch.cases import case
from world import long
from gen_emblem2 import BANK, EMBLEM_BANK, EMBLEM_GROUPS, EMBLEM_HEIGHT, GROUP_BYTES, SPRITE, SPRITE_AREA, AREA_BYTES

FRAME_WORDS, ROWS, COLUMNS, COUNT, LEFT, RIGHT, IN_FRAME = 103, 0, 50, 100, 101, 102, 52   # include/emblem.h's FILL_*
FILL_X_MIN, FILL_Y_MIN, FILL_X_MAX, FILL_Y_MAX = 6, 3, 27, 28
DEEP_SEEDS, DEEP_SHARE = 50, 0.3                  # seed 50's column lands on the count: that path, in this share
PLANES, MASKS = 4, [0x8000 >> n for n in range(16)]


def _s16(value):
    return ((value + 0x8000) & 0xffff) - 0x8000


class Picture:
    """a sprite's pixels as the editor stores them (width in 16-pixel groups, four plane words a group)"""

    def __init__(self, data, width):
        self.data, self.width = bytearray(data), width

    def _word(self, x, y, plane):
        offset = _s16(self.width * y * GROUP_BYTES + 2) + _s16((x >> 4) * GROUP_BYTES) + 2 * plane
        return offset

    def get(self, x, y):
        colour = 0
        for plane in range(PLANES):
            at = self._word(x, y, plane)
            if not 0 <= at < len(self.data) - 1:
                return None                                 # outside the model's buffer: the case is dropped
            if struct.unpack_from(">H", self.data, at)[0] & MASKS[x & 15]:
                colour += 1 << plane
        return colour

    def set(self, x, y, colour):
        for plane in range(PLANES):
            at = self._word(x, y, plane)
            if not 0 <= at < len(self.data) - 1:
                raise IndexError
            word = struct.unpack_from(">H", self.data, at)[0]
            word = word | MASKS[x & 15] if colour >> plane & 1 else word & ~MASKS[x & 15] & 0xffff
            struct.pack_into(">H", self.data, at, word)


def peak_seeds(picture, x, y, x_min, y_min, x_max, y_max, colour):
    """the highest seed index the fill reaches (src/emblem.c's flood_fill, frame and all); None when it leaves the
    model's picture or runs past IN_FRAME"""
    try:
        frame, peak = [0] * FRAME_WORDS, 0

        def get(px, py):
            value = picture.get(px, py)
            if value is None:
                raise IndexError
            return value

        def push(px, py):
            nonlocal peak
            n = _s16(frame[COUNT] + 1)
            frame[COUNT] = n
            if n < 0 or n > IN_FRAME:
                raise IndexError
            frame[COLUMNS + n] = px
            peak = max(peak, n)
            n = frame[COUNT]                                # read again: seed 50's column is the count
            if n < 0 or ROWS + n >= FRAME_WORDS:
                raise IndexError
            frame[ROWS + n] = py

        def seed_row(py):
            px = frame[LEFT]
            while px <= frame[RIGHT]:
                while get(px, py) != target and px <= frame[RIGHT]:
                    px = _s16(px + 1)
                if px > frame[RIGHT]:
                    break
                push(px, py)
                while get(px, py) == target and px <= frame[RIGHT]:
                    px = _s16(px + 1)

        target = get(x, y)
        if target == colour & 0xffff:
            return 0
        push(x, y)
        steps = 0
        while frame[COUNT] != 0:
            steps += 1
            if steps > 5000:
                return None
            n = frame[COUNT]
            if n < 0 or n > IN_FRAME:
                return None
            px, frame[COUNT], py = frame[COLUMNS + n], _s16(n - 1), frame[ROWS + n]
            if get(px, py) != target:
                continue
            start = px
            while get(px, py) == target and px <= x_max:
                px = _s16(px + 1)
            frame[RIGHT] = _s16(px - 1)
            px = _s16(start - 1)
            while get(px, py) == target and px >= x_min:
                px = _s16(px - 1)
            frame[LEFT] = _s16(px + 1)
            for fx in range(frame[LEFT], frame[RIGHT] + 1):
                picture.set(fx, py, colour)
            if py < y_max:
                seed_row(_s16(py + 1))
            if py > y_min:
                seed_row(_s16(py - 1))
        return peak
    except IndexError:
        return None


def _pattern(rng, width_px, height, kind=None):
    """a picture of two colours that pushes few or many seeds: blobs, stripes, combs (the deepest: about one in 16
    overflows into the count), noise"""
    a, b = rng.sample(range(16), 2)
    kind = kind or rng.choice(("plain", "stripes", "comb", "noise", "noise", "checks"))
    pixels = {}
    for py in range(height):
        for px in range(width_px):
            if kind == "plain":
                value = a if rng.random() < 0.9 else b
            elif kind == "stripes":
                value = a if (py // rng.choice((1, 2))) % 2 == 0 or px % 7 == 0 else b
            elif kind == "comb":
                value = a if px % 2 == 0 or py % 9 == 0 else b
            elif kind == "checks":
                value = a if (px + py) % 2 == 0 or rng.random() < 0.3 else b
            else:
                value = a if rng.random() < 0.6 else b
            pixels[px, py] = value
    return pixels, a


def _draw(width, height, pixels):
    picture = Picture(bytes(2 + width * GROUP_BYTES * height), width)
    picture.data[0:2] = bytes((width, height))
    for (px, py), value in pixels.items():
        picture.set(px, py, value)
    return picture


def _fill_case(rng, deep):
    """one comparable flood_fill case, or None to draw again; `deep`: it must reach the overflow into the count"""
    width, height = 2, 32
    pixels, inside = _pattern(rng, width * 16, height, "comb" if deep else None)
    picture = _draw(width, height, pixels)
    if rng.random() < 0.6:
        bounds = (FILL_X_MIN, FILL_Y_MIN, FILL_X_MAX, FILL_Y_MAX)
    else:                                              # a window of its own: x_min, y_min, x_max, y_max
        (x_min, x_max), (y_min, y_max) = sorted(rng.sample(range(32), 2)), sorted(rng.sample(range(32), 2))
        bounds = (x_min, y_min, x_max, y_max)
    x, y = rng.randrange(bounds[0], bounds[2] + 1), rng.randrange(bounds[1], bounds[3] + 1)
    colour = rng.choice((rng.randrange(16), inside, rng.randrange(-0x8000, 0x8000)))
    peak = peak_seeds(Picture(picture.data, width), x, y, *bounds, colour)
    if peak is None or (deep and peak < DEEP_SEEDS):   # past the frame or the picture: not comparable
        return None
    area = bytearray(rng.randbytes(AREA_BYTES))
    area[SPRITE - SPRITE_AREA:SPRITE - SPRITE_AREA + len(picture.data)] = picture.data
    return [SPRITE, x, y, *bounds, colour], {SPRITE_AREA: bytes(area)}


@case("flood_fill", count=200, max_insns=20_000_000)
def flood_fill(rng, shift):
    while True:
        deep = rng.random() < DEEP_SHARE
        found = None
        while found is None:                           # a deep case is drawn again until it is one
            found = _fill_case(rng, deep)
        yield found


@case("flood_fill_emblem", count=100, max_insns=20_000_000)
def flood_fill_emblem(rng, shift):
    while True:
        pixels, inside = _pattern(rng, EMBLEM_GROUPS * 16, EMBLEM_HEIGHT)
        picture = _draw(EMBLEM_GROUPS, EMBLEM_HEIGHT, pixels)
        x, y = rng.randrange(FILL_X_MIN, FILL_X_MAX + 1), rng.randrange(FILL_Y_MIN, FILL_Y_MAX + 1)
        colour = rng.randrange(16)
        if peak_seeds(Picture(picture.data, EMBLEM_GROUPS), x, y, FILL_X_MIN, FILL_Y_MIN, FILL_X_MAX, FILL_Y_MAX,
                      colour) is None:
            continue
        yield [x, y, colour], {EMBLEM_BANK + shift: long(BANK), BANK: long(4) + bytes(picture.data)}
